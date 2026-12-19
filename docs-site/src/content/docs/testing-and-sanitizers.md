---
title: Testing, Sanitizers & Fuzzing
description: CMake sanitizer modes, standalone replay & Clang libFuzzer targets, MSan libc++ setup, CI jobs, and verified baseline results.
---

Eidos supports multiple sanitizer modes, standalone seed-corpus replay fuzz targets for CTest, Clang libFuzzer targets, and an automated runner with Markdown/JSON reporting.

## CMake Options

| Option | Default | Description |
| --- | --- | --- |
| `EIDOS_SANITIZER_MODE` | `off` | Sanitizer mode: `off`, `asan`, `ubsan`, `ubsan-strict`, `tsan`, `msan` |
| `EIDOS_SANITIZE` | `OFF` | Legacy alias for `EIDOS_SANITIZER_MODE=asan` |
| `EIDOS_MSAN_LIBCXX_PREFIX` | `""` | Optional prefix of an MSan-instrumented `libc++`/`libc++abi` install (auto-detected at `.cache/libcxx-msan`) |
| `EIDOS_BUILD_FUZZERS` | `OFF` | Build fuzz targets (standalone seed-corpus replay runner for CTest by default) |
| `EIDOS_FUZZ_WITH_LIBFUZZER` | `OFF` | Link fuzz targets against Clang `libFuzzer` instead of the replay runner (requires Clang) |

Notes:
- `EIDOS_SANITIZER_MODE=msan` requires Clang and an MSan-instrumented `libc++`/`libc++abi`.
- `EIDOS_SANITIZER_MODE=tsan` is not supported with MSVC.
- `EIDOS_FUZZ_WITH_LIBFUZZER=ON` requires Clang.

## Automated Runner

Run sanitizers and libFuzzer smoke tests with `scripts/run_sanitizers_and_fuzz.py` (or the shell wrapper `scripts/run_sanitizers_and_fuzz.sh`):

```bash
# Default modes: asan, ubsan-strict, tsan, fuzz (15s per target)
python3 scripts/run_sanitizers_and_fuzz.py

# Run all modes including MSan
python3 scripts/run_sanitizers_and_fuzz.py \
  --modes asan,ubsan-strict,tsan,msan,fuzz \
  --fuzz-time 15 \
  --report-dir build-sanitizer-reports
```

Key flags:
- `--modes` — Comma-separated list: `asan`, `ubsan`, `ubsan-strict`, `tsan`, `msan`, `fuzz` (default: `asan,ubsan-strict,tsan,fuzz`).
- `--fuzz-time` — Seconds per libFuzzer target (default: `15`).
- `--jobs` — Parallel build/CTest jobs (default: detected CPU count).
- `--strict-runtime` — Enables stricter ASan runtime checks (`init-order`, strict string checks; omits `detect_invalid_pointer_pairs=2`).
- `--ignore-third-party` — Suppress/filter findings from third-party dependencies (`_deps/`) and C/C++ stdlib (`libc++`/`libstdc++`).
- `--report-dir` — Output directory for `sanitizer_report.md` and per-mode logs (default: `build-sanitizer-reports`).
- `--json` — Optional path to write a machine-readable JSON report.
- `--no-report-file` — Print only the terminal summary.
- `--quiet` — Suppress live build/test stdout (captured in report logs).

To test the Python reporter itself:

```bash
python3 -m unittest tests/test_sanitizer_report.py
```

## MSan Setup (`libc++`)

Before running `EIDOS_SANITIZER_MODE=msan`, build an MSan-instrumented `libc++` and `libc++abi` under `.cache/libcxx-msan`:

```bash
./scripts/setup_msan_libcxx.sh
```

CMake automatically detects `.cache/libcxx-msan/lib/libc++.a` when `EIDOS_SANITIZER_MODE=msan`.

## Fuzz Targets

When `EIDOS_BUILD_FUZZERS=ON`, five targets are built from `tests/fuzz/` with seed corpora under `tests/fuzz/corpus/<name>/`:

