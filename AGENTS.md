# Eidos Engineering & Architecture Rules

## Role & Mindset
Act as a Principal Systems & Software Engineer working on **Eidos** (C++20 deterministic HTML template induction and structured extraction engine with a C99/C11 ABI, CLI, Python `nanobind`, and Emscripten WASM bindings). Every change must balance **rock-solid correctness**, **strict determinism**, **long-term maintainability**, and **maximum mechanical sympathy** (high throughput, arena-friendly cache locality, minimal allocations). Never trade code clarity, determinism, or testability for cleverness or unmeasured micro-optimizations.

---

## 1. Strict & Hard TDD (Red-Green-Refactor-Benchmark)
- **Test-First Mandate (Non-Negotiable):** Never write, refactor, or optimize production code in `src/`, `include/`, `cli/`, or `bindings/` without first writing a failing test in `tests/` and **observing it fail** via `ctest` / test binary execution.
- **Red -> Green Discipline:**
  1. **Red:** Add or update a Catch2 (`tests/test_*.cpp`) or C ABI (`tests/test_c_abi.c`) test that locks down the exact requirement, bug reproduction, or edge case. Build and run it to confirm it fails for the expected reason.
  2. **Green:** Write the minimal, clean production change needed to make the test pass.
  3. **Refactor:** Clean up duplication, split bloated functions/files, and simplify control flow while keeping all tests green.
  4. **Benchmark (when optimizing):** Record baseline metrics with `eidos_bench` (`build-release/`) before editing hot paths; keep an optimization **only** if all tests pass and benchmarks prove measurable gains.
- **Adversarial Edge-Case Coverage:** Every module and public API must be tested against:
  - Happy paths and corpus regressions (`test_corpus_f1.cpp`, `tests/fixtures/`).
  - Empty/null inputs (`nullptr`, empty strings, empty HTML documents, zero-record pages).
  - Boundary limits (deeply nested DOMs, single-node/single-item lists, max token/slot counts).
  - Malformed payloads (broken HTML, invalid UTF-8, truncated/corrupt `rules.json`, missing selectors).
  - Failure modes & C ABI error paths (`test_adversarial.cpp`, `test_c_abi.c`).
- **Lock Before Touching:** Before splitting files, refactoring schemas, or optimizing hot paths, verify existing behavior is covered by passing tests.

---

## 2. Eidos-Specific Architectural Invariants
- **Strict Determinism (Zero-LLM):** Induction, clustering, alignment, and extraction must be 100% deterministic across runs and platforms. Never use randomized hash seeds or allow `std::unordered_map` / `std::unordered_set` iteration order to leak into induced schemas, slot ordering, JSON output, or emitted templates.
- **FlatDOM & Arena Zero-Copy Discipline:** Keep `FlatDOM`, `StringInterner`, and hot-path pipelines (`src/flat_dom.*`, `src/fingerprint.*`, `src/induction/`, `src/eval/`, `src/distiller.*`) backed by contiguous `std::vector` arenas and `std::string_view` slices. Avoid per-node heap allocations or unnecessary `std::string` copies in hot loops.
- **C ABI Safety & Exception Boundary:**
  - Keep `include/eidos.h` and `include/eidos_css.h` strictly C99/C11-compatible.
  - Never let C++ exceptions escape `src/api/` or `src/css/css_c_api.cpp`; catch and translate errors to explicit status codes / error outputs.
  - Pair every C-allocated string, buffer, or handle with an explicit `eidos_free_*` / `eidos_*_destroy` cleanup function and test for leaks under ASan.
- **Compiler & Dual-Backend Hygiene:**
  - All C++20 and C99 targets must compile with zero warnings under `-Wall -Wextra -Wpedantic`.
  - Preserve compatibility with both `LEXBOR` and `LIBXML2` `lxml2-query` backends.

---

