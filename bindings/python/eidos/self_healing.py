"""Tiered deterministic + LLM tool-calling self-healing extraction pipeline."""

from __future__ import annotations

from dataclasses import dataclass, field
import json
from typing import Any, Literal, Protocol

from . import DiagConfig, DistillFormat, Model, SchemaFormat, distill_html, fit_html
from .tools import EidosToolbox, ToolStep, openai_tool_schemas

StrategyUsed = Literal["none", "deterministic", "llm", "failed"]


@dataclass(frozen=True)
class LLMToolCall:
    """Normalized tool invocation emitted by an LLM provider."""

    id: str
    name: str
    arguments: dict[str, Any] | str = field(default_factory=dict)


@dataclass(frozen=True)
class LLMResponse:
    """Normalized response from an LLMToolCaller."""

    content: str = ""
    tool_calls: list[LLMToolCall] = field(default_factory=list)


class LLMToolCaller(Protocol):
    """Provider-agnostic callable interface for LLM tool-calling turns."""

    def __call__(
        self,
        *,
        messages: list[dict[str, Any]],
        tools: list[dict[str, Any]],
    ) -> LLMResponse | dict[str, Any]:
        """Execute one LLM turn given conversation messages and JSON tool schemas."""
        ...


@dataclass
class PipelineConfig:
    """Configuration for SelfHealingPipeline validation and healing budgets."""

    target_slots: list[str] | tuple[str, ...] = ()
    min_slot_coverage: float = 1.0
    require_healthy: bool = True
    enable_deterministic_heal: bool = True
    enable_llm_heal: bool = True
    max_steps: int = 5
    distill_max_chars: int = 12000
    allow_fetch_url: bool = False
    diag_config: DiagConfig | None = None


@dataclass
class PipelineResult:
    """Structured output and observability trace from SelfHealingPipeline.extract."""

    records: list[dict[str, Any]]
    raw_json: str
    diagnostics: dict[str, Any]
    healed: bool
    strategy_used: StrategyUsed
    model: Model
    tool_trace: list[ToolStep] = field(default_factory=list)
    validation_errors: list[str] = field(default_factory=list)


def _infer_target_slots(model: Model) -> tuple[str, ...]:
    """Infer baseline slot names from a Model's exported JSON Schema."""
    schema = json.loads(model.export_schema(SchemaFormat.JSON_SCHEMA))
    record_props = (
        schema.get("properties", {})
        .get("records", {})
        .get("items", {})
        .get("properties", {})
    )
    return tuple(record_props.keys())


def _normalize_llm_response(raw: LLMResponse | dict[str, Any]) -> LLMResponse:
    if isinstance(raw, LLMResponse):
        return raw
    raw_calls = raw.get("tool_calls") or []
    calls = [
        tc
        if isinstance(tc, LLMToolCall)
        else LLMToolCall(
            id=str(tc.get("id", f"tc_{idx}")),
            name=str(tc["name"]),
            arguments=tc.get("arguments", {}),
        )
        for idx, tc in enumerate(raw_calls)
    ]
    return LLMResponse(content=str(raw.get("content", "")), tool_calls=calls)


