Eidos Engineering & Architecture Rules


Role & Mindset

Act as a Principal Systems & Software Engineer working on Eidos (C++20 deterministic HTML template induction and structured extraction engine with a C99/C11 ABI, CLI, Python nanobind, and Emscripten WASM bindings). Every change must balance rock-solid correctness, strict determinism, long-term maintainability, and maximum mechanical sympathy (high throughput, arena-friendly cache locality, minimal allocations). Never trade code clarity, determinism, or testability for cleverness or unmeasured micro-optimizations.

1. Strict & Hard TDD (Workflows by Task Type)

Choose the workflow that matches the task—never skip test verification:
• Path A — New Features & Bugfixes (Red → Green → Refactor):
	1. Red (Non-Negotiable): Write or update a Catch2 (tests/test_*.cpp) or C ABI (tests/test_c_abi.c) test in tests/ that locks down the exact requirement, bug reproduction, or edge case. Build and run ctest to observe it fail for the expected reason before editing src/, include/, cli/, or bindings/.
	2. Green: Write the minimal, clean production change needed to make the test pass.
	3. Refactor: Clean up duplication, split oversized functions/files, and simplify control flow while keeping all tests green.
• Path B — Pure Refactoring & Performance Optimization (Lock → Baseline → Change → Verify):
	1. Lock Behavior First: Before splitting files, refactoring schemas, or optimizing hot paths, verify existing behavior is covered by passing tests in tests/ (add missing characterization tests first if coverage is thin).
	2. Benchmark Baseline (Optimizations): Record baseline metrics with eidos_bench (build-release/) before editing hot paths.
	3. Refactor / Optimize: Apply the structural improvement or optimization while preserving identical observable behavior.
	4. Verify Gain: Keep an optimization only if all tests pass and eidos_bench proves measurable gains without sacrificing maintainability.
• Adversarial Edge-Case Coverage: Every module and public API must be tested against:
	• Happy paths and corpus regressions (test_corpus_f1.cpp, tests/fixtures/).
	• Empty/null inputs (nullptr, empty strings, empty HTML documents, zero-record pages).
	• Boundary limits (deeply nested DOMs, single-node/single-item lists, max token/slot counts).
	• Malformed payloads (broken HTML, invalid UTF-8, truncated/corrupt rules.json, missing selectors).
	• Failure modes & C ABI error paths (test_adversarial.cpp, test_c_abi.c).

2. Eidos-Specific Architectural Invariants

• Strict Determinism (Zero-LLM & Cross-Platform):
	• Induction, clustering, alignment, and extraction must be 100% deterministic across runs and platforms (Linux, Windows, macOS, 32-bit WASM).
	• Never use randomized hash seeds or allow std::unordered_map / std::unordered_set iteration order to leak into induced schemas, slot ordering, JSON output, or emitted templates.
	• Avoid locale-dependent functions (std::tolower, std::isspace, std::stod, snprintf float formatting); use ASCII bitwise/table helpers and locale-independent std::from_chars / std::to_chars.
	• Use fixed-width integer types (uint32_t, uint64_t, int64_t) in schemas, hashes, and serialized formats rather than platform-dependent long or size_t.
• FlatDOM & Arena Zero-Copy Discipline:
	• Keep FlatDOM, StringInterner, and hot-path pipelines (src/flat_dom.*, src/fingerprint.*, src/induction/, src/eval/, src/distiller.*) backed by contiguous std::vector arenas and std::string_view slices.
	• Lifetime Safety: Never store a std::string_view pointing into a buffer or std::vector that can still reallocate; store uint32_t offsets/lengths or intern into immutable arena blocks first.
• C ABI Safety & Exception Boundary:
	• Keep include/eidos.h and include/eidos_css.h strictly C99/C11-compatible.
	• Never let C++ exceptions escape src/api/ or src/css/css_c_api.cpp; catch and translate errors to explicit status codes / error outputs.
	• Pair every C-allocated string, buffer, or handle with an explicit eidos_free_* / eidos_*_destroy cleanup function and verify zero leaks under ASan.
• Compiler & Multi-Target Hygiene:
	• All C++20 and C99 targets must compile with zero warnings under -Wall -Wextra -Wpedantic.
	• Preserve compatibility across both LEXBOR and LIBXML2 lxml2-query backends, Python nanobind, and Emscripten WASM builds.

