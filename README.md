# Eidos

**Deterministic HTML Template Induction & Structured Extraction Engine**

Eidos is a C++20 library (with a C ABI, standalone CLI, Python bindings, and WebAssembly bindings) that automatically discovers repeating or page-level data structures from raw HTML examples, induces a deterministic extraction schema, and compiles it into:

- **Fast native extraction** returning `{"records": [...]}` JSON
- **Reduced HTML templates** in **Jinja2** or **Mustache** syntax
- **Runnable `xsel2` DSL pipelines**
- **Portable `rules.json` models** that can be saved and reloaded without re-fitting

---

## Features

- **Zero-LLM, deterministic schema induction** using structural Merkle hashing, 64-bit SimHash clustering, Suffix Array + LCP repeating-region discovery, and Simple Tree Matching (STM) alignment.
- **Resilient to noisy CSS** with automatic filtering of CSS-in-JS / CSS Module / Tailwind arbitrary hashed classes (configurable via `--keep-hashed-classes` / `ignore_hashed_classes`).
- **Entropy-based boilerplate pruning** (`min_slot_entropy`) and semantic slot type inference (`TEXT`, `NUMBER`, `CURRENCY`, `URL`, `ISO_DATE`, `CLASS_LIST`).
- **Optional seed guidance & slot binding** (`--seed` / `wanted_seeds`, `--labeled-seed` / `labeled_seeds`, and `eidos bind`) to steer container discovery and bind semantic slot names and `required` flags.
- **Deterministic drift diagnostics & Exam Gates** (`--diagnostics` / `--strict`, `eidos_extract_*_with_diag`) to detect missing containers, SimHash drift, and slot fill/type violations.
- **Token-minimized DOM distillation** (`eidos distill`, `eidos_distill_*`) to collapse repeating structures into compact HTML or JSON digests.
- **Multiple integration surfaces**: standalone `eidos` CLI, C11/C++20 static library (`eidos`), Python (`eidos_py` via `nanobind`), and WebAssembly (`eidos_wasm` via Emscripten).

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
| `EIDOS_BUILD_PYTHON` | `OFF` | Build Python `eidos_py` module via `nanobind` |
| `EIDOS_BUILD_WASM` | `OFF` | Build WebAssembly module (auto-enabled under Emscripten) |
| `EIDOS_SANITIZE` | `OFF` | Enable AddressSanitizer and UndefinedBehaviorSanitizer |
| `EIDOS_SUPPRESS_THIRD_PARTY_WARNINGS` | `ON` | Suppress compiler warnings in third-party dependencies |
| `LXML2_QUERY_BACKEND` | `LEXBOR` | DOM parser backend for `lxml2-query`: `LEXBOR` or `LIBXML2` |

---

## Documentation

- **[CLI Reference](docs/cli.md)** — Subcommands, flags, defaults, stdin/stdout piping, and exit codes.
- **[C & C++ API Reference](docs/api.md)** — `eidos.h` C ABI, `eidos_lxq.hpp` zero-copy `Document` adapter, memory ownership, and configuration tuning.
- **[Python & WebAssembly Bindings](docs/bindings.md)** — Building and using `eidos_py` and `eidos_wasm`.
- **[Architecture & Algorithms](docs/architecture.md)** — FlatDOM arena, Merkle/SimHash fingerprinting, MDR clustering, STM alignment, slot classification, and tuning guide.
