from __future__ import annotations

import json
from typing import Any

import eidos
from eidos.self_healing import (
    LLMResponse,
    LLMToolCall,
    PipelineConfig,
    SelfHealingPipeline,
)
from eidos.tools import EidosToolbox, anthropic_tool_schemas, openai_tool_schemas


INITIAL_HTML = """
<html><body>
<section class="grid">
  <article class="card"><a class="cta" href="/p/1">Item A</a><span class="price">$10.00</span></article>
  <article class="card"><a class="cta" href="/p/2">Item B</a><span class="price">$20.50</span></article>
  <article class="card"><a class="cta" href="/p/3">Item C</a><span class="price">$30.00</span></article>
</section>
</body></html>
"""

# Container tag/path changed completely, but inner slot names match.
DRIFTED_CONTAINER_HTML = """
<html><body>
<header><nav>Menu</nav></header>
<main id="app">
  <div class="wrapper">
    <ul class="catalog-list">
      <li class="row"><a class="cta" href="/p/10">Widget X</a><span class="price">$45.00</span></li>
      <li class="row"><a class="cta" href="/p/11">Widget Y</a><span class="price">$55.00</span></li>
      <li class="row"><a class="cta" href="/p/12">Widget Z</a><span class="price">$65.00</span></li>
    </ul>
  </div>
</main>
</body></html>
"""

# Both container AND semantic class names drifted (cta -> buy, price -> cost).
DRIFTED_SLOTS_HTML = """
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


def test_healthy_extraction_skips_healing() -> None:
    model = eidos.fit_html([INITIAL_HTML])
    called = False

    def fake_llm(*, messages: list[dict[str, Any]], tools: list[dict[str, Any]]) -> LLMResponse:
        nonlocal called
        called = True
        return LLMResponse(content="should not be called")

    pipeline = SelfHealingPipeline(model=model, llm_caller=fake_llm)
    result = pipeline.extract(INITIAL_HTML)

    assert not called
    assert result.healed is False
    assert result.strategy_used == "none"
    assert len(result.records) == 3
    assert result.diagnostics["healthy"] is True
    assert result.tool_trace == []


def test_deterministic_healing_on_container_drift() -> None:
    model = eidos.fit_html([INITIAL_HTML])
    llm_called = False

    def fake_llm(*, messages: list[dict[str, Any]], tools: list[dict[str, Any]]) -> LLMResponse:
        nonlocal llm_called
        llm_called = True
        return LLMResponse(content="should not be called")

    pipeline = SelfHealingPipeline(
        model=model,
        llm_caller=fake_llm,
        config=PipelineConfig(target_slots=["cta", "cta_href", "price"]),
    )
    result = pipeline.extract(DRIFTED_CONTAINER_HTML)

    assert not llm_called
    assert result.healed is True
    assert result.strategy_used == "deterministic"
    assert len(result.records) == 3
    assert result.records[0]["cta"] == "Widget X"
    assert result.records[0]["price"] == "$45.00"
    assert pipeline.model is result.model


def test_llm_tool_loop_heals_drifted_slots_and_promotes_model() -> None:
    model = eidos.fit_html([INITIAL_HTML])
    step = 0

    def scripted_llm(*, messages: list[dict[str, Any]], tools: list[dict[str, Any]]) -> LLMResponse:
        nonlocal step
        step += 1
        if step == 1:
            return LLMResponse(
                tool_calls=[
                    LLMToolCall(id="tc_1", name="eidos_distill", arguments={"format": "html"}),
                    LLMToolCall(id="tc_2", name="eidos_fit", arguments={"fit_mode": "auto"}),
                ]
            )
        if step == 2:
            return LLMResponse(
                tool_calls=[
                    LLMToolCall(
                        id="tc_3",
                        name="eidos_bind_slots",
                        arguments={"mapping": {"buy": "cta", "buy_href": "cta_href", "cost": "price"}},
                    ),
                    LLMToolCall(id="tc_4", name="eidos_extract", arguments={"use_candidate": True}),
                ]
            )
        return LLMResponse(content="Model healed and verified.")

    pipeline = SelfHealingPipeline(
        model=model,
        llm_caller=scripted_llm,
        config=PipelineConfig(
            target_slots=["cta", "cta_href", "price"],
            max_steps=5,
        ),
    )
    result = pipeline.extract(DRIFTED_SLOTS_HTML)

    assert result.healed is True
    assert result.strategy_used == "llm"
    assert result.diagnostics["healthy"] is True
    assert len(result.records) == 3
    assert result.records[0] == {"cta": "Alpha", "cta_href": "/v2/1", "price": "$12.00"}
    assert [t.tool_name for t in result.tool_trace] == [
        "eidos_distill",
        "eidos_fit",
        "eidos_bind_slots",
        "eidos_extract",
    ]
    assert pipeline.model is result.model

    # Subsequent extraction with the promoted model needs no healing.
    follow_up = pipeline.extract(DRIFTED_SLOTS_HTML)
    assert follow_up.healed is False
    assert follow_up.strategy_used == "none"


def test_validation_gate_rolls_back_on_bad_heal_and_respects_budget() -> None:
    model = eidos.fit_html([INITIAL_HTML])

    def bad_llm(*, messages: list[dict[str, Any]], tools: list[dict[str, Any]]) -> LLMResponse:
        # Keeps fitting without binding required target slots, exceeding max_steps=2.
        return LLMResponse(
            tool_calls=[LLMToolCall(id="tc_loop", name="eidos_fit", arguments={"fit_mode": "auto"})]
        )

    pipeline = SelfHealingPipeline(
        model=model,
        llm_caller=bad_llm,
        config=PipelineConfig(
            target_slots=["cta", "cta_href", "price"],
            max_steps=2,
        ),
    )
    result = pipeline.extract(DRIFTED_SLOTS_HTML)

    assert result.healed is False
    assert result.strategy_used == "failed"
    assert pipeline.model is model
    assert result.model is model
    assert len(result.tool_trace) == 2
    assert result.validation_errors


def test_empty_html_fails_gracefully() -> None:
    model = eidos.fit_html([INITIAL_HTML])
    pipeline = SelfHealingPipeline(model=model)
    result = pipeline.extract("")

    assert result.healed is False
    assert result.strategy_used == "failed"
    assert result.records == []
    assert pipeline.model is model


def test_tool_schemas_and_toolbox_unknown_tool() -> None:
    oa = openai_tool_schemas()
    ant = anthropic_tool_schemas()
    assert len(oa) == 5
    assert len(ant) == 5
    assert {t["function"]["name"] for t in oa} == {
        "eidos_distill",
        "eidos_extract",
        "eidos_fit",
        "eidos_bind_slots",
        "eidos_export_schema",
    }
    assert {t["name"] for t in ant} == {t["function"]["name"] for t in oa}

    model = eidos.fit_html([INITIAL_HTML])
    toolbox = EidosToolbox(model=model, html=INITIAL_HTML)
    res = toolbox.execute("nonexistent_tool", {})
    payload = json.loads(res.output_json)
    assert res.ok is False
    assert "error" in payload
