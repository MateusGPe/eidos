"""Demo: Eidos tiered deterministic + LLM tool-calling self-healing pipeline.

Run with:
    python examples/self_healing_pipeline.py
"""

from __future__ import annotations

import json
from typing import Any

import eidos
from eidos.self_healing import LLMResponse, LLMToolCall, PipelineConfig, SelfHealingPipeline

V1_HTML = """
<html><body>
<section class="grid">
  <article class="card"><a class="cta" href="/p/1">Item A</a><span class="price">$10.00</span></article>
  <article class="card"><a class="cta" href="/p/2">Item B</a><span class="price">$20.50</span></article>
  <article class="card"><a class="cta" href="/p/3">Item C</a><span class="price">$30.00</span></article>
</section>
</body></html>
"""

V2_DRIFTED_HTML = """
<html><body>
<main id="v2-store">
  <div class="shelf">
    <div class="tile"><a class="buy" href="/v2/1">Alpha</a><em class="cost">$12.00</em></div>
    <div class="tile"><a class="buy" href="/v2/2">Beta</a><em class="cost">$24.00</em></div>
    <div class="tile"><a class="buy" href="/v2/3">Gamma</a><em class="cost">$36.00</em></div>
  </div>
</main>
</body></html>
"""


def demo_llm_caller(*, messages: list[dict[str, Any]], tools: list[dict[str, Any]]) -> LLMResponse:
    """Replace this stub with an OpenAI/Anthropic client call using `messages` and `tools`."""
    tool_turns = sum(1 for m in messages if m.get("role") == "assistant")
    if tool_turns == 0:
        return LLMResponse(
            tool_calls=[
                LLMToolCall(id="call_1", name="eidos_distill", arguments={"format": "html"}),
                LLMToolCall(id="call_2", name="eidos_fit", arguments={"fit_mode": "auto"}),
            ]
        )
    if tool_turns == 1:
        return LLMResponse(
            tool_calls=[
                LLMToolCall(
                    id="call_3",
                    name="eidos_bind_slots",
                    arguments={"mapping": {"buy": "cta", "buy_href": "cta_href", "cost": "price"}},
                ),
                LLMToolCall(id="call_4", name="eidos_extract", arguments={"use_candidate": True}),
            ]
        )
    return LLMResponse(content="Healed model verified.")


def main() -> None:
    baseline_model = eidos.fit_html([V1_HTML])
    pipeline = SelfHealingPipeline(
        model=baseline_model,
        llm_caller=demo_llm_caller,
        config=PipelineConfig(target_slots=["cta", "cta_href", "price"], max_steps=5),
    )

    res_v1 = pipeline.extract(V1_HTML)
    print("V1:", res_v1.strategy_used, "healed=", res_v1.healed, "records=", len(res_v1.records))

    res_v2 = pipeline.extract(V2_DRIFTED_HTML)
    print("V2:", res_v2.strategy_used, "healed=", res_v2.healed)
    print("Tool trace:", [t.tool_name for t in res_v2.tool_trace])
    print("Records:", json.dumps(res_v2.records, indent=2))


if __name__ == "__main__":
    main()
