---
title: Python & WebAssembly Bindings
description: eidos-html Python API, integrations, self-healing, MCP server, and eidos_wasm Emscripten bindings.
---

Eidos provides optional language bindings in [`bindings/python/eidos_py.cpp`](../bindings/python/eidos_py.cpp) and [`bindings/wasm/eidos_wasm.cpp`](../bindings/wasm/eidos_wasm.cpp).

---

## Python (`eidos` / `_eidos_py` via `nanobind`)

> **Full Python Package Documentation:** See [Python Package (`eidos-html`)](/eidos/python/) for the complete `eidos-html` API reference (`FitConfig`, `DiagConfig`, `DistillConfig`, `CssConfig`), tiered LLM self-healing (`SelfHealingPipeline`), `EidosToolbox`, `eidos-mcp`, and competitive positioning.

### Installing & Building

Install from PyPI (or build from source with `scikit-build-core`):

```bash
pip install eidos-html
```

Or build the extension module directly with CMake (`EIDOS_BUILD_PYTHON=ON`, requiring Python `Interpreter` and `Development.Module` components; `nanobind` `v2.5.0` is fetched via CPM):

```bash
cmake -S . -B build-py -DCMAKE_BUILD_TYPE=Release -DEIDOS_BUILD_PYTHON=ON
cmake --build build-py --target _eidos_py --parallel
```

### API Reference

Package `eidos` provides typed, thread-safe RAII wrappers (`py.typed`) around `_eidos_py`:

#### Configs & Enums

- **`FitConfig`**, **`DiagConfig`**, **`DistillConfig`**, **`CssConfig`** (Lexbor builds only): Typed config classes mirroring `eidos_config_t`, `eidos_diag_config_t`, `eidos_distill_config_t`, and `eidos_css_config_t`. Top-level helpers (`fit_html`, `distill_html`, etc.) also accept config fields as keyword arguments.
- **`FitMode`**: `AUTO`, `LIST`, `PAGE`, `HYBRID`
- **`DistillFormat`**: `HTML`, `JSON`, `OVERLAY_HTML`
- **`TemplateDialect`**: `JINJA2`, `MUSTACHE`
- **`SchemaFormat`**: `JSON_SCHEMA`, `PYDANTIC`, `TYPESCRIPT`
- **`has_css_signatures() -> bool`**: Returns `True` when built with the Lexbor CSS signature backend.

#### Core Functions & Handles

- **`Context()`**: Runtime heuristics context (`Context.global_context()` returns the process-wide global context; supports `with Context() as ctx:`, `.close()`, `.is_closed`).
  - `load_json(json: str | bytes, merge: bool = True) -> bool`
  - `save_json() -> str`
  - `reset() -> None`
  - `set_list(key: str, items: list[str]) -> bool`
  - `add_list_item(key: str, item: str) -> bool`
  - `set_map_entry(map_key: str, key: str, value: str) -> bool`
  - `set_float(key: str, value: float) -> bool`
  - `set_uint(key: str, value: int) -> bool`
- **`Document.parse(html: str | bytes) -> Document`**: Pre-parses HTML once into an RAII `Document` handle (supports `with Document.parse(html) as doc:`, `.close()`, `.is_closed`) for reuse across `fit_trees`, `distill_tree`, and `Model.extract_tree*`.
- **`fit_html(html_docs, config: FitConfig | None = None, *, context=None, css_buffers=(), css_store=None, css_config=None, css_store_json=None, **config_kwargs) -> Model`**: Induces a `Model` from HTML strings/bytes. Raises `RuntimeError` if induction fails.
- **`fit_trees(docs: list[Document], config: FitConfig | None = None, *, ...) -> Model`**: Induces a `Model` directly from pre-parsed `Document` instances.
- **`distill_html(html: str | bytes, config: DistillConfig | None = None, *, context=None, css_buffers=(), css_store=None, css_config=None, css_store_json=None, **config_kwargs) -> str`** and **`distill_tree(doc: Document, ...)`**: Distills HTML into a compact structural HTML, JSON, or overlay-HTML digest.
- **`load_rules(rules: dict | str | bytes) -> Model`** / **`load_rules_json(rules_json: str | bytes) -> Model`**: Loads a `rules.json` dict or JSON string into a `Model`.
- **`css_analyze(css_buffers, html_docs=(), reference_store=None, config: CssConfig | None = None, **config_kwargs) -> CssStore`** *(Lexbor builds only)*: Analyzes CSS and HTML into a `CssStore` (`export_json()`, `export_dict()`, `match_json()`, `match()`).
- **`available_toolkits() -> list[str]`** / **`available_languages() -> list[str]`**: Returns the IDs of built-in CSS toolkit and language/locale packs compiled into Eidos.

