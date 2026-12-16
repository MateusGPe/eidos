---
title: Python Package (eidos-html)
description: Complete reference for eidos-html, including tiered LLM self-healing, Exam Gates, MCP server, and competitive positioning.
---

`eidos-html` is the official Python package for **Eidos**—a C++20 deterministic HTML template induction and structured extraction engine compiled with `nanobind` (with `py.typed` PEP 561 type stubs).

Unlike selector-based parsers (`BeautifulSoup`, `Selectolax`, `Parsel`) or LLM-only scrapers (`ScrapeGraphAI`, `Crawl4AI`), `eidos-html` **automatically induces** a deterministic extraction model from raw HTML examples, validates every extraction with **Exam Gates**, and—when a site redesigns—runs a **tiered self-healing pipeline** that tries deterministic re-induction first and escalates to a **token-minimized LLM tool-calling loop** only as a last resort.

---

## Installation

Requires **Python 3.10+**.

```bash
pip install eidos-html
```

With optional **MCP server** support (`eidos-mcp`):

```bash
pip install "eidos-html[mcp]"
```

### Building from Source (Local CMake / Development)

```bash
cmake -S . -B build-py -DCMAKE_BUILD_TYPE=Release -DEIDOS_BUILD_PYTHON=ON
cmake --build build-py --target _eidos_py --parallel
```

To run scripts against a local CMake build without installing:

```bash
PYTHONPATH=build-py/python python examples/self_healing_pipeline.py
```

---

## 60-Second Quickstart

```python
import eidos

train_html = """
<section class="catalog">
  <article class="card _css_9a2f"><h3>Keyboard Pro</h3><span>$149.99</span></article>
  <article class="card _css_4b1c"><h3>USB-C Hub</h3><span>$49.00</span></article>
</section>
"""

# 1. Induce a deterministic model (zero LLMs, zero hand-written selectors)
model = eidos.fit_html([train_html])

# 2. Bind semantic slot names and required fields
model = model.bind_slots_dict({
    "rename": {"col_0": "title", "col_1": "price"},
    "required": ["title", "price"],
})

# 3. Extract structured records with Exam Gate diagnostics
payload = model.extract_html_diagnostics(train_html)
print(payload["records"])
print(payload["diagnostics"]["healthy"])  # True

# 4. Emit a reduced Jinja2 template or Pydantic v2 schema
print(model.emit_template(eidos.TemplateDialect.JINJA2))
print(model.export_schema(eidos.SchemaFormat.PYDANTIC))
```

---

## Tiered Self-Healing with LLM (`eidos.self_healing`)

Production scrapers fail when target websites rename CSS classes, wrap cards in new containers, or restructure markup. Pure-selector scrapers break silently; pure-LLM scrapers pay token/latency costs on every single page.

`SelfHealingPipeline` combines both worlds in **three tiers**:

```mermaid
flowchart TD
    A["HTML Input"] --> B["Tier 1: Baseline Model + Exam Gates"]
    B -->|"Healthy & valid"| C["Return records (0 LLM calls, sub-ms C++20)"]
    B -->|"Drift / gate failure"| D["Tier 2: Deterministic Re-Induction (raw + distilled HTML)"]
    D -->|"Healthy & valid"| E["Promote candidate & return (0 LLM calls)"]
    D -->|"Still failing"| F["Tier 3: Bounded LLM Tool Loop (EidosToolbox)"]
    F --> G["Inspect compact eidos_distill + run eidos_fit / eidos_bind_slots / eidos_extract"]
    G --> H{"Exam Gates & target_slots pass?"}
    H -->|"Yes"| E
    H -->|"No"| I["Rollback to baseline model"]
```

### Why Eidos's LLM Self-Healing Is Different

1. **Zero LLM cost on healthy pages**: 99%+ of runs execute purely in native C++20 (`Tier 1`).
2. **Deterministic repair before LLM escalation**: Minor container shifts are healed locally in C++ (`Tier 2`) without touching an API key.
3. **Token-minimized context**: When `Tier 3` triggers, the LLM receives a compact `eidos_distill` structural digest and `diagnostics` JSON—never raw megabytes of boilerplate DOM—and only needs to map slot names or choose `fit_mode`, not extract every record by hand.
4. **Hard Exam Gate verification & rollback**: The LLM cannot promote a broken or hallucinated model; `SelfHealingPipeline` validates `diagnostics.healthy`, record count, and `target_slots` coverage, rolling back on failure.
5. **Provider-agnostic**: Works with OpenAI, Anthropic, local Ollama/vLLM, or any callable matching `LLMToolCaller` (`openai_tool_schemas()` and `anthropic_tool_schemas()` are built in).

