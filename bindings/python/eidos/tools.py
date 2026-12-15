"""Provider-agnostic Eidos tool definitions and stateful execution toolbox for LLM agents."""

from __future__ import annotations

import json
from dataclasses import dataclass, field
from typing import Any

from . import (
    DiagConfig,
    DistillFormat,
    FitMode,
    Model,
    SchemaFormat,
    distill_html,
    fit_html,
)
from .integrations import fetch_url_html


@dataclass(frozen=True)
class ToolResult:
    """Result returned by executing a single Eidos tool."""

    ok: bool
    output_json: str


@dataclass(frozen=True)
class ToolStep:
    """Audit record for one tool invocation in a self-healing trace."""

    step: int
    tool_name: str
    arguments: dict[str, Any]
    ok: bool
    output_preview: str


_FIT_MODE_MAP: dict[str, FitMode] = {
    "auto": FitMode.AUTO,
    "hybrid": FitMode.HYBRID,
    "list": FitMode.LIST,
    "page": FitMode.PAGE,
}

_DISTILL_FORMAT_MAP: dict[str, DistillFormat] = {
    "html": DistillFormat.HTML,
    "json": DistillFormat.JSON,
    "overlay_html": DistillFormat.OVERLAY_HTML,
}

_SCHEMA_FORMAT_MAP: dict[str, SchemaFormat] = {
    "json_schema": SchemaFormat.JSON_SCHEMA,
    "pydantic": SchemaFormat.PYDANTIC,
    "typescript": SchemaFormat.TYPESCRIPT,
}

_TOOL_SPECS: list[dict[str, Any]] = [
    {
        "name": "eidos_distill",
        "description": (
            "Distill the current HTML into a compact structural representation "
            "(html, json, or overlay_html) to inspect repeated records and slot names."
        ),
        "parameters": {
            "type": "object",
            "properties": {
                "format": {
                    "type": "string",
                    "enum": ["html", "json", "overlay_html"],
                    "default": "html",
                },
                "max_chars": {
                    "type": "integer",
                    "minimum": 256,
                    "default": 12000,
                },
            },
            "additionalProperties": False,
        },
    },
    {
        "name": "eidos_extract",
        "description": (
            "Run extraction with diagnostics on the current HTML using either the "
            "candidate model (default) or the active baseline model."
        ),
        "parameters": {
            "type": "object",
            "properties": {
                "use_candidate": {"type": "boolean", "default": True},
                "normalize_values": {"type": "boolean", "default": False},
                "full_records": {"type": "boolean", "default": False},
            },
            "additionalProperties": False,
        },
    },
    {
        "name": "eidos_fit",
        "description": (
            "Induce a new candidate Eidos Model from the current HTML (or its distilled "
            "view) using the specified fit_mode."
        ),
        "parameters": {
            "type": "object",
            "properties": {
                "fit_mode": {
                    "type": "string",
                    "enum": ["auto", "list", "page", "hybrid"],
                    "default": "auto",
                },
                "use_distilled": {"type": "boolean", "default": False},
            },
            "additionalProperties": False,
        },
    },
    {
        "name": "eidos_bind_slots",
        "description": (
            "Rename/bind induced slot names on the candidate model to match the "
            "expected target schema slot names (e.g. {'cost': 'price'})."
        ),
        "parameters": {
            "type": "object",
            "properties": {
                "mapping": {
                    "type": "object",
                    "additionalProperties": {"type": "string"},
                }
            },
            "required": ["mapping"],
            "additionalProperties": False,
        },
    },
    {
        "name": "eidos_export_schema",
        "description": (
            "Export the current candidate (or active) model schema as json_schema, "
            "pydantic, or typescript."
        ),
        "parameters": {
            "type": "object",
            "properties": {
                "format": {
                    "type": "string",
                    "enum": ["json_schema", "pydantic", "typescript"],
                    "default": "json_schema",
                },
                "use_candidate": {"type": "boolean", "default": True},
            },
            "additionalProperties": False,
        },
    },
]