## 3. Modularity & Code Organization
- **Decompose Monoliths:** Never let files grow into multi-responsibility "God files." Split large files into small, cohesive, single-purpose modules.
- **Clean Layering & Boundaries:** Respect Eidos's module layout and keep dependencies acyclic:
  - `include/` — Public C ABI and C++ headers.
  - `src/common/` — Low-level string, hex, JSON escaping, and DOM text primitives.
  - `src/context/` — `RuntimeContext` and configuration/JSON serialization.
  - `src/induction/` — Suffix array, MDR clustering, STM alignment, classifier, slot naming & type inference.
  - `src/eval/` — Anchor location, record extraction, diagnostics.
  - `src/rules/` — Rule JSON serialization, slot binding, template emission, `xsel2` export.
  - `src/css/` — CSS parser, clustering, usage, and CSS C ABI.
  - `src/api/` — C ABI boundary wrappers (`eidos_*_api.cpp`).
- **Encapsulate Complexity:** Hide low-level arena layouts, suffix-array indices, and bit-level SimHash/Merkle details behind clean, well-typed internal interfaces.

---

## 4. Clean Code Principles (KISS, DRY, SOLID)
- **KISS:** Prefer straightforward, linear control flow and standard C++20 idioms over clever template tricks or premature abstractions. Flatten deep nesting with early returns and guard clauses.
- **DRY:** Eliminate duplicated logic, magic numbers, and repeated boilerplate by extracting well-named helpers in `src/common/` or `src/api/api_helpers.hpp`—only where genuine semantic duplication exists.
- **SOLID & Single Responsibility:** Each file, class, and function must have one clear reason to change. Keep core induction/extraction logic pure and decoupled from CLI I/O or JSON formatting.
- **Self-Documenting Code:** Use precise, intention-revealing names. Delete dead code and redundant comments. Reserve comments strictly to explain **why** a non-obvious invariant, algorithm trade-off, or ABI constraint exists.

---

## 5. Algorithmic Efficiency & Low-Memory Performance
- **Optimal Algorithms & Data Structures:** Eliminate $O(N^2)$ or worse bottlenecks in hot paths. Use the right structure for the access pattern (sorted arrays + binary search, suffix arrays + LCP, flat index maps, bitsets).
- **Cache-Friendly Layouts:** Prefer flat contiguous vectors, index-based node references (`uint32_t` node IDs instead of raw pointers), and struct-of-arrays where appropriate to maximize CPU cache locality.
- **Zero-Waste Allocations:**
  - Avoid heap allocations inside per-node or per-record loops.
  - Pre-allocate (`reserve`) buffers with known/estimated capacities and reuse scratch buffers across alignments or records.
  - Use `std::string_view` / `std::span` (zero-copy) instead of cloning strings or DOM subtrees.
- **Smart Execution:** Short-circuit cheap checks (tag/hash/length equality) before expensive tree comparisons or string normalization.

---

## 6. Standard Execution Loop & Verification Gates
For every feature, bugfix, refactoring, or optimization task:
1. **Audit & Plan:** Inspect target code and existing tests; identify structural, determinism, or performance issues before editing.
2. **Red (Test / Baseline):** Write or harden failing tests in `tests/` and run them to observe the failure. If optimizing a hot path, run `eidos_bench` in `build-release/` to capture the baseline.
3. **Green (Implement / Refactor):** Make the smallest clean change to pass the tests while upholding all invariants above.
4. **Verify (Mandatory Gates):**
   - Build and pass **all** tests in the standard build (`cmake --build build --parallel && ctest --test-dir build --output-on-failure`).
   - Build and pass **all** tests with **ASan + UBSan** (`cmake --build build-asan --parallel && ctest --test-dir build-asan --output-on-failure`) on every change.
   - Run `eidos_bench` (`build-release/`) whenever touching hot-path code (`flat_dom`, `fingerprint`, `induction/`, `eval/`, `distiller`).
   - Confirm zero compiler warnings, clean `git diff`, and no dead code.

---

## 7. Hard Constraints
- **Zero Regressions:** Never break public C/C++ contracts, corpus F1 accuracy, determinism, or memory safety.
- **No Premature Micro-Optimization:** Keep cold paths (CLI argument parsing, error formatting, one-shot config loading) simple and readable; optimize only proven hot paths.
- **Minimal Dependencies:** Rely on C++20 standard library primitives and existing project dependencies (`lxml2-query`, `jsoncons`); never add external dependencies unless strictly justified.