### Self-Healing Example

```python
import eidos
from eidos.self_healing import (
    LLMResponse,
    LLMToolCall,
    PipelineConfig,
    SelfHealingPipeline,
)

# Implement LLMToolCaller for your provider (OpenAI, Anthropic, Ollama, etc.)
def my_llm_caller(*, messages, tools) -> LLMResponse:
    # Example using OpenAI client:
    # resp = client.chat.completions.create(model="gpt-4o-mini", messages=messages, tools=tools)
    # msg = resp.choices[0].message
    # return LLMResponse(
    #     content=msg.content or "",
    #     tool_calls=[
    #         LLMToolCall(id=tc.id, name=tc.function.name, arguments=tc.function.arguments)
    #         for tc in (msg.tool_calls or [])
    #     ],
    # )
    ...

baseline = eidos.fit_html([v1_html]).bind_slots_dict(
    {"rename": {"col_0": "title", "col_1": "price"}}
)

pipeline = SelfHealingPipeline(
    model=baseline,
    llm_caller=my_llm_caller,
    config=PipelineConfig(
        target_slots=["title", "price"],
        min_slot_coverage=1.0,
        require_healthy=True,
        enable_deterministic_heal=True,
        enable_llm_heal=True,
        max_steps=5,
        distill_max_chars=12000,
    ),
)

result = pipeline.extract(drifted_v2_html)
print(result.strategy_used)   # "none" | "deterministic" | "llm" | "failed"
print(result.healed)          # True if model was repaired and promoted
print(result.records)         # Extracted records
print(result.tool_trace)      # Full audit trail of ToolStep invocations
```

