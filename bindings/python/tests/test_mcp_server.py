from __future__ import annotations

import json
from pathlib import Path
from typing import Any

import pytest

anyio = pytest.importorskip("anyio")
pytest.importorskip("mcp")

from eidos.mcp_server import build_arg_parser, create_mcp_server
from eidos.mcp_sessions import (
    ServerConfig,
    SessionManager,
    resolve_model_path,
    validate_and_fetch_url,
)
from eidos.tools import EidosToolbox
from mcp.client.session import ClientSession
from mcp.shared.memory import create_client_server_memory_streams

CATALOG_HTML = """
<html><body>
<section class="grid">
  <article class="card"><a class="cta" href="/p/1">Item A</a><span class="price">$10.00</span></article>
  <article class="card"><a class="cta" href="/p/2">Item B</a><span class="price">$20.50</span></article>
  <article class="card"><a class="cta" href="/p/3">Item C</a><span class="price">$30.00</span></article>
  <article class="card"><a class="cta" href="/p/4">Item D</a><span class="price">$40.00</span></article>
  <article class="card"><a class="cta" href="/p/5">Item E</a><span class="price">$50.00</span></article>
  <article class="card"><a class="cta" href="/p/6">Item F</a><span class="price">$60.00</span></article>
</section>
</body></html>
"""

ALT_HTML = """
<html><body>
<ul class="jobs">
  <li class="job"><h2 class="role">Engineer</h2><span class="loc">NYC</span></li>
  <li class="job"><h2 class="role">Designer</h2><span class="loc">SF</span></li>
  <li class="job"><h2 class="role">Manager</h2><span class="loc">LA</span></li>
</ul>
</body></html>
"""


def test_toolbox_optional_init_and_full_records() -> None:
    tb = EidosToolbox()
    res_no_html = tb.execute("eidos_distill", {"format": "html"})
    assert not res_no_html.ok
    assert "error" in json.loads(res_no_html.output_json)

    res_no_model = tb.execute("eidos_extract", {})
    assert not res_no_model.ok
    assert "error" in json.loads(res_no_model.output_json)

    tb.html = CATALOG_HTML
    tb.base_url = "https://shop.example.com/catalog"
    fit_res = tb.execute("eidos_fit", {"fit_mode": "auto"})
    assert fit_res.ok

    preview_res = tb.execute("eidos_extract", {"full_records": False})
    assert preview_res.ok
    preview_data = json.loads(preview_res.output_json)
    assert preview_data["record_count"] == 6
    assert len(preview_data["sample_records"]) == 5
    assert "records" not in preview_data

    full_res = tb.execute("eidos_extract", {"full_records": True, "normalize_values": True})
    assert full_res.ok
    full_data = json.loads(full_res.output_json)
    assert full_data["record_count"] == 6
    assert len(full_data["records"]) == 6
    assert full_data["records"][0]["cta_href"].startswith("https://shop.example.com/p/")


def test_session_manager_isolation_and_lru_eviction(tmp_path: Path) -> None:
    mgr = SessionManager(ServerConfig(max_sessions=2, model_dir=tmp_path))

    mgr.load_html("s1", html=CATALOG_HTML)
    mgr.load_html("s2", html=ALT_HTML)
    assert set(mgr.list_sessions()) == {"s1", "s2"}

    # Touch s1 so s2 becomes least-recently-used.
    info_s1 = mgr.session_info("s1")
    assert info_s1["html_bytes"] == len(CATALOG_HTML.encode("utf-8"))

    # Adding s3 must evict s2, keeping s1.
    mgr.load_html("s3", html=CATALOG_HTML)
    assert set(mgr.list_sessions()) == {"s1", "s3"}

    with pytest.raises(KeyError):
        mgr.session_info("s2")

    assert mgr.close_session("s1") is True
    assert mgr.close_session("s1") is False


