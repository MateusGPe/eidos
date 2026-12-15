"""Model Context Protocol (MCP) server exposing Eidos's extraction and induction tools."""

from __future__ import annotations

import argparse
import json
from collections.abc import Callable
from pathlib import Path
from typing import Any, Literal

try:
    from mcp.server.mcpserver import MCPServer as _BaseMCPServer
except ImportError:  # pragma: no cover - compatibility with mcp 1.x
    from mcp.server.fastmcp import (  # type: ignore[attr-defined,import-not-found,no-redef]
        FastMCP as _BaseMCPServer,
    )

from .mcp_sessions import DEFAULT_MAX_HTML_BYTES, ServerConfig, SessionManager


def _json_dumps(payload: dict[str, Any]) -> str:
    return json.dumps(payload, ensure_ascii=False)


def _run_json(fn: Callable[[], dict[str, Any]]) -> str:
    try:
        return _json_dumps(fn())
    except Exception as exc:  # noqa: BLE001 - MCP tool boundary must return structured JSON errors
        return _json_dumps({"error": str(exc)})


def create_mcp_server(config: ServerConfig | None = None) -> _BaseMCPServer:
    """Create and configure an Eidos MCPServer instance with all tools, resources, and prompts."""
    manager = SessionManager(config)
    mcp = _BaseMCPServer(
        name="eidos",
        instructions=(
            "Eidos deterministic HTML template induction and structured extraction server. "
            "Load HTML into a session, distill to inspect structure, fit a model, bind slot "
            "names if needed, extract records with diagnostics, and save/load portable models."
        ),
    )

    @mcp.tool()
    def eidos_load_html(
        session_id: str = "default",
        html: str | None = None,
        url: str | None = None,
        timeout: float = 15.0,
    ) -> str:
        """Load raw HTML or fetch HTML from an HTTP/HTTPS URL into a session."""
        return _run_json(
            lambda: manager.load_html(session_id, html=html, url=url, timeout=timeout)
        )

    @mcp.tool()
    def eidos_distill(
        session_id: str = "default",
        format: str = "html",
        max_chars: int = 12000,
    ) -> str:
        """Distill the session HTML into compact html, json, or overlay_html representation."""
        return _run_json(
            lambda: manager.execute_tool(
                session_id,
                "eidos_distill",
                {"format": format, "max_chars": max_chars},
            )
        )

    @mcp.tool()
    def eidos_fit(
        session_id: str = "default",
        fit_mode: str = "auto",
        use_distilled: bool = False,
    ) -> str:
        """Induce a candidate Eidos Model from the session HTML."""
        return _run_json(
            lambda: manager.execute_tool(
                session_id,
                "eidos_fit",
                {"fit_mode": fit_mode, "use_distilled": use_distilled},
            )
        )

    @mcp.tool()
    def eidos_bind_slots(
        mapping: dict[str, str],
        session_id: str = "default",
    ) -> str:
        """Rename/bind induced slots on the session's candidate model."""
        return _run_json(
            lambda: manager.execute_tool(
                session_id,
                "eidos_bind_slots",
                {"mapping": mapping},
            )
        )

    @mcp.tool()
    def eidos_extract(
        session_id: str = "default",
        use_candidate: bool = True,
        normalize_values: bool = False,
        full_records: bool = False,
    ) -> str:
        """Extract structured records with diagnostics from the session HTML."""
        return _run_json(
            lambda: manager.execute_tool(
                session_id,
                "eidos_extract",
                {
                    "use_candidate": use_candidate,
                    "normalize_values": normalize_values,
                    "full_records": full_records,
                },
            )
        )

    @mcp.tool()
    def eidos_export_schema(
        session_id: str = "default",
        format: str = "json_schema",
        use_candidate: bool = True,
    ) -> str:
        """Export the session model schema as json_schema, pydantic, or typescript."""
        return _run_json(
            lambda: manager.execute_tool(
                session_id,
                "eidos_export_schema",
                {"format": format, "use_candidate": use_candidate},
            )
        )

    @mcp.tool()
    def eidos_save_model(
        path: str,
        session_id: str = "default",
        use_candidate: bool = True,
    ) -> str:
        """Persist the session's candidate (or baseline) model to disk within --model-dir."""
        return _run_json(
            lambda: manager.save_model(session_id, path, use_candidate=use_candidate)
        )

    @mcp.tool()
    def eidos_load_model(
        path: str,
        session_id: str = "default",
    ) -> str:
        """Load a saved rules.json model from --model-dir into a session."""
        return _run_json(lambda: manager.load_model(session_id, path))

    @mcp.tool()
    def eidos_session_info(session_id: str = "default") -> str:
        """Inspect active session metadata (HTML bytes, slot names, model status)."""
        return _run_json(lambda: manager.session_info(session_id))

    @mcp.tool()
    def eidos_close_session(session_id: str = "default") -> str:
        """Close and evict a session to immediately free its memory."""
        return _run_json(
            lambda: {
                "closed": manager.close_session(session_id),
                "session_id": session_id,
            }
        )

    @mcp.resource(
        "eidos://session/{session_id}/schema",
        name="session_schema",
        description="JSON Schema for the active candidate model in an Eidos session.",
        mime_type="application/json",
    )
    def session_schema_resource(session_id: str) -> str:
        return manager.get_schema_json(session_id)

    @mcp.prompt(
        name="heal_extraction_workflow",
        description="Step-by-step Eidos extraction and self-healing workflow for HTML pages.",
    )
    def heal_extraction_workflow(
        target_slots: str = "",
        source_hint: str = "",
    ) -> str:
        slots_note = (
            f"Target schema slots: {target_slots}."
            if target_slots.strip()
            else "Inspect induced slots and bind semantic names as needed."
        )
        source_note = (
            f"Source: {source_hint}." if source_hint.strip() else "Use a dedicated session_id."
        )
        return (
            "Follow this deterministic Eidos workflow:\n"
            f"1. {source_note} Call `eidos_load_html` (or `eidos_load_model` if a baseline exists).\n"
            "2. Call `eidos_distill` (format='html' or 'json') to inspect repeating structures.\n"
            "3. Call `eidos_fit` (fit_mode='auto' unless page/list/hybrid is known).\n"
            f"4. {slots_note} Call `eidos_bind_slots` to map induced slot names to target names.\n"
            "5. Call `eidos_extract` and verify `diagnostics.healthy == true` and expected record counts.\n"
            "6. Call `eidos_save_model` to persist the verified rules.json model for reuse."
        )

    return mcp


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="eidos-mcp",
        description="Run the Eidos Model Context Protocol (MCP) server.",
    )
    parser.add_argument(
        "--transport",
        choices=["stdio", "sse", "streamable-http"],
        default="stdio",
        help="MCP transport protocol (default: stdio).",
    )
    parser.add_argument(
        "--host",
        default="127.0.0.1",
        help="Bind host for sse / streamable-http transports (default: 127.0.0.1).",
    )
    parser.add_argument(
        "--port",
        type=int,
        default=8000,
        help="Bind port for sse / streamable-http transports (default: 8000).",
    )
    parser.add_argument(
        "--allow-fetch-url",
        action="store_true",
        help="Allow eidos_load_html to fetch remote http/https URLs (disabled by default).",
    )
    parser.add_argument(
        "--model-dir",
        type=Path,
        default=Path.cwd(),
        help="Sandbox directory for eidos_save_model / eidos_load_model (default: current directory).",
    )
    parser.add_argument(
        "--max-sessions",
        type=int,
        default=64,
        help="Maximum concurrent sessions before LRU eviction (default: 64).",
    )
    parser.add_argument(
        "--max-html-bytes",
        type=int,
        default=DEFAULT_MAX_HTML_BYTES,
        help=f"Maximum HTML payload size in bytes (default: {DEFAULT_MAX_HTML_BYTES}).",
    )
    return parser


def main(argv: list[str] | None = None) -> None:
    """CLI entrypoint for `eidos-mcp` / `python -m eidos.mcp_server`."""
    args = build_arg_parser().parse_args(argv)
    config = ServerConfig(
        max_sessions=args.max_sessions,
        model_dir=args.model_dir,
        allow_fetch_url=args.allow_fetch_url,
        max_html_bytes=args.max_html_bytes,
    )
    server = create_mcp_server(config)
    transport: Literal["stdio", "sse", "streamable-http"] = args.transport
    if transport == "stdio":
        server.run(transport="stdio")
    else:
        server.run(transport=transport, host=args.host, port=args.port)


if __name__ == "__main__":  # pragma: no cover
    main()