_FETCH_URL_SPEC: dict[str, Any] = {
    "name": "fetch_url",
    "description": "Fetch HTML from a URL and set it as the active HTML in the toolbox.",
    "parameters": {
        "type": "object",
        "properties": {
            "url": {"type": "string"},
            "timeout": {"type": "number", "default": 15.0},
        },
        "required": ["url"],
        "additionalProperties": False,
    },
}


def _active_specs(include_fetch_url: bool) -> list[dict[str, Any]]:
    return [*_TOOL_SPECS, _FETCH_URL_SPEC] if include_fetch_url else list(_TOOL_SPECS)


def openai_tool_schemas(*, include_fetch_url: bool = False) -> list[dict[str, Any]]:
    """Return tool definitions formatted for OpenAI Chat/Responses tool calling."""
    return [
        {
            "type": "function",
            "function": {
                "name": spec["name"],
                "description": spec["description"],
                "parameters": spec["parameters"],
            },
        }
        for spec in _active_specs(include_fetch_url)
    ]


def anthropic_tool_schemas(*, include_fetch_url: bool = False) -> list[dict[str, Any]]:
    """Return tool definitions formatted for Anthropic Messages tool use."""
    return [
        {
            "name": spec["name"],
            "description": spec["description"],
            "input_schema": spec["parameters"],
        }
        for spec in _active_specs(include_fetch_url)
    ]