def test_security_ssrf_and_payload_limits(monkeypatch: pytest.MonkeyPatch, tmp_path: Path) -> None:
    mgr = SessionManager(
        ServerConfig(max_sessions=4, model_dir=tmp_path, allow_fetch_url=False, max_html_bytes=128)
    )

    # Disabled by default
    with pytest.raises(PermissionError, match="allow-fetch-url"):
        mgr.load_html("default", url="https://example.com")

    # Payload size limit on raw HTML
    with pytest.raises(ValueError, match="max_html_bytes"):
        mgr.load_html("default", html="x" * 200)

    # Non-http/https schemes blocked even when enabled
    with pytest.raises(ValueError, match="scheme"):
        validate_and_fetch_url("file:///etc/passwd", timeout=5.0, max_bytes=1024)
    with pytest.raises(ValueError, match="scheme"):
        validate_and_fetch_url("ftp://example.com/a.html", timeout=5.0, max_bytes=1024)

    # Private / loopback / link-local IPs blocked after DNS resolution
    def fake_getaddrinfo_loopback(*args: Any, **kwargs: Any) -> list[Any]:
        return [(2, 1, 6, "", ("127.0.0.1", 80))]

    monkeypatch.setattr("socket.getaddrinfo", fake_getaddrinfo_loopback)
    with pytest.raises(ValueError, match="private|loopback|blocked"):
        validate_and_fetch_url("http://localhost/admin", timeout=5.0, max_bytes=1024)

    def fake_getaddrinfo_metadata(*args: Any, **kwargs: Any) -> list[Any]:
        return [(2, 1, 6, "", ("169.254.169.254", 80))]

    monkeypatch.setattr("socket.getaddrinfo", fake_getaddrinfo_metadata)
    with pytest.raises(ValueError, match="private|link-local|blocked"):
        validate_and_fetch_url("http://metadata.internal/latest", timeout=5.0, max_bytes=1024)


def test_model_dir_path_traversal_sandbox(tmp_path: Path) -> None:
    sandbox = tmp_path / "models"
    sandbox.mkdir()
    outside = tmp_path / "outside.json"
    outside.write_text("{}", encoding="utf-8")

    with pytest.raises(ValueError, match="outside"):
        resolve_model_path(sandbox, "../outside.json")

    with pytest.raises(ValueError, match="outside"):
        resolve_model_path(sandbox, str(outside))

    with pytest.raises(ValueError, match="empty"):
        resolve_model_path(sandbox, "   ")

    valid = resolve_model_path(sandbox, "nested/site.json")
    assert valid == (sandbox / "nested" / "site.json").resolve()


def test_roundtrip_model_persistence_across_sessions(tmp_path: Path) -> None:
    mgr = SessionManager(ServerConfig(max_sessions=4, model_dir=tmp_path))
    mgr.load_html("train", html=CATALOG_HTML)

    fit_res = mgr.execute_tool("train", "eidos_fit", {"fit_mode": "auto"})
    assert fit_res["fitted"] is True

    bind_res = mgr.execute_tool("train", "eidos_bind_slots", {"mapping": {"cta": "title"}})
    assert "title" in bind_res["slots"]

    saved = mgr.save_model("train", "catalog.rules.json", use_candidate=True)
    assert saved["saved"] is True
    assert (tmp_path / "catalog.rules.json").exists()

    # Load into a brand-new session
    loaded = mgr.load_model("prod", "catalog.rules.json")
    assert loaded["loaded"] is True
    assert "title" in loaded["slots"]

    mgr.load_html("prod", html=CATALOG_HTML)
    extracted = mgr.execute_tool("prod", "eidos_extract", {"full_records": True})
    assert extracted["record_count"] == 6
    assert extracted["records"][0]["title"] == "Item A"