class SelfHealingPipeline:
    """Runs Eidos extraction with tiered deterministic and LLM-assisted self-healing."""

    def __init__(
        self,
        model: Model,
        *,
        llm_caller: LLMToolCaller | None = None,
        config: PipelineConfig | None = None,
    ) -> None:
        self.model = model
        self.llm_caller = llm_caller
        self.config = config or PipelineConfig()
        self._target_slots: tuple[str, ...] = (
            tuple(self.config.target_slots)
            if self.config.target_slots
            else _infer_target_slots(model)
        )

    def extract(self, html: str | bytes) -> PipelineResult:
        """Extract records from HTML, healing and promoting the model if drift occurs."""
        if not html or (isinstance(html, str) and not html.strip()):
            return PipelineResult(
                records=[],
                raw_json="[]",
                diagnostics={"healthy": False, "failed_gates": ["empty_html"]},
                healed=False,
                strategy_used="failed",
                model=self.model,
                validation_errors=["Input HTML is empty."],
            )

        baseline_payload = self.model.extract_html_diagnostics(
            html, diag_config=self.config.diag_config
        )
        errors = self._validate_payload(baseline_payload)
        if not errors:
            records = baseline_payload.get("records", [])
            return PipelineResult(
                records=records,
                raw_json=json.dumps(records, ensure_ascii=False),
                diagnostics=baseline_payload.get("diagnostics", {}),
                healed=False,
                strategy_used="none",
                model=self.model,
            )

        if self.config.enable_deterministic_heal:
            det_result = self._try_deterministic_heal(html)
            if det_result is not None:
                self.model = det_result.model
                return det_result

        if self.config.enable_llm_heal and self.llm_caller is not None:
            llm_result = self._try_llm_heal(html, baseline_payload, errors)
            if llm_result.healed:
                self.model = llm_result.model
            return llm_result

        records = baseline_payload.get("records", [])
        return PipelineResult(
            records=records,
            raw_json=json.dumps(records, ensure_ascii=False),
            diagnostics=baseline_payload.get("diagnostics", {}),
            healed=False,
            strategy_used="failed",
            model=self.model,
            validation_errors=errors,
        )

    def _validate_payload(self, payload: dict[str, Any]) -> list[str]:
        """Validate diagnostics health, record presence, and target slot coverage."""
        errors: list[str] = []
        diag = payload.get("diagnostics", {})
        records = payload.get("records", [])

        if self.config.require_healthy and not diag.get("healthy", False):
            gates = ", ".join(diag.get("failed_gates", [])) or "unknown"
            errors.append(f"Diagnostics unhealthy (failed_gates: {gates}).")

        if not records:
            errors.append("No records extracted.")

        if self._target_slots:
            present_slots = {s.get("name") for s in diag.get("slots", []) if s.get("name")}
            if not present_slots and records:
                present_slots = set(records[0].keys())
            matched = sum(1 for s in self._target_slots if s in present_slots)
            coverage = matched / len(self._target_slots)
            if coverage < self.config.min_slot_coverage:
                missing = [s for s in self._target_slots if s not in present_slots]
                errors.append(
                    f"Target slot coverage {coverage:.2f} < {self.config.min_slot_coverage:.2f}; "
                    f"missing: {missing}"
                )

        return errors

    def _try_deterministic_heal(self, html: str | bytes) -> PipelineResult | None:
        """Attempt deterministic re-induction on raw and distilled HTML."""
        candidates_html: list[str | bytes] = [html]
        try:
            distilled = distill_html(html, format=DistillFormat.HTML)
            if distilled:
                candidates_html.append(distilled)
        except Exception:  # noqa: BLE001 - best-effort deterministic fallback
            pass

        for source in candidates_html:
            try:
                candidate = fit_html([source])
            except Exception:  # noqa: BLE001
                continue

            candidate = self._align_case_insensitive_slots(candidate)
            payload = candidate.extract_html_diagnostics(
                html, diag_config=self.config.diag_config
            )
            if not self._validate_payload(payload):
                records = payload.get("records", [])
                return PipelineResult(
                    records=records,
                    raw_json=json.dumps(records, ensure_ascii=False),
                    diagnostics=payload.get("diagnostics", {}),
                    healed=True,
                    strategy_used="deterministic",
                    model=candidate,
                )
        return None

    def _align_case_insensitive_slots(self, candidate: Model) -> Model:
        if not self._target_slots:
            return candidate
        target_by_lower = {s.lower(): s for s in self._target_slots}
        current_slots = _infer_target_slots(candidate)
        mapping = {
            slot: target_by_lower[slot.lower()]
            for slot in current_slots
            if slot not in self._target_slots and slot.lower() in target_by_lower
        }
        if not mapping:
            return candidate
        return candidate.bind_slots_dict({"rename": mapping})

    def _try_llm_heal(
        self,
        html: str | bytes,
        baseline_payload: dict[str, Any],
        initial_errors: list[str],
    ) -> PipelineResult:
        assert self.llm_caller is not None
        toolbox = EidosToolbox(
            model=self.model,
            html=html,
            diag_config=self.config.diag_config,
            allow_fetch_url=self.config.allow_fetch_url,
            default_distill_max_chars=self.config.distill_max_chars,
        )
        tools = openai_tool_schemas(include_fetch_url=self.config.allow_fetch_url)
        distilled_preview = distill_html(html, format=DistillFormat.HTML)[
            : self.config.distill_max_chars
        ]

        messages: list[dict[str, Any]] = [
            {
                "role": "system",
                "content": (
                    "You are an Eidos self-healing extraction agent. Use the provided tools "
                    "to inspect the distilled HTML, re-fit a candidate model if needed, "
                    "bind induced slot names to the required target_slots, and verify with "
                    "eidos_extract until diagnostics.healthy is true."
                ),
            },
            {
                "role": "user",
                "content": json.dumps(
                    {
                        "target_slots": list(self._target_slots),
                        "validation_errors": initial_errors,
                        "baseline_diagnostics": baseline_payload.get("diagnostics", {}),
                        "distilled_html_preview": distilled_preview,
                    },
                    ensure_ascii=False,
                ),
            },
        ]

        tool_trace: list[ToolStep] = []
        step_counter = 0

        for _ in range(max(1, self.config.max_steps)):
            response = _normalize_llm_response(self.llm_caller(messages=messages, tools=tools))
            if not response.tool_calls:
                break

            messages.append(
                {
                    "role": "assistant",
                    "content": response.content,
                    "tool_calls": [
                        {
                            "id": tc.id,
                            "type": "function",
                            "function": {
                                "name": tc.name,
                                "arguments": tc.arguments
                                if isinstance(tc.arguments, str)
                                else json.dumps(tc.arguments),
                            },
                        }
                        for tc in response.tool_calls
                    ],
                }
            )

            for tc in response.tool_calls:
                step_counter += 1
                parsed_args = (
                    json.loads(tc.arguments)
                    if isinstance(tc.arguments, str)
                    else dict(tc.arguments)
                )
                tool_res = toolbox.execute(tc.name, parsed_args)
                tool_trace.append(
                    ToolStep(
                        step=step_counter,
                        tool_name=tc.name,
                        arguments=parsed_args,
                        ok=tool_res.ok,
                        output_preview=tool_res.output_json[:500],
                    )
                )
                messages.append(
                    {
                        "role": "tool",
                        "tool_call_id": tc.id,
                        "name": tc.name,
                        "content": tool_res.output_json,
                    }
                )

        candidate = toolbox.candidate_model or self.model
        final_payload = candidate.extract_html_diagnostics(
            html, diag_config=self.config.diag_config
        )
        final_errors = self._validate_payload(final_payload)
        records = final_payload.get("records", [])

        if not final_errors:
            return PipelineResult(
                records=records,
                raw_json=json.dumps(records, ensure_ascii=False),
                diagnostics=final_payload.get("diagnostics", {}),
                healed=True,
                strategy_used="llm",
                model=candidate,
                tool_trace=tool_trace,
            )

        # Rollback: do not promote an invalid candidate model.
        baseline_records = baseline_payload.get("records", [])
        return PipelineResult(
            records=baseline_records,
            raw_json=json.dumps(baseline_records, ensure_ascii=False),
            diagnostics=baseline_payload.get("diagnostics", {}),
            healed=False,
            strategy_used="failed",
            model=self.model,
            tool_trace=tool_trace,
            validation_errors=final_errors,
        )