#### `Model` Methods

`Model` supports context-manager / `.close()` / `.is_closed` lifecycle management:

- **`extract_html(html, *, css_buffers=(), css_store=None, css_config=None, css_store_json=None) -> dict`** / **`extract_tree(doc, ...)`**: Returns parsed JSON `{"records": [...]}` (plus `"regions"` for multi-region/full-page models).
- **`extract_html_json(html, *, normalize_values=False, base_url=None, ...)`** / **`extract_tree_json(doc, ...)`**: Returns the raw JSON string, optionally normalizing numbers, currencies, ISO dates, and relative URLs.
- **`extract_html_diagnostics(html, diag_config: DiagConfig | None = None, *, ..., **diag_kwargs) -> dict`** / **`extract_tree_diagnostics(doc, ...)`** (and `*_with_diagnostics(...) -> str`): Returns `{"records": [...], "diagnostics": {...}}` with Exam Gate verdicts.
- **`bind_slots(mapping_json: str | bytes) -> Model`** / **`bind_slots_dict(mapping: dict) -> Model`**: Returns a new immutable `Model` with renamed slots and `required`/`optional` flags.
- **`emit_template(dialect: TemplateDialect = TemplateDialect.JINJA2) -> str`**: Emits a reduced Jinja2 or Mustache template.
- **`save_rules_json() -> str`** / **`save_rules() -> dict`**: Serializes the model to `rules.json`.
- **`export_xsel2_spec() -> str`** / **`export_xsel2() -> str`**: Exports a runnable `xsel2` DSL pipeline.
- **`export_schema(format: SchemaFormat = SchemaFormat.JSON_SCHEMA) -> str`**: Compiles the induced schema to JSON Schema (Draft 2020-12), Pydantic v2 `BaseModel`, or TypeScript interface.
- **`inspect_html(html: str | bytes) -> str`** / **`inspect_tree(doc: Document) -> str`**: Renders a visual HTML debug overlay.

### Example

```python
import eidos

ctx = eidos.Context()
ctx.set_list("currency_prefixes", ["R$", "$"])

with open("train.html", "rb") as f:
    train_html = f.read()
with open("styles.css", "rb") as f:
    css = f.read()

model = eidos.fit_html(
    [train_html],
    similarity_threshold=0.65,
    context=ctx,
    enable_css_canonicalization=True,
    css_buffers=[css],
)

with open("test.html", "rb") as f:
    result = model.extract_html(f.read(), css_buffers=[css])
print(result["records"])

rules = model.save_rules_json()
reloaded = eidos.load_rules_json(rules)
print(reloaded.emit_template(eidos.TemplateDialect.JINJA2))
```

### URL & Playwright Integrations (`eidos.integrations`)

Zero-dependency helpers for fetching URLs via stdlib `urllib.request` or extracting from live Playwright `Page` objects:

- `fetch_url_html(url, *, timeout=15.0, headers=None) -> bytes`
- `fit_url(urls, *, timeout=15.0, headers=None, **fit_kwargs) -> Model`
- `extract_url(model, url, *, timeout=15.0, headers=None, normalize_values=False, base_url=None, **extract_kwargs) -> str`
- `fit_playwright(pages, **fit_kwargs) -> Model`
- `extract_playwright(model, page, *, normalize_values=False, base_url=None, **extract_kwargs) -> str`

### Tiered Self-Healing Pipeline (`eidos.self_healing` & `eidos.tools`)