See [`examples/self_healing_pipeline.py`](https://github.com/MateusGPe/eidos/blob/main/examples/self_healing_pipeline.py) for a complete runnable demo.

---

## Competitive Positioning: Eidos vs. Similar Python Packages

| Package | Paradigm | Layout Drift & Self-Healing | Speed & Cost | Compiled Outputs | Best Positioning |
| --- | --- | --- | --- | --- | --- |
| **`eidos-html`** | **Deterministic C++20 template induction** + optional tiered LLM heal | **Built-in Exam Gates** + deterministic re-fit + bounded token-minimized LLM tool loop | **C++20 / Lexbor native speed**; 0 LLM tokens on steady state | JSON, `rules.json`, Jinja2, Mustache, `xsel2`, JSON Schema, Pydantic v2, TypeScript | **Zero-selector structured extraction at scale with deterministic guarantees** |
| **Scrapling** | Adaptive CSS/XPath element-tracking parser + stealth/Playwright fetchers | Element-fingerprint similarity matching on selector miss | Fast Python/C parsing; 0 LLM tokens | Extracted elements / text | All-in-one anti-bot fetching + adaptive manual selectors |
| **AutoScraper** | Heuristic rule learner from sample strings | Re-matches learned path heuristics; fragile on major DOM redesigns | Pure Python; 0 LLM tokens | Learned rule JSON | Quick ad-hoc scripts on simple static pages |
| **Selectolax / BS4 / Parsel** | Manual CSS / XPath / tree parsers | None (hardcoded selectors silently return empty) | Selectolax is C-speed (Lexbor); BS4 is slower | Raw DOM nodes / strings | Low-level parsing when you own and maintain selectors |
| **Scrapy** | Full async crawling framework (uses Parsel) | None natively | High-concurrency crawling; 0 LLM tokens | Item pipelines (JSON/CSV/DB) | Industrial crawling orchestration (pair with `eidos` for extraction) |
| **Crawl4AI / ScrapeGraphAI** | LLM-first / RAG crawlers & Markdown converters | Native semantic tolerance via LLM | Slowest; recurring LLM token/API cost & latency per page | Markdown / LLM JSON | Unstructured or one-off pages where per-page LLM cost is acceptable |

### Where Eidos Excels

- **Automatic schema discovery without sample strings or selectors**: Unlike `Selectolax`, `BeautifulSoup`, `Parsel`, or `Scrapling` (where you still author initial selectors) or `AutoScraper` (where you supply sample values), `eidos.fit_html()` discovers repeating containers, aligns subtrees via Simple Tree Matching, prunes boilerplate by Shannon entropy, and infers typed slots automatically.
- **Noisy / hashed CSS resilience**: Automatically filters CSS-in-JS, CSS Module, and Tailwind arbitrary hashed classes—and can canonicalize classes by **CSS property signatures** (`css_analyze`) when built with Lexbor.
- **Deterministic Exam Gates**: `DiagConfig` catches container loss, SimHash drift, cardinality drops, fill-rate drops, and type-conformance regressions before bad data hits your database.
- **Compiled artifacts**: Export portable `rules.json` models, Jinja2/Mustache templates, `xsel2` pipelines, and Pydantic v2 / JSON Schema / TypeScript definitions.

### Honest Scope & Pairing

Eidos is a **template induction and structured extraction engine**, not an anti-bot HTTP fetcher, proxy rotator, or headless browser. For protected or JavaScript-rendered sites, fetch the HTML with `Playwright` (`eidos.integrations.fit_playwright` / `extract_playwright`), `Scrapy`, `httpx`, or `curl_cffi`, and pass the HTML to `eidos` for zero-selector extraction.

---

## Core Python API (`eidos`)

### Top-Level Functions

- **`fit_html(html_docs, config=None, *, context=None, css_buffers=(), css_store=None, css_config=None, css_store_json=None, **config_kwargs) -> Model`**
  Induces a `Model` from one or more HTML strings or `bytes`. Keyword arguments override fields on `FitConfig`. Raises `RuntimeError` on induction failure.
- **`fit_trees(docs, config=None, *, context=None, css_buffers=(), css_store=None, css_config=None, css_store_json=None, **config_kwargs) -> Model`**
  Induces a `Model` from pre-parsed `Document` instances.
- **`distill_html(html, config=None, *, context=None, css_buffers=(), css_store=None, css_config=None, css_store_json=None, **config_kwargs) -> str`**
  Distills HTML into a compact structural HTML, JSON, or overlay-HTML digest.
- **`distill_tree(doc, config=None, *, context=None, css_buffers=(), css_store=None, css_config=None, css_store_json=None, **config_kwargs) -> str`**
  Same as `distill_html` for a pre-parsed `Document`.
- **`load_rules(rules: dict | str | bytes) -> Model`** / **`load_rules_json(rules_json: str | bytes) -> Model`**
  Loads a previously saved `rules.json` payload into a `Model`.
- **`css_analyze(css_buffers, html_docs=(), reference_store=None, config=None, **config_kwargs) -> CssStore`** *(Lexbor builds only)*
  Analyzes CSS stylesheets and optional HTML documents into a `CssStore`.
- **`has_css_signatures() -> bool`**
  Returns `True` if compiled with the Lexbor CSS signature backend.
- **`available_toolkits() -> list[str]`**
  Returns the IDs of built-in CSS toolkit packs compiled into Eidos (e.g. `["tailwind", "css_in_js", "core_web"]`).
- **`available_languages() -> list[str]`**
  Returns the IDs of built-in language/locale packs compiled into Eidos (e.g. `["en", "pt", "currency_global"]`).

### `Model`

Supports context-manager (`with model:`), `.close()`, and `.is_closed`.

- **`extract_html(html, *, css_buffers=(), css_store=None, css_config=None, css_store_json=None) -> dict | list`**
  Extracts records as a parsed Python object (`{"records": [...]}` or `{"records": [...], "regions": {...}}`).
- **`extract_html_json(html, *, normalize_values=False, base_url=None, css_buffers=(), ...) -> str`**
  Returns raw JSON string; when `normalize_values=True`, normalizes numbers, currencies, ISO dates, and resolves relative URLs against `base_url`.
- **`extract_html_diagnostics(html, diag_config=None, *, css_buffers=(), ..., **diag_kwargs) -> dict`**
  Returns `{"records": [...], "diagnostics": {"healthy": bool, "failed_gates": [...], "slots": [...], ...}}`.
- **`extract_html_with_diagnostics(html, diag_config=None, ...) -> str`**
  Raw JSON string version of `extract_html_diagnostics`.
- **`extract_tree(...)` / `extract_tree_json(...)` / `extract_tree_diagnostics(...)` / `extract_tree_with_diagnostics(...)`**
  Zero-copy equivalents operating on pre-parsed `Document` objects.
- **`bind_slots(mapping_json: str | bytes) -> Model`** / **`bind_slots_dict(mapping: dict) -> Model`**
  Returns a new immutable `Model` with renamed slots (`{"rename": {"col_0": "title"}}`) and/or `{"required": ["title"]}` flags.
- **`emit_template(dialect: TemplateDialect = TemplateDialect.JINJA2) -> str`**
  Emits a reduced Jinja2 or Mustache template.
- **`export_schema(format: SchemaFormat = SchemaFormat.JSON_SCHEMA) -> str`**
  Compiles the induced schema to JSON Schema (Draft 2020-12), Pydantic v2 `BaseModel`, or TypeScript interface.
- **`export_xsel2_spec() -> str`** / **`export_xsel2() -> str`**
  Exports a runnable `xsel2` DSL pipeline.
- **`save_rules_json() -> str`** / **`save_rules() -> dict`**
  Serializes the model to portable `rules.json`.
- **`inspect_html(html: str | bytes) -> str`** / **`inspect_tree(doc: Document) -> str`**
  Renders a visual HTML debug overlay highlighting containers, slots, and outliers.

### `Document` & `Context`

- **`Document.parse(html: str | bytes) -> Document`**: Pre-parses HTML once for reuse across `fit_trees`, `distill_tree`, and `Model.extract_tree*`. Supports `with Document.parse(html) as doc:`, `.close()`, and `.is_closed`.
- **`Context()`**: Isolated runtime heuristics context (`Context.global_context()` returns the process-wide global context). Supports `with Context() as ctx:`, `.close()`, `.is_closed`:
  - `load_json(json: str | bytes, merge: bool = True) -> bool`
  - `save_json() -> str`
  - `reset() -> None`
  - `set_list(key: str, items: list[str]) -> bool`
  - `add_list_item(key: str, item: str) -> bool`
  - `set_map_entry(map_key: str, key: str, value: str) -> bool`
  - `set_float(key: str, value: float) -> bool`
  - `set_uint(key: str, value: int) -> bool`
  - Pack selection: `ctx.set_list("toolkits", ["core_web"])` / `ctx.set_list("languages", ["en"])` (preserves user customizations added via `add_list_item` / `set_map_entry`).

### Configuration Classes & Enums

#### `FitConfig`

| Field | Description |
| --- | --- |
| `similarity_threshold` | Structural similarity threshold for clustering (`float`) |
| `simhash_max_hamming` | Maximum 64-bit SimHash Hamming distance (`int`) |
| `ignore_hashed_classes` | Auto-filter CSS-in-JS / CSS Module / Tailwind hashed classes (`bool`) |
| `min_slot_entropy` | Minimum Shannon entropy for boilerplate pruning (`float`) |
| `wanted_seeds` | Seed strings/URLs to steer container discovery (`list[str]`) |
| `labeled_seeds` | Slot-labeled seed values `dict[str, list[str]]` |
| `fit_mode` | `FitMode.AUTO`, `FitMode.LIST`, `FitMode.PAGE`, or `FitMode.HYBRID` |
| `top_k_regions` | Number of top regions to induce in multi-region mode (`int`) |
| `keep_all_attrs` | Preserve all HTML attributes during induction (`bool`) |
| `enable_css_canonicalization` | Canonicalize classes via CSS property signatures (`bool`) |
| `enable_iterative_full_page` | Iteratively discover all repeating regions + `<head>` metadata (`bool`) |
| `deduplicate_text_mirror_attrs` | Deduplicate attributes that mirror element text (`bool`) |
| `enable_wrapper_contraction` | Collapse single-child wrapper elements (`bool`) |
| `enable_dbscan_clustering` | Enable DBSCAN clustering (`bool`) |
| `enable_token_lcs` | Enable token-level LCS alignment (`bool`) |
| `enable_partial_tree_alignment` | Enable partial tree alignment (`bool`) |
| `enable_minhash_lsh` | Enable MinHash LSH pre-bucketing (`bool`) |
| `enable_weighted_stm` | Enable weighted Simple Tree Matching (`bool`) |
| `enable_landmark_anchoring` | Enable landmark anchoring (`bool`) |
| `enable_context_propagation` | Enable context propagation (`bool`) |
| `enable_apted_alignment` | Enable bounded AP-TED cross-depth alignment (`bool`, default `False`) |
| `apted_max_nodes` | Node cap per tree for AP-TED (`int`, default `512`) |
| `enable_disjunctive_schemas` | Enable FiVaTech-style disjunctive (`OR`/variant) schema induction (`bool`, default `False`) |
| `enable_unordered_sibling_alignment` | Enable Hungarian unordered sibling alignment (`bool`, default `False`) |
| `enable_robust_locators` | Synthesize Robula+ / Montoto robust container locators (`bool`, default `False`) |
| `enable_bipartite_slot_matching` | Enable Hungarian bipartite slot matching on DOM drift (`bool`, default `False`) |
| `enable_sais_suffix_array` | Use O(N) SA-IS suffix array construction (`bool`, default `False`) |
| `enable_hdbscan_clustering` | Use HDBSCAN SimHash clustering (`bool`, default `False`) |
| `enable_multipage_exalg_trinity` | Enable EXALG / Trinity multi-page chrome pruning (`bool`, default `False`) |
| `enable_cetd_boilerplate_removal` | Enable CETD visual-block boilerplate removal (`bool`, default `False`) |

#### `DiagConfig` (Exam Gates)

| Field | Description |
| --- | --- |
| `min_required_fill_rate` | Minimum fill rate for required slots (`float`) |
| `min_type_conformance` | Minimum slot type conformance ratio (`float`) |
| `max_simhash_hamming` | Maximum SimHash Hamming drift allowed (`int`) |
| `min_record_count` | Minimum extracted record count (`int`) |
| `max_cardinality_drop_ratio` | Maximum allowed record-count drop ratio vs. baseline (`float`) |

#### `DistillConfig` & `CssConfig`

- **`DistillConfig`**: `top_k_containers`, `max_instances_per_container`, `max_text_chars`, `max_output_bytes`, `ignore_hashed_classes`, `format` (`DistillFormat.HTML | JSON | OVERLAY_HTML`), `enable_css_canonicalization`, `enable_cetd_boilerplate_removal`.
- **`CssConfig`** *(Lexbor builds)*: `min_prop_jaccard`, `max_simhash_hamming`, `include_inline_styles`, `resolve_local_links`, `base_dir`, `detect_minified`.

---

## Submodules Reference

### `eidos.integrations`

Zero-dependency adapters for stdlib `urllib.request` and live Playwright `Page` objects:

- `fetch_url_html(url, *, timeout=15.0, headers=None) -> bytes`
- `fit_url(urls, *, timeout=15.0, headers=None, **fit_kwargs) -> Model`
- `extract_url(model, url, *, timeout=15.0, headers=None, normalize_values=False, base_url=None, **extract_kwargs) -> str`
- `fit_playwright(pages, **fit_kwargs) -> Model`
- `extract_playwright(model, page, *, normalize_values=False, base_url=None, **extract_kwargs) -> str`

### `eidos.self_healing`

- **`PipelineConfig`**: `target_slots`, `min_slot_coverage` (`1.0`), `require_healthy` (`True`), `enable_deterministic_heal` (`True`), `enable_llm_heal` (`True`), `max_steps` (`5`), `distill_max_chars` (`12000`), `allow_fetch_url` (`False`), `diag_config`.
- **`PipelineResult`**: `records`, `raw_json`, `diagnostics`, `healed`, `strategy_used` (`"none" | "deterministic" | "llm" | "failed"`), `model`, `tool_trace`, `validation_errors`.
- **`LLMToolCall(id, name, arguments)`**, **`LLMResponse(content="", tool_calls=[])`**, **`LLMToolCaller`** (`Protocol`).
- **`SelfHealingPipeline(model, *, llm_caller=None, config=None)`**: `.extract(html) -> PipelineResult`.

### `eidos.tools`

Provider-agnostic tool execution & schema helpers for custom agent loops:

- **`openai_tool_schemas(*, include_fetch_url=False) -> list[dict]`**
- **`anthropic_tool_schemas(*, include_fetch_url=False) -> list[dict]`**
- **`EidosToolbox(model=None, html="", candidate_model=None, base_url=None, diag_config=None, allow_fetch_url=False, default_distill_max_chars=12000)`**:
  Executes `eidos_distill`, `eidos_extract`, `eidos_fit`, `eidos_bind_slots`, `eidos_export_schema`, and optional `fetch_url` via `.execute(tool_name, arguments) -> ToolResult(ok, output_json)`.

### `eidos.mcp_server` (`eidos-mcp`)

Optional Model Context Protocol server (`pip install "eidos-html[mcp]"`):

```bash
eidos-mcp --transport stdio --model-dir ./eidos_models
# or via uv:
uv run --with mcp eidos-mcp --help
```

- **Flags**: `--transport {stdio,sse,streamable-http}`, `--host`, `--port`, `--allow-fetch-url` (blocks loopback/private/link-local IPs), `--model-dir`, `--max-sessions` (`64`), `--max-html-bytes` (`10485760`).
- **Tools**: `eidos_load_html`, `eidos_distill`, `eidos_fit`, `eidos_bind_slots`, `eidos_extract`, `eidos_export_schema`, `eidos_save_model`, `eidos_load_model`, `eidos_session_info`, `eidos_close_session`.
