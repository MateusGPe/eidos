# Python & WebAssembly Bindings

Eidos provides optional language bindings in [`bindings/python/eidos_py.cpp`](../bindings/python/eidos_py.cpp) and [`bindings/wasm/eidos_wasm.cpp`](../bindings/wasm/eidos_wasm.cpp).

---

## Python (`eidos_py` via `nanobind`)

### Building

Enable `EIDOS_BUILD_PYTHON=ON` when configuring CMake. CMake requires Python `Interpreter` and `Development.Module` components and fetches `nanobind` (`v2.5.0`) via CPM:

```bash
cmake -S . -B build-py -DCMAKE_BUILD_TYPE=Release -DEIDOS_BUILD_PYTHON=ON
cmake --build build-py --target eidos_py --parallel
```

### API Reference

Module `eidos_py` exposes:

- **`fit_html(html_docs, similarity_threshold=0.65, simhash_max_hamming=12, ignore_hashed_classes=True, min_slot_entropy=0.05, wanted_seeds=[], labeled_seeds={}) -> Model`**
  Induces a `Model` from a list of HTML strings. Raises `RuntimeError` if induction fails.
- **`distill_html(html, top_k_containers=3, max_instances_per_container=2, max_text_chars=120, max_output_bytes=16384, ignore_hashed_classes=True, format="html") -> str`**
  Distills `html` into a compact structural HTML or JSON digest.
- **`load_rules_json(rules_json: str) -> Model`**
  Loads a serialized `rules.json` string into a `Model`. Raises `RuntimeError` if invalid.
- **`Model.extract_html_json(html: str) -> str`**
  Extracts records from `html` and returns a JSON string `{"records": [...]}`.
- **`Model.extract_html_with_diagnostics(html: str, min_required_fill_rate=0.90, min_type_conformance=0.80, max_simhash_hamming=0, min_record_count=1, max_cardinality_drop_ratio=0.0) -> str`**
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
import eidos_py

train_html = Path("train.html").read_text(encoding="utf-8")
model = eidos_py.fit_html([train_html], similarity_threshold=0.65)

result = json.loads(model.extract_html_json(Path("test.html").read_text(encoding="utf-8")))
print(result["records"])

rules = model.save_rules_json()
reloaded = eidos_py.load_rules_json(rules)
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
- **`fitHtmlBatch(html_docs: StringList) -> EidosModel`**
  Fits a model using `eidos_default_config()`.
- **`distillHtml(html: string, format: string) -> string`**
  Distills `html` (`"html"` or `"json"`).
- **`EidosModel.extractHtmlJson(html: string) -> string`**
  Returns JSON `{"records": [...]}` (falls back to `'{"records":[]}'` on failure).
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
const docs = new Module.StringList();
docs.push_back(trainHtml);

const model = Module.fitHtmlBatch(docs);
const json = JSON.parse(model.extractHtmlJson(testHtml));
console.log(json.records);

model.delete();
docs.delete();
```
