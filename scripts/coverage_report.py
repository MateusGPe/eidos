#!/usr/bin/env python3
"""Zero-dependency gcov coverage reporter for Eidos src/."""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path


LINE_RE = re.compile(r"^\s*([^:]+):\s*(\d+):(.*)$")
BRANCH_RE = re.compile(r"^branch\s+\d+\s+(?:taken\s+(\d+%|\d+)|never executed)")


def find_repo_root(start: Path) -> Path:
    cur = start.resolve()
    for candidate in [cur, *cur.parents]:
        if (candidate / "CMakeLists.txt").is_file() and (candidate / "src").is_dir():
            return candidate
    return Path.cwd().resolve()


def collect_gcda_files(build_dir: Path) -> list[Path]:
    gcda_files: list[Path] = []
    for root, dirs, files in os.walk(build_dir):
        # Skip third-party dependency builds and test object directories
        norm_root = Path(root).as_posix()
        if "/_deps/" in norm_root or norm_root.endswith("/_deps"):
            dirs[:] = []
            continue
        for fname in files:
            if fname.endswith(".gcda"):
                p = Path(root) / fname
                p_posix = p.as_posix()
                if "/CMakeFiles/eidos.dir/" in p_posix or "/CMakeFiles/eidos_cli.dir/" in p_posix:
                    gcda_files.append(p)
    return sorted(gcda_files)


def parse_gcov_file(
    gcov_path: Path,
    repo_root: Path,
    src_root: Path,
    file_lines: dict[str, dict[int, int]],
    file_branches: dict[str, dict[tuple[int, int], int]],
) -> None:
    source_rel: str | None = None
    cur_line = 0
    branch_idx = 0

    with gcov_path.open("r", encoding="utf-8", errors="replace") as fh:
        for raw_line in fh:
            line = raw_line.rstrip("\r\n")
            m = LINE_RE.match(line)
            if m:
                count_str, lineno_str, text = m.group(1).strip(), m.group(2), m.group(3)
                lineno = int(lineno_str)
                if lineno == 0 and text.startswith("Source:"):
                    raw_src = text[len("Source:") :].strip()
                    src_path = Path(raw_src)
                    if not src_path.is_absolute():
                        src_path = (gcov_path.parent / src_path).resolve()
                    else:
                        src_path = src_path.resolve()
                    try:
                        src_path.relative_to(src_root)
                        source_rel = src_path.relative_to(repo_root).as_posix()
                    except ValueError:
                        source_rel = None
                    continue

                if source_rel is None or lineno <= 0:
                    continue

                cur_line = lineno
                branch_idx = 0

                if count_str in ("-", "====="):
                    continue
                if count_str == "#####":
                    hits = 0
                else:
                    clean = count_str.rstrip("*")
                    if not clean.isdigit():
                        continue
                    hits = int(clean)

                lines_map = file_lines.setdefault(source_rel, {})
                prev = lines_map.get(lineno, 0)
                if hits > prev:
                    lines_map[lineno] = hits
                elif lineno not in lines_map:
                    lines_map[lineno] = hits
                continue

            if source_rel is not None and cur_line > 0:
                bm = BRANCH_RE.match(line)
                if bm:
                    taken_str = bm.group(1)
                    taken = 0
                    if taken_str is not None:
                        if taken_str.endswith("%"):
                            taken = 1 if int(taken_str[:-1]) > 0 else 0
                        else:
                            taken = int(taken_str)
                    bmap = file_branches.setdefault(source_rel, {})
                    key = (cur_line, branch_idx)
                    if taken > bmap.get(key, 0):
                        bmap[key] = taken
                    elif key not in bmap:
                        bmap[key] = taken
                    branch_idx += 1


def format_uncovered_ranges(lines_map: dict[int, int]) -> str:
    uncovered = sorted(ln for ln, hits in lines_map.items() if hits == 0)
    if not uncovered:
        return "none"
    ranges: list[str] = []
    start = prev = uncovered[0]
    for ln in uncovered[1:]:
        if ln == prev + 1:
            prev = ln
        else:
            ranges.append(f"{start}" if start == prev else f"{start}-{prev}")
            start = prev = ln
    ranges.append(f"{start}" if start == prev else f"{start}-{prev}")
    return ", ".join(ranges)