For production scrapers facing site drift, `SelfHealingPipeline` combines deterministic fallback with an optional provider-agnostic `LLMToolCaller`:

- **`SelfHealingPipeline(model, *, llm_caller=None, config: PipelineConfig | None = None)`**: Runs `extract(html)` with validation against `target_slots`, `min_slot_coverage`, and `require_healthy`; on failure, attempts deterministic re-fit/re-alignment (`enable_deterministic_heal`) before escalating to an LLM tool-calling loop (`enable_llm_heal`, bounded by `max_steps`).
- **`PipelineResult`**: Returns `records`, `raw_json`, `diagnostics`, `healed`, `strategy_used` (`"none" | "deterministic" | "llm" | "failed"`), updated `model`, `tool_trace`, and `validation_errors`.
- **`eidos.tools`**: Exposes `EidosToolbox`, `openai_tool_schemas()`, and `anthropic_tool_schemas()` for `eidos_distill`, `eidos_extract`, `eidos_fit`, `eidos_bind_slots`, `eidos_export_schema`, and optional `fetch_url`. See [`examples/self_healing_pipeline.py`](../examples/self_healing_pipeline.py).

---

## WebAssembly (`eidos_wasm` via Emscripten)

### Building

Configure with `emcmake` (which sets `EMSCRIPTEN` and automatically enables `EIDOS_BUILD_WASM=ON` with `-fexceptions`):

```bash
emcmake cmake -S . -B build-wasm -DCMAKE_BUILD_TYPE=Release
cmake --build build-wasm --target eidos_wasm --parallel
```

This produces a modularized Emscripten bundle exporting `createEidosModule` (`-sMODULARIZE=1 -sEXPORT_NAME=createEidosModule`).

### API Reference

Embind exports:

- **`StringList`** (`std::vector<std::string>`)
- **`EidosContext`**: Runtime heuristics context.
  - `new Module.EidosContext()`
  - `loadJson(json: string, merge: boolean) -> boolean`
  - `saveJson() -> string`
  - `reset() -> void`
  - `setList(key: string, items: StringList) -> boolean`
  - `addListItem(key: string, item: string) -> boolean`
- **`availableToolkits() -> StringList`** / **`availableLanguages() -> StringList`**: Returns the IDs of built-in CSS toolkit and language/locale packs compiled into Eidos.
- **`fitHtmlBatch(html_docs: StringList) -> EidosModel`**
  Fits a model using `eidos_default_config()`.
- **`fitHtmlBatchWithContext(html_docs: StringList, ctx: EidosContext | null) -> EidosModel`**
- **`fitHtmlBatchWithCss(html_docs: StringList, css_buffers: StringList, enable_css_canonicalization: boolean, ctx: EidosContext | null) -> EidosModel`**
- **`fitHtmlBatchFullPage(html_docs: StringList, enable_iterative_full_page: boolean, ctx: EidosContext | null) -> EidosModel`**
- **`fitHtmlBatchConfigured(html_docs: StringList, css_buffers: StringList, fit_cfg: FitConfig, wanted_seeds: StringList, labeled_seeds: LabeledSeedList, ctx: EidosContext | null) -> EidosModel`**
  Accepts `defaultFitConfig()` with overrides including `enableAptedAlignment`, `aptedMaxNodes`, `enableDisjunctiveSchemas`, `enableUnorderedSiblingAlignment`, `enableRobustLocators`, `enableBipartiteSlotMatching`, `enableSaisSuffixArray`, `enableHdbscanClustering`, `enableMultipageExalgTrinity`, and `enableCetdBoilerplateRemoval`.
- **`distillHtml(html: string, format: string) -> string`**
  Distills `html` (`"html"` or `"json"`).
- **`distillHtmlWithContext(html: string, format: string, ctx: EidosContext | null) -> string`**
- **`distillHtmlWithCss(html: string, format: string, css_buffers: StringList, enable_css_canonicalization: boolean, ctx: EidosContext | null) -> string`**
- **`distillHtmlConfigured(html: string, format: string, css_buffers: StringList, enable_css_canonicalization: boolean, enable_cetd_boilerplate_removal: boolean, ctx: EidosContext | null) -> string`**
- **`EidosModel.extractHtmlJson(html: string) -> string`**
  Returns JSON `{"records": [...]}` (falls back to `'{"records":[]}'` on failure).