@dataclass
class EidosToolbox:
    """Stateful Eidos tool executor bound to a target HTML document and candidate model."""

    model: Model | None = None
    html: str | bytes = ""
    candidate_model: Model | None = None
    base_url: str | None = None
    diag_config: DiagConfig | None = None
    allow_fetch_url: bool = False
    default_distill_max_chars: int = 12000
    last_extraction: dict[str, Any] | None = field(default=None, init=False)

    def __post_init__(self) -> None:
        if self.candidate_model is None and self.model is not None:
            self.candidate_model = self.model

    def execute(self, tool_name: str, arguments: dict[str, Any] | str | None = None) -> ToolResult:
        """Dispatch a tool call by name and return a JSON-serialized ToolResult."""
        try:
            args = json.loads(arguments) if isinstance(arguments, str) else dict(arguments or {})
        except json.JSONDecodeError as exc:
            return ToolResult(ok=False, output_json=json.dumps({"error": f"Invalid JSON arguments: {exc}"}))

        handlers = {
            "eidos_distill": self._tool_distill,
            "eidos_extract": self._tool_extract,
            "eidos_fit": self._tool_fit,
            "eidos_bind_slots": self._tool_bind_slots,
            "eidos_export_schema": self._tool_export_schema,
        }
        if self.allow_fetch_url:
            handlers["fetch_url"] = self._tool_fetch_url

        handler = handlers.get(tool_name)
        if handler is None:
            return ToolResult(ok=False, output_json=json.dumps({"error": f"Unknown tool: {tool_name}"}))

        try:
            payload = handler(args)
            return ToolResult(ok=True, output_json=json.dumps(payload, ensure_ascii=False))
        except Exception as exc:  # noqa: BLE001 - tool boundary must return structured errors to LLM
            return ToolResult(ok=False, output_json=json.dumps({"error": str(exc)}))

    def _require_html(self) -> str | bytes:
        if not self.html:
            raise ValueError("No HTML loaded in toolbox. Load HTML first.")
        return self.html

    def _target_model(self, use_candidate: bool) -> Model:
        if use_candidate and self.candidate_model is not None:
            return self.candidate_model
        if self.model is not None:
            return self.model
        raise ValueError("No model available in toolbox. Fit or load a model first.")

    def _tool_distill(self, args: dict[str, Any]) -> dict[str, Any]:
        html = self._require_html()
        fmt_key = str(args.get("format", "html")).lower()
        if fmt_key not in _DISTILL_FORMAT_MAP:
            raise ValueError(f"Unsupported distill format: {fmt_key}")
        max_chars = int(args.get("max_chars", self.default_distill_max_chars))
        distilled = distill_html(html, format=_DISTILL_FORMAT_MAP[fmt_key])
        truncated = len(distilled) > max_chars
        return {
            "format": fmt_key,
            "truncated": truncated,
            "total_chars": len(distilled),
            "content": distilled[:max_chars],
        }

    def _tool_extract(self, args: dict[str, Any]) -> dict[str, Any]:
        html = self._require_html()
        use_candidate = bool(args.get("use_candidate", True))
        normalize_values = bool(args.get("normalize_values", False))
        full_records = bool(args.get("full_records", False))
        target = self._target_model(use_candidate)
        payload = target.extract_html_diagnostics(html, diag_config=self.diag_config)
        if normalize_values:
            normalized_payload = json.loads(
                target.extract_html_json(
                    html,
                    normalize_values=True,
                    base_url=self.base_url,
                )
            )
            records = (
                normalized_payload.get("records", [])
                if isinstance(normalized_payload, dict)
                else normalized_payload
            )
            payload["records"] = records
        else:
            records = payload.get("records", [])
        self.last_extraction = payload
        result: dict[str, Any] = {
            "diagnostics": payload.get("diagnostics", {}),
            "record_count": len(records),
            "sample_records": records[:5],
        }
        if full_records:
            result["records"] = records
        return result

    def _tool_fit(self, args: dict[str, Any]) -> dict[str, Any]:
        html = self._require_html()
        mode_key = str(args.get("fit_mode", "auto")).lower()
        if mode_key not in _FIT_MODE_MAP:
            raise ValueError(f"Unsupported fit_mode: {mode_key}")
        use_distilled = bool(args.get("use_distilled", False))
        source_html: str | bytes = (
            distill_html(html, format=DistillFormat.HTML) if use_distilled else html
        )
        fit_kwargs: dict[str, Any] = {"fit_mode": _FIT_MODE_MAP[mode_key]}

        candidate = fit_html([source_html], **fit_kwargs)
        self.candidate_model = candidate
        payload = candidate.extract_html_diagnostics(html, diag_config=self.diag_config)
        self.last_extraction = payload
        slots = [s.get("name") for s in payload.get("diagnostics", {}).get("slots", [])]
        return {
            "fitted": True,
            "slots": slots,
            "diagnostics": payload.get("diagnostics", {}),
            "record_count": len(payload.get("records", [])),
            "sample_records": payload.get("records", [])[:3],
        }

    def _tool_bind_slots(self, args: dict[str, Any]) -> dict[str, Any]:
        html = self._require_html()
        mapping = args.get("mapping")
        if not isinstance(mapping, dict) or not mapping:
            raise ValueError("mapping must be a non-empty object of {old_slot: new_slot}")
        target = self._target_model(True)
        rename_map = (
            mapping["rename"]
            if "rename" in mapping and isinstance(mapping["rename"], dict)
            else mapping
        )
        rebound = target.bind_slots_dict(
            {"rename": {str(k): str(v) for k, v in rename_map.items()}}
        )
        self.candidate_model = rebound
        payload = rebound.extract_html_diagnostics(html, diag_config=self.diag_config)
        self.last_extraction = payload
        slots = [s.get("name") for s in payload.get("diagnostics", {}).get("slots", [])]
        return {
            "bound": True,
            "slots": slots,
            "diagnostics": payload.get("diagnostics", {}),
            "record_count": len(payload.get("records", [])),
            "sample_records": payload.get("records", [])[:3],
        }

    def _tool_export_schema(self, args: dict[str, Any]) -> dict[str, Any]:
        fmt_key = str(args.get("format", "json_schema")).lower()
        if fmt_key not in _SCHEMA_FORMAT_MAP:
            raise ValueError(f"Unsupported schema format: {fmt_key}")
        target = self._target_model(bool(args.get("use_candidate", True)))
        return {
            "format": fmt_key,
            "schema": target.export_schema(_SCHEMA_FORMAT_MAP[fmt_key]),
        }

    def _tool_fetch_url(self, args: dict[str, Any]) -> dict[str, Any]:
        url = str(args["url"])
        timeout = float(args.get("timeout", 15.0))
        self.html = fetch_url_html(url, timeout=timeout)
        self.base_url = url
        return {"fetched": True, "url": url, "bytes": len(self.html)}
