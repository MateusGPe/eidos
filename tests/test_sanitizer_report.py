#!/usr/bin/env python3
"""Unit tests for scripts/run_sanitizers_and_fuzz.py log parsing and reporting."""

from __future__ import annotations

import importlib.util
import json
import sys
import unittest
from pathlib import Path

SCRIPT_PATH = Path(__file__).resolve().parent.parent / "scripts" / "run_sanitizers_and_fuzz.py"


def load_module():
    spec = importlib.util.spec_from_file_location("run_sanitizers_and_fuzz", SCRIPT_PATH)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"Unable to load {SCRIPT_PATH}")
    mod = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = mod
    spec.loader.exec_module(mod)
    return mod


class SanitizerReportTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.mod = load_module()

    def test_build_sanitizer_env_defaults(self) -> None:
        env = self.mod.build_sanitizer_env("asan", strict_runtime=False, base_env={})
        self.assertIn("detect_leaks=1", env["ASAN_OPTIONS"])
        self.assertIn("detect_stack_use_after_return=1", env["ASAN_OPTIONS"])
        self.assertIn("halt_on_error=1", env["ASAN_OPTIONS"])
        self.assertNotIn("detect_invalid_pointer_pairs", env["ASAN_OPTIONS"])
        self.assertIn("halt_on_error=0", env["UBSAN_OPTIONS"])
        self.assertIn("print_stacktrace=1", env["UBSAN_OPTIONS"])

    def test_build_sanitizer_env_strict_runtime(self) -> None:
        env = self.mod.build_sanitizer_env("asan", strict_runtime=True, base_env={})
        self.assertNotIn("detect_invalid_pointer_pairs", env["ASAN_OPTIONS"])
        self.assertIn("check_initialization_order=1", env["ASAN_OPTIONS"])
        self.assertIn("strict_init_order=1", env["ASAN_OPTIONS"])
        self.assertIn("strict_string_checks=1", env["ASAN_OPTIONS"])

    def test_build_sanitizer_env_tsan_and_msan(self) -> None:
        tsan_env = self.mod.build_sanitizer_env("tsan", strict_runtime=False, base_env={})
        self.assertIn("halt_on_error=1", tsan_env["TSAN_OPTIONS"])
        self.assertIn("second_deadlock_stack=1", tsan_env["TSAN_OPTIONS"])

        msan_env = self.mod.build_sanitizer_env(
            "msan",
            strict_runtime=False,
            base_env={},
            symbolizer_path="/usr/bin/llvm-symbolizer-21",
        )
        self.assertIn("halt_on_error=1", msan_env["MSAN_OPTIONS"])
        self.assertEqual(msan_env["MSAN_SYMBOLIZER_PATH"], "/usr/bin/llvm-symbolizer-21")
        self.assertEqual(msan_env["ASAN_SYMBOLIZER_PATH"], "/usr/bin/llvm-symbolizer-21")

        # Existing user override is preserved.
        override_env = self.mod.build_sanitizer_env(
            "asan",
            strict_runtime=False,
            base_env={"ASAN_SYMBOLIZER_PATH": "/custom/sym"},
            symbolizer_path="/usr/bin/llvm-symbolizer-21",
        )
        self.assertEqual(override_env["ASAN_SYMBOLIZER_PATH"], "/custom/sym")

    def test_parse_ctest_output(self) -> None:
        sample = """\
Test project /repo/build-asan
    Start 1: test_flat_dom
    Start 2: test_adversarial
1/2 Test #1: test_flat_dom ....................   Passed    0.42 sec
2/2 Test #2: test_adversarial .................***Failed    1.25 sec

50% tests passed, 1 tests failed out of 2

Total Test time (real) =   1.67 sec

The following tests FAILED:
\t  2 - test_adversarial (Failed)
"""
        summary = self.mod.parse_ctest_output(sample)
        self.assertEqual(summary.passed, 1)
        self.assertEqual(summary.failed, 1)
        self.assertEqual(summary.total, 2)
        self.assertAlmostEqual(summary.total_time_s, 1.67)
        self.assertEqual(summary.failed_tests, ["test_adversarial"])
        self.assertEqual(summary.slowest_tests[0]["name"], "test_adversarial")
        self.assertAlmostEqual(summary.slowest_tests[0]["seconds"], 1.25)

    def test_parse_sanitizer_findings_asan_and_lsan(self) -> None:
        log = """\
=================================================================
==12345==ERROR: AddressSanitizer: heap-buffer-overflow on address 0x502000000014
READ of size 4 at 0x502000000014 thread T0
    #0 0x555555 in parse_node src/flat_dom.cpp:123
SUMMARY: AddressSanitizer: heap-buffer-overflow src/flat_dom.cpp:123 in parse_node
==12345==ABORTING

=================================================================
==12346==ERROR: LeakSanitizer: detected memory leaks

Direct leak of 64 byte(s) in 1 object(s) allocated from:
    #0 0x7ffff7 in malloc
    #1 0x555555 in eidos_doc_create src/api/eidos_doc_api.cpp:42
SUMMARY: AddressSanitizer: 64 byte(s) leaked in 1 allocation(s).
"""
        findings = self.mod.parse_sanitizer_findings(log)
        self.assertEqual(len(findings), 2)
        self.assertEqual(findings[0].tool, "ASan")
        self.assertIn("heap-buffer-overflow", findings[0].kind)
        self.assertEqual(findings[0].location, "src/flat_dom.cpp:123")
        self.assertEqual(findings[1].tool, "LSan")
        self.assertIn("detected memory leaks", findings[1].kind)

    def test_parse_sanitizer_findings_ubsan_tsan_msan(self) -> None:
        log = """\
src/induction/sais.cpp:88:17: runtime error: signed integer overflow: 2147483647 + 1 cannot be represented in type 'int'
    #0 0x555555 in build_sa src/induction/sais.cpp:88
src/induction/sais.cpp:88:17: runtime error: signed integer overflow: 2147483647 + 1 cannot be represented in type 'int'
WARNING: ThreadSanitizer: data race (pid=999)
  Write of size 8 at 0x7b0400000000 by thread T2:
    #0 worker src/context/runtime_context.cpp:50
==777==WARNING: MemorySanitizer: use-of-uninitialized-value
    #0 0x555555 in check_flag src/eval/inspector.cpp:19
"""
        findings = self.mod.parse_sanitizer_findings(log)
        tools = [f.tool for f in findings]
        self.assertEqual(tools, ["UBSan", "TSan", "MSan"])
        self.assertEqual(findings[0].location, "src/induction/sais.cpp:88:17")
        self.assertEqual(findings[0].count, 2)
        self.assertIn("data race", findings[1].kind)
        self.assertIn("use-of-uninitialized-value", findings[2].kind)

    def test_parse_libfuzzer_stats(self) -> None:
        log = """\
INFO: Running with entropic power schedule (OFF).
stat::number_of_executed_units: 123456
stat::average_exec_per_sec:     8230
stat::new_units_added:          42
stat::peak_rss_mb:              185
#123456\tDONE   cov: 912 ft: 2401 corp: 73/14Kb lim: 65536 exec/s: 8230 rss: 185Mb
"""
        stats = self.mod.parse_libfuzzer_stats(log)
        self.assertEqual(stats.execs, 123456)
        self.assertEqual(stats.exec_per_sec, 8230)
        self.assertEqual(stats.coverage, 912)
        self.assertEqual(stats.features, 2401)
        self.assertEqual(stats.corpus, "73/14Kb")
        self.assertEqual(stats.peak_rss_mb, 185)
        self.assertEqual(stats.new_units_added, 42)

    def test_parse_sanitizer_findings_strips_colon_and_skips_system_frames(self) -> None:
        log = """\
==999==ERROR: AddressSanitizer: invalid-pointer-pair: 0x100 0x101
    #0 0x1 in func_a /usr/include/c++/15/bits/stl_algo.h:1974
    #1 0x2 in Catch::RunContext::runTest src/catch2/internal/catch_run_context.cpp:420
    #2 0x3 in find_country /home/user/repo/src/common/phone_metadata.hpp:528
"""
        findings = self.mod.parse_sanitizer_findings(log)
        self.assertEqual(len(findings), 1)
        self.assertEqual(findings[0].kind, "invalid-pointer-pair")
        self.assertEqual(findings[0].location, "/home/user/repo/src/common/phone_metadata.hpp:528")

    def test_filter_third_party_and_stdlib_findings(self) -> None:
        eidos_finding = self.mod.SanitizerFinding(
            "ASan", "heap-buffer-overflow", "src/flat_dom.cpp:42", "READ of size 4"
        )
        jsoncons_finding = self.mod.SanitizerFinding(
            "ASan",
            "invalid-pointer-pair",
            "/repo/build-asan/_deps/jsoncons-src/include/jsoncons/detail/write_number.hpp:72",
            "ERROR: AddressSanitizer: invalid-pointer-pair",
        )
        libcxx_finding = self.mod.SanitizerFinding(
            "MSan",
            "use-of-uninitialized-value",
            "/usr/include/c++/15/bits/basic_string.h:123",
            "WARNING: MemorySanitizer: use-of-uninitialized-value",
        )
        kept, ignored = self.mod.filter_findings(
            [eidos_finding, jsoncons_finding, libcxx_finding],
            ignore_third_party=True,
        )
        self.assertEqual(len(kept), 1)
        self.assertEqual(kept[0].location, "src/flat_dom.cpp:42")
        self.assertEqual(ignored, 2)

        all_kept, none_ignored = self.mod.filter_findings(
            [eidos_finding, jsoncons_finding, libcxx_finding],
            ignore_third_party=False,
        )
        self.assertEqual(len(all_kept), 3)
        self.assertEqual(none_ignored, 0)

    def test_build_sanitizer_env_wires_suppressions(self) -> None:
        supps = {
            "lsan": "/tmp/lsan.supp",
            "ubsan": "/tmp/ubsan.supp",
            "tsan": "/tmp/tsan.supp",
            "msan": "/tmp/msan.supp",
        }
        asan_env = self.mod.build_sanitizer_env(
            "asan", strict_runtime=False, base_env={}, suppression_files=supps
        )
        self.assertIn("suppressions=/tmp/lsan.supp", asan_env["LSAN_OPTIONS"])
        self.assertIn("suppressions=/tmp/ubsan.supp", asan_env["UBSAN_OPTIONS"])

        tsan_env = self.mod.build_sanitizer_env(
            "tsan", strict_runtime=False, base_env={}, suppression_files=supps
        )
        self.assertIn("suppressions=/tmp/tsan.supp", tsan_env["TSAN_OPTIONS"])

        msan_env = self.mod.build_sanitizer_env(
            "msan", strict_runtime=False, base_env={}, suppression_files=supps
        )
        self.assertIn("suppressions=/tmp/msan.supp", msan_env["MSAN_OPTIONS"])

    def test_render_markdown_and_json_report(self) -> None:
        mode_res = self.mod.ModeResult(
            mode="asan",
            status="PASS",
            build_dir="build-asan",
            duration_s=4.5,
            detail="2/2 tests passed",
            compiler="g++ 15.2.0",
            sanitizer_env={"ASAN_OPTIONS": "detect_leaks=1", "UBSAN_OPTIONS": "halt_on_error=0"},
            ctest=self.mod.CTestSummary(passed=2, failed=0, total=2, total_time_s=1.2),
            findings=[],
            fuzz_targets=[],
            notes=[],
        )
        report = self.mod.SanitizerReport(
            timestamp="2026-12-19T09:00:00Z",
            git_commit="abc1234",
            overall_status="PASS",
            strict_runtime=False,
            has_llvm_symbolizer=False,
            results=[mode_res],
        )
        md = self.mod.render_markdown_report(report)
        self.assertIn("# Eidos Sanitizer & Fuzz Report", md)
        self.assertIn("| `asan` | **PASS** |", md)
        self.assertIn("llvm-symbolizer", md)

        payload = json.loads(self.mod.render_json_report(report))
        self.assertEqual(payload["overall_status"], "PASS")
        self.assertEqual(payload["results"][0]["mode"], "asan")
        self.assertEqual(payload["results"][0]["ctest"]["passed"], 2)

    def test_parse_args_pretty_flag(self) -> None:
        default_args = self.mod.parse_args([])
        self.assertFalse(default_args.pretty)
        pretty_args = self.mod.parse_args(["--pretty"])
        self.assertTrue(pretty_args.pretty)
        both_args = self.mod.parse_args(["--pretty", "--quiet"])
        self.assertTrue(both_args.pretty)
        self.assertTrue(both_args.quiet)

    def test_progress_line_parsers(self) -> None:
        self.assertEqual(self.mod.parse_build_progress("[42/100] Building CXX object foo.o"), (42, 100))
        self.assertEqual(self.mod.parse_build_progress("[ 57%] Building CXX object foo.o"), (57, 100))
        self.assertIsNone(self.mod.parse_build_progress("random compiler warning"))

        ev_pass = self.mod.parse_ctest_progress_line(
            "3/10 Test #3: test_flat_dom ....................   Passed    0.12 sec"
        )
        self.assertEqual(ev_pass, (3, 10, "test_flat_dom", True))
        ev_fail = self.mod.parse_ctest_progress_line(
            "4/10 Test #4: test_adversarial .................***Failed    1.25 sec"
        )
        self.assertEqual(ev_fail, (4, 10, "test_adversarial", False))
        self.assertIsNone(self.mod.parse_ctest_progress_line("    Start 1: test_flat_dom"))

        fz = self.mod.parse_libfuzzer_progress_line(
            "#12345  NEW    cov: 912 ft: 2401 corp: 73/14Kb lim: 512 exec/s: 8230 rss: 185Mb L: 120"
        )
        self.assertIsNotNone(fz)
        self.assertEqual(fz.execs, 12345)
        self.assertEqual(fz.coverage, 912)
        self.assertEqual(fz.features, 2401)
        self.assertEqual(fz.corpus, "73/14Kb")
        self.assertEqual(fz.exec_per_sec, 8230)
        self.assertEqual(fz.peak_rss_mb, 185)
        self.assertIsNone(self.mod.parse_libfuzzer_progress_line("INFO: seed corpus"))

    def test_pretty_reporter_tty_and_non_tty(self) -> None:
        import io

        tty_buf = io.StringIO()
        tty_buf.isatty = lambda: True  # type: ignore[attr-defined]
        rep = self.mod.PrettyReporter(stream=tty_buf, use_color=False, is_tty=True)
        rep.start_phase("asan", "build")
        rep.update_phase("asan", "build", "42/100 (42%)")
        rep.finish_phase("asan", "build", "PASS", 3.2, "100/100 built")
        out_tty = tty_buf.getvalue()
        self.assertIn("\r", out_tty)
        self.assertIn("42/100 (42%)", out_tty)
        self.assertIn("PASS", out_tty)
        self.assertIn("100/100 built", out_tty)

        pipe_buf = io.StringIO()
        rep_pipe = self.mod.PrettyReporter(stream=pipe_buf, use_color=False, is_tty=False)
        rep_pipe.start_phase("asan", "build")
        rep_pipe.update_phase("asan", "build", "42/100 (42%)")
        rep_pipe.finish_phase("asan", "build", "PASS", 3.2, "100/100 built")
        out_pipe = pipe_buf.getvalue()
        self.assertNotIn("\r", out_pipe)
        self.assertNotIn("42/100 (42%)", out_pipe)
        self.assertIn("PASS", out_pipe)
        self.assertIn("100/100 built", out_pipe)

    def test_format_terminal_summary_pretty_totals_and_failure_tail(self) -> None:
        asan_res = self.mod.ModeResult(
            mode="asan",
            status="PASS",
            build_dir="build-asan",
            duration_s=10.5,
            detail="10/10 tests passed",
            ctest=self.mod.CTestSummary(passed=10, failed=0, total=10, total_time_s=4.2),
            ignored_third_party=2,
        )
        fuzz_res = self.mod.ModeResult(
            mode="fuzz",
            status="PASS",
            build_dir="build-fuzz",
            duration_s=20.0,
            detail="10s/target",
            fuzz_targets=[
                self.mod.FuzzTargetResult(
                    name="eidos_fuzz_html_pipeline",
                    corpus="html_pipeline",
                    status="PASS",
                    duration_s=10.0,
                    stats=self.mod.FuzzStats(
                        execs=50000,
                        exec_per_sec=5000,
                        coverage=800,
                        features=2000,
                        corpus="50/10Kb",
                        new_units_added=12,
                        peak_rss_mb=150,
                    ),
                ),
                self.mod.FuzzTargetResult(
                    name="eidos_fuzz_rules_json",
                    corpus="rules_json",
                    status="PASS",
                    duration_s=10.0,
                    stats=self.mod.FuzzStats(
                        execs=30000,
                        exec_per_sec=3000,
                        coverage=400,
                        features=900,
                        corpus="30/5Kb",
                        new_units_added=8,
                        peak_rss_mb=210,
                    ),
                ),
            ],
        )
        fail_res = self.mod.ModeResult(
            mode="tsan",
            status="FAIL",
            build_dir="build-tsan",
            duration_s=5.0,
            detail="build failed",
            failure_tail="error: undeclared identifier 'foo'\n1 error generated.",
        )
        report = self.mod.SanitizerReport(
            timestamp="2026-12-19T09:00:00Z",
            git_commit="abc1234",
            overall_status="FAIL",
            strict_runtime=False,
            has_llvm_symbolizer=True,
            results=[asan_res, fuzz_res, fail_res],
        )
        text = self.mod.format_terminal_summary(report, None, None, use_color=False, pretty=True)
        self.assertIn("Total wall time", text)
        self.assertIn("35.5s", text)
        self.assertIn("10/10 passed", text)
        self.assertIn("80,000 execs", text)
        self.assertIn("4,000 exec/s", text)
        self.assertIn("20 new units", text)
        self.assertIn("210MB peak RSS", text)
        self.assertIn("2 third-party ignored", text)
        self.assertIn("Failure excerpt (tsan)", text)
        self.assertIn("undeclared identifier 'foo'", text)


if __name__ == "__main__":
    unittest.main()
