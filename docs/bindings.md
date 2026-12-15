# Python & WebAssembly Bindings

Eidos provides optional language bindings in [`bindings/python/eidos_py.cpp`](../bindings/python/eidos_py.cpp) and [`bindings/wasm/eidos_wasm.cpp`](../bindings/wasm/eidos_wasm.cpp).

---

## Python (`eidos` / `_eidos_py` via `nanobind`)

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

Package `eidos` exposes:

- **`Context()`**: Runtime heuristics context (`Context.global_context()` returns the process-wide global context).
  - `load_json(json: str, merge: bool = True) -> bool`
  - `save_json() -> str`
  - `reset() -> None`
  - `set_list(key: str, items: list[str]) -> bool`
  - `add_list_item(key: str, item: str) -> bool`
  - `set_map_entry(map_key: str, key: str, value: str) -> bool`
  - `set_float(key: str, value: float) -> bool`
  - `set_uint(key: str, value: int) -> bool`
- **`fit_html(html_docs, similarity_threshold=0.65, simhash_max_hamming=12, ignore_hashed_classes=True, min_slot_entropy=0.05, wanted_seeds=[], labeled_seeds={}, context=None, enable_css_canonicalization=False, css_buffers=[], css_store_json="", enable_iterative_full_page=False) -> Model`**
  Induces a `Model` from a list of HTML strings. Raises `RuntimeError` if induction fails.
- **`distill_html(html, top_k_containers=3, max_instances_per_container=2, max_text_chars=120, max_output_bytes=16384, ignore_hashed_classes=True, format="html", context=None, enable_css_canonicalization=False, css_buffers=[], css_store_json="") -> str`**
  Distills `html` into a compact structural HTML or JSON digest.
- **`load_rules_json(rules_json: str) -> Model`**
  Loads a serialized `rules.json` string into a `Model`. Raises `RuntimeError` if invalid.
- **`Model.extract_html_json(html: str, css_buffers=[], css_store_json="") -> str`**
  Extracts records from `html` and returns a JSON string `{"records": [...]}`.
- **`Model.extract_html_with_diagnostics(html: str, min_required_fill_rate=0.90, min_type_conformance=0.80, max_simhash_hamming=0, min_record_count=1, max_cardinality_drop_ratio=0.0, css_buffers=[], css_store_json="") -> str`**
  Extracts records alongside telemetry and Exam Gate verdicts (`{"records":[...],"diagnostics":{...}}`).
- **`Model.bind_slots(mapping_json: str) -> Model`**
  Returns a new immutable `Model` with renamed slots and `required`/`optional` flags.
- **`Model.emit_template(dialect: str = "jinja2") -> str`**
  Emits a reduced template (`"jinja2"` or `"mustache"`).
- **`Model.save_rules_json() -> str`**
  Serializes the model to `rules.json`.
- **`Model.export_xsel2_spec() -> str`**
  Exports a runnable `xsel2` DSL pipeline.

### Example

```python
import json
from pathlib import Path
import eidos

ctx = eidos.Context()
ctx.load_json(json.dumps({"currency_prefixes": ["R$", "$"]}))

train_html = Path("train.html").read_text(encoding="utf-8")
css = Path("styles.css").read_text(encoding="utf-8")

model = eidos.fit_html(
    [train_html],
    similarity_threshold=0.65,
    context=ctx,
    enable_css_canonicalization=True,
    css_buffers=[css],
)

result = json.loads(model.extract_html_json(Path("test.html").read_text(encoding="utf-8"), css_buffers=[css]))
print(result["records"])

rules = model.save_rules_json()
reloaded = eidos.load_rules_json(rules)
print(reloaded.emit_template("jinja2"))
```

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
- **`fitHtmlBatch(html_docs: StringList) -> EidosModel`**
  Fits a model using `eidos_default_config()`.
- **`fitHtmlBatchWithContext(html_docs: StringList, ctx: EidosContext | null) -> EidosModel`**
- **`fitHtmlBatchWithCss(html_docs: StringList, css_buffers: StringList, enable_css_canonicalization: boolean, ctx: EidosContext | null) -> EidosModel`**
- **`fitHtmlBatchFullPage(html_docs: StringList, enable_iterative_full_page: boolean, ctx: EidosContext | null) -> EidosModel`**
- **`distillHtml(html: string, format: string) -> string`**
  Distills `html` (`"html"` or `"json"`).
- **`distillHtmlWithContext(html: string, format: string, ctx: EidosContext | null) -> string`**
- **`distillHtmlWithCss(html: string, format: string, css_buffers: StringList, enable_css_canonicalization: boolean, ctx: EidosContext | null) -> string`**
- **`EidosModel.extractHtmlJson(html: string) -> string`**
  Returns JSON `{"records": [...]}` (falls back to `'{"records":[]}'` on failure).
- **`EidosModel.extractHtmlWithCss(html: string, css_buffers: StringList) -> string`**
  Extracts records with CSS property-signature canonicalization enabled.
- **`EidosModel.extractHtmlWithDiagnostics(html: string) -> string`**
  Returns JSON `{"records":[...],"diagnostics":{...}}`.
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