| Target | CTest Replay Name | Corpus |
| --- | --- | --- |
| `eidos_fuzz_html_pipeline` | `fuzz_replay_html_pipeline` | `tests/fuzz/corpus/html_pipeline/` |
| `eidos_fuzz_rules_json` | `fuzz_replay_rules_json` | `tests/fuzz/corpus/rules_json/` |
| `eidos_fuzz_c_abi` | `fuzz_replay_c_abi` | `tests/fuzz/corpus/c_abi/` |
| `eidos_fuzz_text_parsers` | `fuzz_replay_text_parsers` | `tests/fuzz/corpus/text_parsers/` |
| `eidos_fuzz_css_signatures` | `fuzz_replay_css_signatures` | `tests/fuzz/corpus/css_signatures/` |

With `EIDOS_FUZZ_WITH_LIBFUZZER=OFF` (default), each target links `fuzz_replay_main.cpp` and runs deterministically inside CTest. With Clang and `EIDOS_FUZZ_WITH_LIBFUZZER=ON`, each target builds as a libFuzzer binary.

## CI Workflow Jobs

`.github/workflows/ci.yml` defines four jobs:

- `build-and-test` — Ubuntu (`RelWithDebInfo`) and Windows (`Release`) matrix with `-DEIDOS_BUILD_FUZZERS=ON`.
- `sanitizers` — Ubuntu matrix running `asan-ubsan` (`mode: asan`, `fuzzers: ON`) and `tsan` (`mode: tsan`, `fuzzers: OFF`).
- `libfuzzer-smoke` — Manual `workflow_dispatch` job using Clang to run 15s smoke fuzzing per target.
- `build-cli-release` — Manual `workflow_dispatch` matrix building, smoke-testing, and packaging full Release `eidos` CLI archives for Linux (`x86_64`/`arm64`), macOS (`arm64`/`x86_64`), and Windows (`amd64`).

## Latest Verified Baseline

Recorded on `2026-12-19` at commit `1369102` (Linux `x86_64`, `g++ 15.2.0`, `clang 21.1.8`, `llvm-symbolizer` available):

| Suite / Mode | Status | Build Dir | Duration | Details | Findings |
| --- | :---: | --- | ---: | --- | ---: |
| Standard `build` + `ctest` | PASS | `build` | 3.6s | 324/324 tests passed | 0 |
| `tests/test_sanitizer_report.py` | PASS | — | <0.1s | 11/11 tests passed | 0 |
| `asan` (ASan + UBSan + LSan) | PASS | `build-asan` | 90.4s | 324/324 tests passed | 0 |
| `ubsan-strict` (Clang) | PASS | `build-ubsan-strict` | 55.1s | 324/324 tests passed | 0 |
| `tsan` (GCC) | PASS | `build-tsan` | 44.2s | 324/324 tests passed | 0 |
| `msan` (Clang + instrumented `libc++`) | PASS | `build-msan` | 53.2s | 324/324 tests passed | 0 |
| `fuzz` (Clang libFuzzer) | PASS | `build-fuzz` | 117.8s | 15s/target (5 targets) | 0 |

### libFuzzer Target Results (15s/target)

| Target | Status | Time | Execs | Exec/s | Cov | Features | Corpus | New Units | Peak RSS |
| --- | :---: | ---: | ---: | ---: | ---: | ---: | :--- | ---: | ---: |
| `eidos_fuzz_html_pipeline` | PASS | 16.1s | 3,336 | 208 | 13,409 | 41,841 | `1265/166Kb` | 37 | 184 MB |
| `eidos_fuzz_rules_json` | PASS | 16.1s | 219,315 | 13,707 | 1,986 | 5,669 | `1223/282Kb` | 183 | 204 MB |
| `eidos_fuzz_c_abi` | PASS | 16.1s | 2,454 | 153 | 11,950 | 33,836 | `775/74Kb` | 69 | 307 MB |
| `eidos_fuzz_text_parsers` | PASS | 16.4s | 4,148 | 259 | 4,907 | 7,262 | `460/14664b` | 89 | 387 MB |
| `eidos_fuzz_css_signatures` | PASS | 16.7s | 21,844 | 1,365 | 8,771 | 23,914 | `1177/90Kb` | 347 | 189 MB |
