"""Thread-safe multi-session state, SSRF-safe URL fetching, and path sandboxing for Eidos MCP."""

from __future__ import annotations

import ipaddress
import json
import socket
import threading
import time
from collections import OrderedDict
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any
from urllib.parse import urlparse
from urllib.request import Request, urlopen

from . import Model, SchemaFormat, load_rules_json
from .tools import EidosToolbox

DEFAULT_MAX_HTML_BYTES = 10 * 1024 * 1024  # 10 MB


@dataclass(frozen=True)
class ServerConfig:
    """Configuration for the Eidos MCP session manager and security boundaries."""

    max_sessions: int = 64
    model_dir: Path = field(default_factory=Path.cwd)
    allow_fetch_url: bool = False
    max_html_bytes: int = DEFAULT_MAX_HTML_BYTES
    allow_private_urls: bool = False

    def __post_init__(self) -> None:
        if self.max_sessions < 1:
            raise ValueError("max_sessions must be >= 1")
        if self.max_html_bytes < 1:
            raise ValueError("max_html_bytes must be >= 1")


def _is_blocked_ip(ip_str: str) -> bool:
    addr = ipaddress.ip_address(ip_str)
    return (
        addr.is_private
        or addr.is_loopback
        or addr.is_link_local
        or addr.is_multicast
        or addr.is_reserved
        or addr.is_unspecified
    )


def validate_and_fetch_url(
    url: str,
    *,
    timeout: float = 15.0,
    max_bytes: int = DEFAULT_MAX_HTML_BYTES,
    allow_private: bool = False,
) -> bytes:
    """Validate URL scheme/host against SSRF and fetch bounded HTML bytes."""
    parsed = urlparse(url.strip())
    if parsed.scheme.lower() not in {"http", "https"}:
        raise ValueError(f"Unsupported URL scheme {parsed.scheme!r}: only http/https are allowed")
    hostname = parsed.hostname
    if not hostname:
        raise ValueError("URL must include a valid hostname")

    if not allow_private:
        port = parsed.port or (443 if parsed.scheme.lower() == "https" else 80)
        try:
            infos = socket.getaddrinfo(hostname, port, type=socket.SOCK_STREAM)
        except OSError as exc:
            raise ValueError(f"Failed to resolve host {hostname!r}: {exc}") from exc
        for info in infos:
            ip_str = str(info[4][0])
            if _is_blocked_ip(ip_str):
                raise ValueError(f"Blocked private/loopback/link-local IP address: {ip_str}")

    req = Request(url, headers={"User-Agent": "eidos-mcp/0.1"})
    chunks: list[bytes] = []
    total = 0
    with urlopen(req, timeout=timeout) as resp:
        while True:
            chunk = resp.read(65536)
            if not chunk:
                break
            total += len(chunk)
            if total > max_bytes:
                raise ValueError(f"Fetched HTML exceeds max_html_bytes ({max_bytes} bytes)")
            chunks.append(chunk)
    return b"".join(chunks)


def resolve_model_path(model_dir: Path, raw_path: str) -> Path:
    """Resolve a user-supplied model path strictly inside the configured model_dir sandbox."""
    cleaned = raw_path.strip()
    if not cleaned:
        raise ValueError("Model path must not be empty")
    root = model_dir.resolve()
    candidate = Path(cleaned)
    target = candidate.resolve() if candidate.is_absolute() else (root / candidate).resolve()
    if not target.is_relative_to(root):
        raise ValueError(f"Model path {raw_path!r} resolves outside model_dir {str(root)!r}")
    return target


def _extract_slot_names(model: Model | None) -> list[str]:
    if model is None:
        return []
    schema = json.loads(model.export_schema(SchemaFormat.JSON_SCHEMA))
    record_props = (
        schema.get("properties", {})
        .get("records", {})
        .get("items", {})
        .get("properties", {})
    )
    return [str(k) for k in record_props]


@dataclass
class SessionState:
    """Per-session state wrapping an EidosToolbox instance."""

    session_id: str
    toolbox: EidosToolbox
    created_at: float = field(default_factory=time.time)
    last_accessed_at: float = field(default_factory=time.time)
    loaded_model_path: str | None = None

    def touch(self) -> None:
        self.last_accessed_at = time.time()