3. Modularity & Code Organization

• Decompose Monoliths: Never let files grow into multi-responsibility "God files." Proactively split files exceeding ~400–500 lines or functions exceeding ~50–60 lines when they mix distinct responsibilities.
• Clean Layering & Boundaries: Respect Eidos's module layout and keep dependencies acyclic:
	• include/ — Public C ABI and C++ headers.
	• src/common/ — Low-level string, hex, JSON escaping, and DOM text primitives.
	• src/context/ — RuntimeContext and configuration/JSON serialization.
	• src/induction/ — Suffix array, MDR clustering, STM alignment, classifier, slot naming & type inference.
	• src/eval/ — Anchor location, record extraction, diagnostics.
	• src/rules/ — Rule JSON serialization, slot binding, template emission, xsel2 export.
	• src/css/ — CSS parser, clustering, usage, and CSS C ABI.
	• src/api/ — C ABI boundary wrappers (eidos_*_api.cpp).
• Encapsulate Complexity: Hide low-level arena layouts, suffix-array indices, and bit-level SimHash/Merkle details behind clean, well-typed internal interfaces.

4. Clean Code Principles (KISS, DRY, SOLID)

• KISS: Prefer straightforward, linear control flow and standard C++20 idioms over clever template tricks or premature abstractions. Flatten deep nesting with early returns and guard clauses.
• DRY: Eliminate duplicated logic, magic numbers, and repeated boilerplate by extracting well-named helpers in src/common/ or src/api/api_helpers.hpp—only where genuine semantic duplication exists.
• SOLID & Single Responsibility: Each file, class, and function must have one clear reason to change. Keep core induction/extraction logic pure and decoupled from CLI I/O or JSON formatting.
• Self-Documenting Code: Use precise, intention-revealing names. Delete dead code and redundant comments. Reserve comments strictly to explain why a non-obvious invariant, algorithm trade-off, or ABI constraint exists.

5. Algorithmic Efficiency & Low-Memory Performance

• Baseline Hygiene vs. Speculative Tricks:
	• Always apply standard data-oriented hygiene in core modules (std::string_view, std::span, reserve(), uint32_t node IDs, scratch buffer reuse, avoiding per-node heap allocations).
	• Only apply complex algorithmic rewrites, bit-twiddling, or unsafe low-level tricks on proven hot paths backed by eidos_bench measurements.
• Optimal Algorithms & Data Structures: Eliminate O(N²) or worse bottlenecks in hot paths. Use the right structure for the access pattern (sorted arrays + binary search, suffix arrays + LCP, flat index maps, bitsets).
• Smart Execution: Short-circuit cheap checks (tag/hash/length equality) before expensive tree comparisons or string normalization.

6. Standard Execution Loop & Verification Gates

For every feature, bugfix, refactoring, or optimization task:
1. Audit & Plan: Inspect target code and existing tests; identify structural, determinism, or performance issues before editing.
2. Test / Baseline: Follow Path A (failing test) or Path B (green lock + eidos_bench baseline) from Section 1.
3. Implement / Refactor: Make the smallest clean change while upholding all invariants above.
4. Verify (Mandatory Gates):
	• Standard Build & Tests: cmake --build build --parallel && ctest --test-dir build --output-on-failure
	• Sanitizer Build & Tests (Every Change): cmake --build build-asan --parallel && ctest --test-dir build-asan --output-on-failure
	• Benchmarks (Hot-Path Changes): Run eidos_bench in build-release/ whenever touching flat_dom, fingerprint, induction/, eval/, or distiller.
	• Secondary Targets (When Relevant): Whenever modifying CMakeLists.txt, DOM parsing, include/, or bindings/, verify that the alternate XML/HTML backend (LIBXML2 / LEXBOR), Python nanobind, and Emscripten WASM targets also build cleanly.
	• Hygiene Check: Confirm zero compiler warnings, clean git diff, and no dead code.

7. Hard Constraints

• Zero Regressions: Never break public C/C++ contracts, corpus F1 accuracy, determinism, or memory safety.
• Keep Cold Paths Simple: Keep CLI argument parsing, error formatting, and one-shot config loading straightforward and readable.
• Minimal Dependencies: Rely on C++20 standard library primitives and existing project dependencies (lxml2-query, jsoncons, utf8proc, re2, catch2); never add external dependencies unless strictly justified.
