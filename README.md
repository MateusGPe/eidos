<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/MateusGPe/eidos/main/docs/images/eidos-banner-dark.svg" />
    <source media="(prefers-color-scheme: light)" srcset="https://raw.githubusercontent.com/MateusGPe/eidos/main/docs/images/eidos-banner-light.svg" />
    <img alt="eidos — Deterministic HTML Template Induction & Structured Extraction Engine" src="https://raw.githubusercontent.com/MateusGPe/eidos/main/docs/images/eidos-banner-light.svg" width="100%" />
  </picture>
</p>

[![Deploy Docs & WASM Playground](https://github.com/MateusGPe/eidos/actions/workflows/deploy.yml/badge.svg)](https://github.com/MateusGPe/eidos/actions/workflows/deploy.yml)
[![Publish Python Package](https://github.com/MateusGPe/eidos/actions/workflows/release-python.yml/badge.svg)](https://github.com/MateusGPe/eidos/actions/workflows/release-python.yml)
[![PyPI](https://img.shields.io/pypi/v/eidos-html)](https://pypi.org/project/eidos-html/)
[![Python](https://img.shields.io/pypi/pyversions/eidos-html)](https://pypi.org/project/eidos-html/)
[![License: MIT](https://img.shields.io/github/license/MateusGPe/eidos)](https://github.com/MateusGPe/eidos/blob/main/LICENSE)

**Deterministic HTML Template Induction & Structured Extraction Engine — zero LLMs, zero brittle hand-written selectors.**

`eidos` is a C++20 library (with a C11 ABI, standalone CLI, Python bindings `eidos-html`, and WebAssembly bindings `eidos_wasm`) that automatically discovers repeating or page-level data structures from raw HTML examples using Merkle hashing, 64-bit SimHash clustering, Suffix Array + LCP (MDR) discovery, and Simple Tree Matching (STM) alignment, and compiles them into:

- **Fast native extraction** returning `{"records": [...]}` JSON (with optional typed value & URL normalization and **Exam Gates** drift diagnostics)
- **Reduced HTML templates** in **Jinja2** or **Mustache** syntax
- **Schema compilation** to **JSON Schema** (Draft 2020-12), **Pydantic v2**, or **TypeScript** interfaces
- **Runnable `xsel2` DSL pipelines**
- **Portable `rules.json` models** that can be saved and reloaded without re-fitting

[![Live WASM Playground](https://img.shields.io/badge/Try_It_Live-WASM_Playground-blue?style=for-the-badge)](https://mateusgpe.github.io/eidos/playground/)
[![Full Documentation](https://img.shields.io/badge/Read_the_Docs-eidos_Manual-green?style=for-the-badge)](https://mateusgpe.github.io/eidos/)

**[Try the Live WASM Playground](https://mateusgpe.github.io/eidos/playground/) · [Read the Full Documentation](https://mateusgpe.github.io/eidos/) · [Python Package Docs](docs/python.md) · [CLI Reference](docs/cli.md) · [Architecture](docs/architecture.md)**

---

## 10-Second Quick Start

### Python (`eidos-html`)

Requires **Python 3.10+**.

```bash
pip install eidos-html
# With optional MCP server support:
pip install "eidos-html[mcp]"
```

```python
import eidos

train_html = """
<section class="catalog">
  <article class="card"><h3>Keyboard Pro</h3><span>$149.99</span></article>
  <article class="card"><h3>USB-C Hub</h3><span>$49.00</span></article>
</section>
"""

model = eidos.fit_html([train_html])
model = model.bind_slots_dict({"rename": {"col_0": "title", "col_1": "price"}})

print(model.extract_html(train_html))
print(model.emit_template(eidos.TemplateDialect.JINJA2))
```

### CLI (`eidos`)

```bash
# Induce a deterministic schema from training HTML and extract records
eidos fit tests/fixtures/01_ecommerce_cards_train.html -o rules.json
eidos extract --model rules.json tests/fixtures/01_ecommerce_cards_test.html

# Emit a reduced Jinja2 template, export xsel2 DSL, or compile to Pydantic/JSON Schema/TypeScript
eidos template --model rules.json --dialect jinja2
eidos export-xsel2 --model rules.json
eidos export-schema --model rules.json --format pydantic
```

---

## Why `eidos`?

| Capability | `eidos` (`eidos-html`) | Adaptive Parsers (`Scrapling`) | Heuristic Learners (`AutoScraper`) | Manual Parsers (`Selectolax` / `BS4` / `Scrapy`) | LLM Crawlers (`Crawl4AI` / `ScrapeGraphAI`) |
| --- | --- | --- | --- | --- | --- |
| **Schema Discovery** | **Automatic & deterministic** (Merkle + SimHash + MDR + STM) | Manual initial CSS/XPath selectors | Learned from user-supplied sample values | Manual authoring & maintenance | Prompt / schema-driven via LLM |
| **Token & API Cost** | **Zero LLM calls on steady state** (C++20 / WASM); optional LLM only on drift | Zero | Zero | Zero | High per-page token cost & latency |
| **Noisy / Hashed CSS** | **Resilient** (auto-filters hashed classes + Lexbor CSS signatures) | Relocates via element similarity | Fragile on major DOM redesigns | Breaks when class hashes rotate | Tolerant, but slow |
| **Self-Healing & Drift** | **Exam Gates + Tiered Self-Healing** (deterministic re-fit → bounded LLM tool loop + rollback) | Element-fingerprint fallback on selector miss | Re-matches learned path heuristics | Silent empty fields | Native semantic tolerance (may hallucinate) |
| **Compiled Outputs** | **JSON, `rules.json`, Jinja2, Mustache, JSON Schema / Pydantic / TS, `xsel2` DSL** | Extracted nodes / text | Rule JSON | Code / raw DOM nodes | Markdown / LLM JSON |

> **Where `eidos` fits:** `eidos` is a **deterministic induction and structured extraction engine**, not an anti-bot HTTP fetcher or headless browser. Pair it with `Playwright` (`eidos.integrations.fit_playwright` / `extract_playwright`), `Scrapy`, `httpx`, or `curl_cffi` for fetching, and let `eidos` eliminate selector authoring and per-page LLM costs.

### Tiered Self-Healing with LLM (`eidos.self_healing`)

When a site redesigns and **Exam Gates** (`DiagConfig`) flag drift, `SelfHealingPipeline` repairs the model in three tiers—without dumping raw HTML into an LLM on every page:

1. **Tier 1 — Zero-LLM Fast Path:** Extracts deterministically in C++20 and validates `diagnostics.healthy` + `target_slots` coverage.
2. **Tier 2 — Deterministic Re-Induction:** Attempts local `fit_html` re-induction on raw and distilled HTML with case-insensitive slot alignment.
3. **Tier 3 — Bounded LLM Tool-Calling Loop:** Escalates to a provider-agnostic `LLMToolCaller` (`openai_tool_schemas` / `anthropic_tool_schemas`) operating on a compact `eidos_distill` digest via `EidosToolbox` (`eidos_distill`, `eidos_fit`, `eidos_bind_slots`, `eidos_extract`), verifying Exam Gates before promoting the new model (or rolling back on failure).

See [Python Package (`eidos-html`)](docs/python.md) and [`examples/self_healing_pipeline.py`](examples/self_healing_pipeline.py).

---

## 30-Second Before vs. After

Feed `eidos` raw HTML with noisy CSS-in-JS classes and let it induce a schema, extract typed records, and emit a clean Jinja2 template:

**Before (`catalog.html`)**

```html
<section class="catalog-grid">
  <article class="product-card _css_9a2f">
    <h3 class="title">Mechanical Keyboard Pro</h3>
    <span class="price">$149.99</span>
    <a class="link" href="/products/mk-pro">Details</a>
  </article>
  <article class="product-card _css_4b1c">
    <h3 class="title">USB-C Multiport Hub</h3>
    <span class="price">$49.00</span>
    <a class="link" href="/products/usbc-hub">Details</a>
  </article>
</section>
```

**Induce & Extract**

```bash
eidos fit catalog.html -o rules.json
eidos extract --model rules.json catalog.html
eidos template --model rules.json --dialect jinja2
```

**Output (`records` JSON + Jinja2 Template)**

```json
{
  "records": [
    { "col_0": "Mechanical Keyboard Pro", "col_1": "$149.99", "col_2": "/products/mk-pro", "col_3": "Details" },
    { "col_0": "USB-C Multiport Hub", "col_1": "$49.00", "col_2": "/products/usbc-hub", "col_3": "Details" }
  ]
}
```

```jinja
{% for row in records %}
<article class="product-card">
  <h3 class="title">{{ row.col_0 }}</h3>
  <span class="price">{{ row.col_1 }}</span>
  <a class="link" href="{{ row.col_2 }}">{{ row.col_3 }}</a>
</article>
{% endfor %}
```

---

## Features

- **Zero-LLM, deterministic schema induction** using structural Merkle hashing, 64-bit SimHash clustering, Suffix Array + LCP repeating-region discovery, and Simple Tree Matching (STM) alignment—plus opt-in **bounded AP-TED** (`--apted`), **FiVaTech disjunctive schemas** (`--disjunctive`), **Hungarian unordered sibling & bipartite slot matching** (`--unordered-siblings`, `--bipartite-slot-matching`), **Robula+ robust locators** (`--robust-locators`), **SA-IS / HDBSCAN / EXALG-Trinity** (`--sais`, `--hdbscan`, `--exalg-trinity`), and **CETD boilerplate removal** (`--cetd`).
- **Resilient to noisy CSS** with automatic filtering of CSS-in-JS / CSS Module / Tailwind arbitrary hashed classes (configurable via `--keep-hashed-classes` / `ignore_hashed_classes`), plus optional **CSS property signature canonicalization** (`eidos css`, `eidos_css.h`) when built with the Lexbor backend.
- **Entropy-based boilerplate pruning** (`min_slot_entropy`), semantic slot type inference across 15 `SlotType`s (`TEXT`, `NUMBER`, `CURRENCY`, `URL`, `ISO_DATE`, `CLASS_LIST`, `PHONE`, `EMAIL`, `QUANTITY`, `DURATION`, `BOOLEAN`, `PERCENTAGE`, `IP_ADDRESS`, `UUID`, `GEO_COORDS`), and locale-aware typed value & URL normalization (`--normalize`, `--base-url`).
- **Runtime-configurable heuristics & modular packs** via `eidos_context_t` (`--context <file>`, `Context` / `EidosContext`) for built-in CSS toolkit packs (`css_frameworks`, `css_in_js`, `core_web`), language/currency packs (`en`, `pt`, `currency_global`, plus opt-in `es`, `fr`, `de`, `ja`, `zh`, `ar`), locale/phone/separator presets, purchase cues, non-semantic/transient class filters, and custom `SlotType` regexes without recompiling.
- **Multi-region & page-mode induction** (`--mode auto|list|page|hybrid`, `--top-k`, `--all-regions`) supporting repeating lists, multi-page detail templates, and hybrid pages.
- **Iterative full-page template & metadata mode** (`--iterative-full-page`, `enable_iterative_full_page`) that iteratively discovers repeating regions, preserves `<head>` (`<title>`, `<meta>`) and page chrome, and emits composed full-page Jinja2/Mustache templates with spliced `regions.*` loops.
- **Optional seed guidance & slot binding** (`--seed` / `wanted_seeds`, `--labeled-seed` / `labeled_seeds`, and `eidos bind`) to steer container discovery and bind semantic slot names and `required` flags.
- **Deterministic drift diagnostics & Exam Gates** (`--diagnostics` / `--strict`, `eidos_extract_*_with_diag`) to detect missing containers, SimHash drift, and slot fill/type violations.
- **Token-minimized DOM distillation & visual inspection** (`eidos distill`, `eidos inspect`, `eidos_distill_*`, `eidos_inspect_*`) to collapse repeating structures into compact HTML/JSON digests or render debug overlays.
- **Multiple integration surfaces**: standalone `eidos` CLI, C11/C++20 static library (`eidos`), Python (`eidos-html` via `nanobind`, with self-healing pipeline and `eidos-mcp` server), and WebAssembly (`eidos_wasm` via Emscripten).

---

## Quick Start (Build & CLI)

Eidos requires **CMake >= 3.24**, a **C++20** compiler, and an out-of-source build directory. Dependencies (`lxml2-query`, `jsoncons`, and optionally `Catch2` / `nanobind`) are fetched automatically via CPM.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Induce a model and extract data

```bash
# 1. Induce a schema from one or more training HTML files
./build/bin/eidos fit tests/fixtures/01_ecommerce_cards_train.html -o rules.json

# 2. Extract structured JSON records from a new HTML page (use --diagnostics or --strict for Exam Gates)
./build/bin/eidos extract --model rules.json tests/fixtures/01_ecommerce_cards_test.html

# 3. Rename slots or mark required fields on an existing model
./build/bin/eidos bind --model rules.json --map '{"required":["col_0"]}' -o bound_rules.json

# 4. Distill a page into a compact structural HTML or JSON digest
./build/bin/eidos distill tests/fixtures/01_ecommerce_cards_train.html --format json

# 5. Emit a reduced Jinja2 or Mustache template
./build/bin/eidos template --model rules.json --dialect jinja2

# 6. Export a runnable xsel2 DSL pipeline
./build/bin/eidos export-xsel2 --model rules.json

# 7. Export a JSON Schema, Pydantic v2 model, or TypeScript interface
./build/bin/eidos export-schema --model rules.json --format pydantic

# 8. Render a visual HTML debug overlay for container/slot/outlier inspection
./build/bin/eidos inspect --model rules.json tests/fixtures/01_ecommerce_cards_test.html > overlay.html
```

Or install the Python package directly from PyPI:

```bash
pip install eidos-html
# With optional MCP server support:
pip install "eidos-html[mcp]"
```

Get built-in help anytime:

```bash
eidos --help
eidos help fit
eidos extract --help
```

---

## CMake Build Options

| Option | Default | Description |
| --- | --- | --- |
| `EIDOS_BUILD_CLI` | `ON` | Build the standalone `eidos` CLI executable |
| `EIDOS_BUILD_TESTS` | `ON` | Build Catch2 unit, corpus, C ABI, and CLI tests |
| `EIDOS_BUILD_BENCHMARKS` | `ON` | Build `eidos_bench` performance benchmarks |
| `EIDOS_BUILD_PYTHON` | `OFF` | Build Python `_eidos_py` module via `nanobind` |
| `EIDOS_BUILD_WASM` | `OFF` | Build WebAssembly module (auto-enabled under Emscripten) |
| `EIDOS_SANITIZER_MODE` | `off` | Sanitizer mode: `off`, `asan`, `ubsan`, `ubsan-strict`, `tsan`, `msan` |
| `EIDOS_SANITIZE` | `OFF` | Legacy alias for `EIDOS_SANITIZER_MODE=asan` |
| `EIDOS_MSAN_LIBCXX_PREFIX` | `""` | Optional MSan-instrumented `libc++` prefix (auto-detected at `.cache/libcxx-msan`) |
| `EIDOS_BUILD_FUZZERS` | `OFF` | Build fuzz targets (with standalone seed-corpus replay runner for CTest) |
| `EIDOS_FUZZ_WITH_LIBFUZZER` | `OFF` | Link fuzz targets against Clang `libFuzzer` instead of replay runner |
| `EIDOS_SUPPRESS_THIRD_PARTY_WARNINGS` | `ON` | Suppress compiler warnings in third-party dependencies |
| `EIDOS_ENABLE_RE2` | `ON` | Enable RE2 regex support in filters and pattern detectors |
| `EIDOS_ENABLE_UTF8PROC` | `ON` | Enable `utf8proc` UTF-8 normalization and case-folding |
| `EIDOS_ENABLE_VALUE_NORMALIZATION` | `ON` | Enable typed value normalization during extraction |
| `EIDOS_ENABLE_SCHEMA_EXPORT` | `ON` | Enable JSON Schema / Pydantic / TypeScript schema export |
| `EIDOS_ENABLE_INSPECT_OVERLAY` | `ON` | Enable visual HTML debug overlay for `inspect` and `distill` |
| `EIDOS_ENABLE_CSS_SIGNATURES` | `ON` (Lexbor) / `OFF` (libxml2) | Build Lexbor-gated CSS property signature & canonicalization submodule (`eidos_css`) |
| `LXML2_QUERY_BACKEND` | `LEXBOR` | DOM parser backend for `lxml2-query`: `LEXBOR` or `LIBXML2` |

> **Note:** `EIDOS_ENABLE_CSS_SIGNATURES` requires `LXML2_QUERY_BACKEND=LEXBOR` (configuring with `LIBXML2` and `EIDOS_ENABLE_CSS_SIGNATURES=ON` is a CMake error).

### Sanitizers, Fuzzing & Benchmarks

```bash
# Sanitizer build (ASan + UBSan)
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=RelWithDebInfo -DEIDOS_SANITIZER_MODE=asan -DEIDOS_BUILD_FUZZERS=ON
cmake --build build-asan --parallel
ctest --test-dir build-asan --output-on-failure

# Full sanitizer & libFuzzer suite (with Markdown report)
python3 scripts/run_sanitizers_and_fuzz.py --modes asan,ubsan-strict,tsan,msan,fuzz --fuzz-time 15

# Performance benchmarks
cmake --build build --target eidos_bench --parallel
./build/bin/eidos_bench
```

See [Testing, Sanitizers & Fuzzing](docs/testing-and-sanitizers.md) for MSan setup, all fuzz targets, CI jobs, and the latest verified baseline.

---

## Documentation

- **[Python Package (`eidos-html`)](docs/python.md)** — Full Python API (`FitConfig`, `DiagConfig`, `DistillConfig`, `CssConfig`), tiered LLM self-healing (`SelfHealingPipeline`), `EidosToolbox`, `eidos-mcp`, and competitive positioning.
- **[CLI Reference](docs/cli.md)** — Subcommands (`run`, `fit`, `extract`, `bind`, `distill`, `template`, `export-xsel2`, `export-schema`, `export-selectors`, `inspect`, `context`, `presets`, `css`, `completions`), flags, defaults, JSON payloads, and exit codes.
- **[C & C++ API Reference](docs/api.md)** — `eidos.h` C ABI, `RuntimeContext` (`eidos_context_t`), `eidos_lxq.hpp` zero-copy `Document` adapter, memory ownership, and extraction options.
- **[CSS Signatures & Canonicalization](docs/css.md)** — `eidos_css.h` / `eidos_css.hpp` API, `eidos css` CLI, property-signature grouping, and HTML class canonicalization.
- **[RuntimeContext & Heuristics](docs/context.md)** — `context.json` schema, locale/separator/phone presets, currency/purchase/transient-class configuration, custom `SlotType` regexes, and domain presets.
- **[Toolkit & Language Packs](docs/packs.md)** — Modular `ToolkitPack` and `LanguagePack` architecture, CMake compile toggles, and authoring manual.
- **[Python & WebAssembly Bindings](docs/bindings.md)** — `eidos-html` Python API, URL/Playwright integrations, tiered LLM self-healing pipeline, MCP server (`eidos-mcp`), and `eidos_wasm` Emscripten bindings.
- **[Testing, Sanitizers & Fuzzing](docs/testing-and-sanitizers.md)** — Sanitizer modes (`asan`, `ubsan-strict`, `tsan`, `msan`), libFuzzer targets, MSan setup, CI jobs, and verified baseline results.
- **[Architecture & Algorithms](docs/architecture.md)** — Modular `src/` layout, FlatDOM arena, Merkle/SimHash fingerprinting, MDR clustering, STM alignment, slot classification, and tuning guide.