class SessionManager:
    """Thread-safe LRU-bounded manager for per-session EidosToolbox instances."""

    def __init__(self, config: ServerConfig | None = None) -> None:
        self.config = config or ServerConfig()
        self._lock = threading.RLock()
        self._sessions: OrderedDict[str, SessionState] = OrderedDict()

    def _validate_session_id(self, session_id: str) -> str:
        sid = session_id.strip()
        if not sid:
            raise ValueError("session_id must not be empty")
        return sid

    def _get_or_create(self, session_id: str) -> SessionState:
        sid = self._validate_session_id(session_id)
        if sid in self._sessions:
            state = self._sessions[sid]
            self._sessions.move_to_end(sid)
            state.touch()
            return state
        while len(self._sessions) >= self.config.max_sessions:
            self._sessions.popitem(last=False)
        state = SessionState(session_id=sid, toolbox=EidosToolbox())
        self._sessions[sid] = state
        return state

    def _get_existing(self, session_id: str) -> SessionState:
        sid = self._validate_session_id(session_id)
        if sid not in self._sessions:
            raise KeyError(f"Session not found: {sid}")
        state = self._sessions[sid]
        self._sessions.move_to_end(sid)
        state.touch()
        return state

    def list_sessions(self) -> list[str]:
        with self._lock:
            return list(self._sessions.keys())

    def load_html(
        self,
        session_id: str = "default",
        *,
        html: str | None = None,
        url: str | None = None,
        timeout: float = 15.0,
    ) -> dict[str, Any]:
        if html is None and url is None:
            raise ValueError("Provide either 'html' or 'url'")
        if html is not None and url is not None:
            raise ValueError("Provide only one of 'html' or 'url', not both")

        loaded_bytes: bytes | str
        source_url: str | None = None
        if url is not None:
            if not self.config.allow_fetch_url:
                raise PermissionError(
                    "URL fetching is disabled. Start server with --allow-fetch-url to enable it."
                )
            loaded_bytes = validate_and_fetch_url(
                url,
                timeout=timeout,
                max_bytes=self.config.max_html_bytes,
                allow_private=self.config.allow_private_urls,
            )
            source_url = url
            byte_len = len(loaded_bytes)
        else:
            assert html is not None
            byte_len = len(html.encode("utf-8"))
            if byte_len > self.config.max_html_bytes:
                raise ValueError(
                    f"HTML payload ({byte_len} bytes) exceeds max_html_bytes "
                    f"({self.config.max_html_bytes} bytes)"
                )
            loaded_bytes = html

        with self._lock:
            state = self._get_or_create(session_id)
            state.toolbox.html = loaded_bytes
            state.toolbox.base_url = source_url
            return {
                "loaded": True,
                "session_id": state.session_id,
                "html_bytes": byte_len,
                "base_url": source_url,
            }

    def execute_tool(
        self,
        session_id: str,
        tool_name: str,
        arguments: dict[str, Any] | None = None,
    ) -> dict[str, Any]:
        with self._lock:
            state = self._get_existing(session_id)
            result = state.toolbox.execute(tool_name, arguments or {})
        payload = json.loads(result.output_json)
        if not result.ok and "error" not in payload:
            payload["error"] = "Tool execution failed"
        return dict(payload)

    def save_model(
        self,
        session_id: str,
        path: str,
        *,
        use_candidate: bool = True,
    ) -> dict[str, Any]:
        target = resolve_model_path(self.config.model_dir, path)
        with self._lock:
            state = self._get_existing(session_id)
            model = (
                state.toolbox.candidate_model
                if (use_candidate and state.toolbox.candidate_model is not None)
                else state.toolbox.model
            )
            if model is None:
                raise ValueError("No model available in session to save")
            rules_json = model.save_rules_json()
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(rules_json, encoding="utf-8")
        return {
            "saved": True,
            "session_id": state.session_id,
            "path": str(target),
            "bytes": len(rules_json.encode("utf-8")),
            "slots": _extract_slot_names(model),
        }

    def load_model(self, session_id: str, path: str) -> dict[str, Any]:
        target = resolve_model_path(self.config.model_dir, path)
        if not target.is_file():
            raise FileNotFoundError(f"Model file not found: {target}")
        raw = target.read_text(encoding="utf-8")
        model = load_rules_json(raw)
        with self._lock:
            state = self._get_or_create(session_id)
            state.toolbox.model = model
            state.toolbox.candidate_model = model
            state.loaded_model_path = str(target)
        return {
            "loaded": True,
            "session_id": state.session_id,
            "path": str(target),
            "slots": _extract_slot_names(model),
        }

    def session_info(self, session_id: str) -> dict[str, Any]:
        with self._lock:
            state = self._get_existing(session_id)
            tb = state.toolbox
            html_bytes = (
                len(tb.html) if isinstance(tb.html, (bytes, bytearray)) else len(tb.html.encode("utf-8"))
            )
            active_model = tb.candidate_model if tb.candidate_model is not None else tb.model
            last_diag = (tb.last_extraction or {}).get("diagnostics", {})
            return {
                "session_id": state.session_id,
                "html_bytes": html_bytes,
                "base_url": tb.base_url,
                "has_baseline_model": tb.model is not None,
                "has_candidate_model": tb.candidate_model is not None,
                "candidate_differs_from_baseline": (
                    tb.candidate_model is not None
                    and tb.model is not None
                    and tb.candidate_model is not tb.model
                ),
                "slots": _extract_slot_names(active_model),
                "loaded_model_path": state.loaded_model_path,
                "last_extraction_healthy": last_diag.get("healthy"),
            }

    def close_session(self, session_id: str) -> bool:
        sid = self._validate_session_id(session_id)
        with self._lock:
            return self._sessions.pop(sid, None) is not None

    def get_schema_json(self, session_id: str) -> str:
        with self._lock:
            state = self._get_existing(session_id)
            tb = state.toolbox
            model = tb.candidate_model if tb.candidate_model is not None else tb.model
            if model is None:
                raise ValueError(f"Session {state.session_id!r} has no fitted or loaded model")
            return model.export_schema(SchemaFormat.JSON_SCHEMA)