def test_mcp_server_end_to_end_protocol(tmp_path: Path) -> None:
    async def _run() -> None:
        server = create_mcp_server(ServerConfig(max_sessions=4, model_dir=tmp_path))
        low_level = getattr(server, "_lowlevel_server", getattr(server, "_mcp_server", server))

        async with create_client_server_memory_streams() as (client_streams, server_streams):
            read_c, write_c = client_streams
            read_s, write_s = server_streams

            async with anyio.create_task_group() as tg:
                tg.start_soon(
                    low_level.run,
                    read_s,
                    write_s,
                    low_level.create_initialization_options(),
                )
                async with ClientSession(read_c, write_c) as client:
                    await client.initialize()

                    tools_resp = await client.list_tools()
                    tool_names = {t.name for t in tools_resp.tools}
                    assert {
                        "eidos_load_html",
                        "eidos_distill",
                        "eidos_fit",
                        "eidos_bind_slots",
                        "eidos_extract",
                        "eidos_export_schema",
                        "eidos_save_model",
                        "eidos_load_model",
                        "eidos_session_info",
                        "eidos_close_session",
                    }.issubset(tool_names)

                    # 1. Load HTML
                    r1 = await client.call_tool(
                        "eidos_load_html",
                        {"session_id": "e2e", "html": CATALOG_HTML},
                    )
                    d1 = json.loads(r1.content[0].text)
                    assert d1["loaded"] is True
                    assert d1["session_id"] == "e2e"

                    # 2. Distill
                    r2 = await client.call_tool(
                        "eidos_distill",
                        {"session_id": "e2e", "format": "json", "max_chars": 4000},
                    )
                    d2 = json.loads(r2.content[0].text)
                    assert d2["format"] == "json"

                    # 3. Fit
                    r3 = await client.call_tool(
                        "eidos_fit",
                        {"session_id": "e2e", "fit_mode": "auto"},
                    )
                    d3 = json.loads(r3.content[0].text)
                    assert d3["fitted"] is True

                    # 4. Bind slots
                    r4 = await client.call_tool(
                        "eidos_bind_slots",
                        {"session_id": "e2e", "mapping": {"cta": "product_name"}},
                    )
                    d4 = json.loads(r4.content[0].text)
                    assert "product_name" in d4["slots"]

                    # 5. Extract full records
                    r5 = await client.call_tool(
                        "eidos_extract",
                        {"session_id": "e2e", "full_records": True},
                    )
                    d5 = json.loads(r5.content[0].text)
                    assert d5["record_count"] == 6
                    assert d5["records"][0]["product_name"] == "Item A"

                    # 6. Export schema
                    r6 = await client.call_tool(
                        "eidos_export_schema",
                        {"session_id": "e2e", "format": "json_schema"},
                    )
                    d6 = json.loads(r6.content[0].text)
                    assert "product_name" in d6["schema"]

                    # 7. Read MCP resource
                    res = await client.read_resource("eidos://session/e2e/schema")
                    schema_obj = json.loads(res.contents[0].text)
                    assert "properties" in schema_obj

                    # 8. Get MCP prompt
                    prompts_resp = await client.list_prompts()
                    assert any(p.name == "heal_extraction_workflow" for p in prompts_resp.prompts)
                    prompt_res = await client.get_prompt(
                        "heal_extraction_workflow",
                        {"target_slots": "product_name, price"},
                    )
                    assert len(prompt_res.messages) >= 1

                    # 9. Save & close session
                    r7 = await client.call_tool(
                        "eidos_save_model",
                        {"session_id": "e2e", "path": "e2e.json"},
                    )
                    assert json.loads(r7.content[0].text)["saved"] is True

                    r8 = await client.call_tool("eidos_close_session", {"session_id": "e2e"})
                    assert json.loads(r8.content[0].text)["closed"] is True

                    # 10. Error payload on missing session
                    r9 = await client.call_tool("eidos_session_info", {"session_id": "e2e"})
                    assert "error" in json.loads(r9.content[0].text)

                tg.cancel_scope.cancel()

    anyio.run(_run)


def test_cli_arg_parser_and_url_fetch_when_enabled(
    monkeypatch: pytest.MonkeyPatch, tmp_path: Path
) -> None:
    parser = build_arg_parser()
    args = parser.parse_args(
        [
            "--transport",
            "streamable-http",
            "--host",
            "0.0.0.0",
            "--port",
            "9001",
            "--allow-fetch-url",
            "--model-dir",
            str(tmp_path),
            "--max-sessions",
            "16",
            "--max-html-bytes",
            "65536",
        ]
    )
    assert args.transport == "streamable-http"
    assert args.host == "0.0.0.0"
    assert args.port == 9001
    assert args.allow_fetch_url is True
    assert args.model_dir == tmp_path
    assert args.max_sessions == 16
    assert args.max_html_bytes == 65536

    monkeypatch.setattr(
        "eidos.mcp_sessions.validate_and_fetch_url",
        lambda url, *, timeout, max_bytes, allow_private: CATALOG_HTML.encode("utf-8"),
    )
    mgr = SessionManager(ServerConfig(model_dir=tmp_path, allow_fetch_url=True))
    res = mgr.load_html("web", url="https://shop.example.com/catalog")
    assert res["loaded"] is True
    assert res["base_url"] == "https://shop.example.com/catalog"