- **`EidosModel.extractHtmlWithCss(html: string, css_buffers: StringList) -> string`**
  Extracts records with CSS property-signature canonicalization enabled.
- **`EidosModel.extractHtmlConfigured(html: string, css_buffers: StringList, normalize_values: boolean, base_url: string, enable_bipartite_slot_matching: boolean) -> string`**
- **`EidosModel.extractHtmlWithDiagnostics(html: string) -> string`**
  Returns JSON `{"records":[...],"diagnostics":{...}}`.
- **`EidosModel.extractHtmlWithDiagConfigured(html: string, css_buffers: StringList, normalize_values: boolean, base_url: string, enable_bipartite_slot_matching: boolean, diag_cfg: DiagConfig) -> string`**
- **`EidosModel.bindSlots(mappingJson: string) -> EidosModel`**
  Returns a new immutable `EidosModel` with updated slot names/flags.
- **`EidosModel.emitTemplate(dialect: number) -> string`**
  `0` for Jinja2, `1` for Mustache.
- **`EidosModel.saveRulesJson() -> string`**
- **`EidosModel.exportXsel2Spec() -> string`**

### Example

```js
import createEidosModule from "./eidos_wasm.js";

const Module = await createEidosModule();
const ctx = new Module.EidosContext();
ctx.loadJson(JSON.stringify({ currency_prefixes: ["R$", "$"] }), true);

const docs = new Module.StringList();
docs.push_back(trainHtml);

const css = new Module.StringList();
css.push_back(stylesCss);

const model = Module.fitHtmlBatchWithCss(docs, css, true, ctx);
const json = JSON.parse(model.extractHtmlWithCss(testHtml, css));
console.log(json.records);

model.delete();
css.delete();
docs.delete();
ctx.delete();
```

---

## Model Context Protocol (MCP) Server

Eidos ships an optional MCP server (`eidos-mcp` / `python -m eidos.mcp_server`) exposing multi-session HTML loading, distillation, model induction (`fit`), slot binding, extraction with diagnostics, schema export, and sandboxed model persistence.

### Installation

```bash
pip install "eidos-html[mcp]"
# or run without modifying your environment using uv:
uv run --with mcp eidos-mcp --help
```

### CLI Options

- `--transport {stdio,sse,streamable-http}` (default: `stdio`)
- `--host` / `--port` (defaults: `127.0.0.1` / `8000` for `sse` and `streamable-http`)
- `--allow-fetch-url` — enable remote `http`/`https` URL fetching in `eidos_load_html` (disabled by default; blocks loopback/private/link-local IPs)
- `--model-dir <path>` — sandbox directory for `eidos_save_model` and `eidos_load_model` (default: current working directory)
- `--max-sessions <int>` — maximum concurrent sessions before LRU eviction (default: `64`)
- `--max-html-bytes <int>` — maximum HTML payload size in bytes (default: `10485760`)

### Exposed MCP Tools

- `eidos_load_html` — load HTML (raw string or URL when `--allow-fetch-url` is enabled) into a session
- `eidos_distill` — distill session HTML (`html`, `json`, or `overlay_html`)
- `eidos_fit` — induce a `Model` from session HTML
- `eidos_bind_slots` — rename slots and set `required`/`optional` flags on the session model
- `eidos_extract` — extract records (with diagnostics and optional value normalization)
- `eidos_export_schema` — export JSON Schema, Pydantic, or TypeScript definitions
- `eidos_save_model` / `eidos_load_model` — persist/reload `rules.json` within `--model-dir`
- `eidos_session_info` / `eidos_close_session` — inspect or close active sessions

### `mcpServers` Configuration (`uv run`)

```json
{
  "mcpServers": {
    "eidos": {
      "command": "uv",
      "args": [
        "run",
        "--with",
        "mcp",
        "python",
        "-m",
        "eidos.mcp_server",
        "--model-dir",
        "./eidos_models"
      ]
    }
  }
}
```

