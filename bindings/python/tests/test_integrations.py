from __future__ import annotations

import json
import threading
from http.server import BaseHTTPRequestHandler, HTTPServer

import eidos
from eidos import DistillFormat, SchemaFormat, integrations


SAMPLE_HTML = """
<html><body>
<section class="grid">
  <article class="card"><a class="cta" href="/p/1">Item A</a><span class="price">$10.00</span></article>
  <article class="card"><a class="cta" href="/p/2">Item B</a><span class="price">$20.50</span></article>
  <article class="card"><a class="cta" href="/p/3">Item C</a><span class="price">$30.00</span></article>
</section>
</body></html>
"""


class _MockPage:
    def __init__(self, html: str, url: str = "https://example.com/list") -> None:
        self._html = html
        self.url = url

    def content(self) -> str:
        return self._html


def test_python_normalize_schema_and_inspect() -> None:
    model = eidos.fit_html([SAMPLE_HTML])
    raw = json.loads(model.extract_html_json(SAMPLE_HTML))
    assert raw["records"][0]["price"] == "$10.00"

    norm = json.loads(
        model.extract_html_json(
            SAMPLE_HTML,
            normalize_values=True,
            base_url="https://shop.example.com/cat/",
        )
    )
    assert norm["records"][0]["price"] == {"amount": 10.0, "currency": "USD"}
    assert norm["records"][0]["cta_href"] == "https://shop.example.com/p/1"

    js = json.loads(model.export_schema(SchemaFormat.JSON_SCHEMA))
    assert "records" in js["properties"]
    py_code = model.export_schema(SchemaFormat.PYDANTIC)
    assert "class EidosRecord(BaseModel):" in py_code
    ts_code = model.export_schema(SchemaFormat.TYPESCRIPT)
    assert "export interface EidosRecord {" in ts_code

    overlay = model.inspect_html(SAMPLE_HTML)
    assert "<!DOCTYPE html>" in overlay
    assert "eidos-container" in overlay

    distill_ov = eidos.distill_html(SAMPLE_HTML, format=DistillFormat.OVERLAY_HTML)
    assert "eidos-mdr-candidate" in distill_ov


def test_integrations_url_and_playwright() -> None:
    class Handler(BaseHTTPRequestHandler):
        def do_GET(self) -> None:  # noqa: N802
            body = SAMPLE_HTML.encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, format: str, *args: object) -> None:  # noqa: A002
            pass

    server = HTTPServer(("127.0.0.1", 0), Handler)
    port = server.server_address[1]
    t = threading.Thread(target=server.serve_forever, daemon=True)
    t.start()
    try:
        url = f"http://127.0.0.1:{port}/catalog"
        m_url = integrations.fit_url(url)
        res = json.loads(integrations.extract_url(m_url, url, normalize_values=True))
        assert len(res["records"]) == 3
        assert res["records"][0]["cta_href"] == f"http://127.0.0.1:{port}/p/1"
    finally:
        server.shutdown()
        server.server_close()

    page = _MockPage(SAMPLE_HTML, url="https://spa.example.com/items")
    m_pw = integrations.fit_playwright(page)
    res_pw = json.loads(integrations.extract_playwright(m_pw, page, normalize_values=True))
    assert len(res_pw["records"]) == 3
    assert res_pw["records"][0]["cta_href"] == "https://spa.example.com/p/1"