def main() -> int:
    parser = argparse.ArgumentParser(description="Report gcov line/branch coverage for Eidos src/")
    parser.add_argument("build_dir", help="CMake coverage build directory")
    parser.add_argument("--min-total", type=float, default=None, help="Fail if overall src/ line %% < threshold")
    parser.add_argument("--min-file", type=float, default=None, help="Fail if any src/ .cpp file line %% < threshold")
    parser.add_argument("--uncovered", type=str, default=None, help="Show uncovered line ranges for matching files")
    parser.add_argument("--include-headers", action="store_true", help="Include src/ headers in --min-file checks")
    args = parser.parse_args()

    build_dir = Path(args.build_dir).resolve()
    if not build_dir.is_dir():
        print(f"Error: build directory not found: {build_dir}", file=sys.stderr)
        return 2

    repo_root = find_repo_root(Path(__file__).parent)
    src_root = (repo_root / "src").resolve()

    gcda_files = collect_gcda_files(build_dir)
    if not gcda_files:
        print(f"Error: no .gcda files found under {build_dir}. Did you build with -DEIDOS_COVERAGE=ON and run tests?", file=sys.stderr)
        return 2

    file_lines: dict[str, dict[int, int]] = {}
    file_branches: dict[str, dict[tuple[int, int], int]] = {}

    with tempfile.TemporaryDirectory(prefix="eidos_gcov_") as tmpdir:
        for gcda in gcda_files:
            proc = subprocess.run(
                ["gcov", "-b", "-c", "-l", "-p", str(gcda)],
                cwd=tmpdir,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                check=False,
            )
            if proc.returncode != 0:
                continue
            for gcov_file in Path(tmpdir).glob("*.gcov"):
                parse_gcov_file(gcov_file, repo_root, src_root, file_lines, file_branches)
                gcov_file.unlink()

    if not file_lines:
        print("Error: no src/ coverage data parsed.", file=sys.stderr)
        return 2

    rows = []
    total_hit = 0
    total_lines = 0
    total_br_taken = 0
    total_br = 0

    for rel, lmap in file_lines.items():
        if not rel.endswith((".cpp", ".c", ".hpp", ".h")):
            continue
        lines_n = len(lmap)
        hit_n = sum(1 for v in lmap.values() if v > 0)
        pct = (100.0 * hit_n / lines_n) if lines_n else 100.0

        bmap = file_branches.get(rel, {})
        br_n = len(bmap)
        br_hit = sum(1 for v in bmap.values() if v > 0)
        br_pct = (100.0 * br_hit / br_n) if br_n else 100.0

        rows.append((pct, rel, hit_n, lines_n, br_pct, br_hit, br_n))
        total_hit += hit_n
        total_lines += lines_n
        total_br_taken += br_hit
        total_br += br_n

    rows.sort(key=lambda r: (r[0], r[1]))

    print(f"{'File':<50} {'Lines':>13} {'Line%':>7} {'Branches':>13} {'Br%':>7}")
    print("-" * 94)
    for pct, rel, hit_n, lines_n, br_pct, br_hit, br_n in rows:
        print(f"{rel:<50} {hit_n:>5}/{lines_n:<7} {pct:>6.1f}% {br_hit:>5}/{br_n:<7} {br_pct:>6.1f}%")

    overall_pct = (100.0 * total_hit / total_lines) if total_lines else 0.0
    overall_br_pct = (100.0 * total_br_taken / total_br) if total_br else 0.0
    print("-" * 94)
    print(f"{'TOTAL (src/)':<50} {total_hit:>5}/{total_lines:<7} {overall_pct:>6.1f}% {total_br_taken:>5}/{total_br:<7} {overall_br_pct:>6.1f}%")

    if args.uncovered:
        print(f"\nUncovered lines matching '{args.uncovered}':")
        for _, rel, _, _, _, _, _ in rows:
            if args.uncovered in rel:
                print(f"  {rel}: {format_uncovered_ranges(file_lines[rel])}")

    failed = False
    if args.min_total is not None and overall_pct < args.min_total:
        print(f"\nFAIL: overall src/ line coverage {overall_pct:.2f}% < {args.min_total:.2f}%", file=sys.stderr)
        failed = True
    if args.min_file is not None:
        for pct, rel, hit_n, lines_n, _, _, _ in rows:
            if not args.include_headers and not rel.endswith((".cpp", ".c")):
                continue
            if pct < args.min_file:
                print(f"FAIL: {rel} line coverage {pct:.2f}% ({hit_n}/{lines_n}) < {args.min_file:.2f}%", file=sys.stderr)
                failed = True

    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
