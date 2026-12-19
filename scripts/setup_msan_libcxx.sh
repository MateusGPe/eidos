#!/usr/bin/env bash
set -euo pipefail

# Fetch, build, and install an MSan-instrumented static libc++ + libc++abi
# matching the local Clang version into <repo>/.cache/libcxx-msan (gitignored).
# All temporary sources and build artifacts are cleaned up automatically on exit.
#
# Usage:
#   ./scripts/setup_msan_libcxx.sh [options]
#
# Options:
#   --prefix <dir>     Install prefix (default: <repo>/.cache/libcxx-msan)
#   --tag <tag>        llvm-project git tag (default: auto-detected llvmorg-<clang-version>)
#   --clang <path>     C compiler (default: clang)
#   --clangxx <path>   C++ compiler (default: clang++)
#   --jobs <n>         Parallel build jobs (default: detected CPU count)
#   --force            Rebuild even if prefix already contains libc++.a
#   -h, --help         Show this help message

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PREFIX="${REPO_ROOT}/.cache/libcxx-msan"
TAG=""
CLANG_CC="clang"
CLANG_CXX="clang++"
JOBS="$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)"
FORCE=0

usage() {
    sed -n '3,17p' "$0" | sed 's/^# \{0,1\}//'
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --prefix)
            PREFIX="${2:-}"
            shift 2
            ;;
        --tag)
            TAG="${2:-}"
            shift 2
            ;;
        --clang)
            CLANG_CC="${2:-}"
            shift 2
            ;;
        --clangxx)
            CLANG_CXX="${2:-}"
            shift 2
            ;;
        --jobs)
            JOBS="${2:-}"
            shift 2
            ;;
        --force)
            FORCE=1
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "Unknown option: $1" >&2
            usage >&2
            exit 2
            ;;
    esac
done

for tool in git cmake ninja "$CLANG_CC" "$CLANG_CXX"; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "Error: required tool not found in PATH: $tool" >&2
        exit 1
    fi
done

if [[ "$FORCE" -eq 0 && -f "${PREFIX}/lib/libc++.a" && -f "${PREFIX}/include/c++/v1/version" ]]; then
    echo "MSan-instrumented libc++ already installed at: ${PREFIX}"
    echo "Pass --force to rebuild."
    exit 0
fi

if [[ -z "$TAG" ]]; then
    CLANG_VER="$("$CLANG_CXX" --version | head -n 1 | grep -oE '[0-9]+\.[0-9]+\.[0-9]+' | head -n 1 || true)"
    if [[ -z "$CLANG_VER" ]]; then
        echo "Error: could not detect Clang version from '$CLANG_CXX --version'. Pass --tag explicitly." >&2
        exit 1
    fi
    TAG="llvmorg-${CLANG_VER}"
fi

WORK_DIR="$(mktemp -d "${TMPDIR:-/tmp}/eidos-msan-libcxx.XXXXXX")"
cleanup() {
    rm -rf "$WORK_DIR"
}
trap cleanup EXIT

SRC_DIR="${WORK_DIR}/llvm-project"
BUILD_DIR="${WORK_DIR}/build"

echo "==> Cloning llvm-project (${TAG}, sparse checkout) into temp dir..."
git clone --depth 1 --branch "$TAG" --filter=blob:none --sparse \
    https://github.com/llvm/llvm-project.git "$SRC_DIR"
git -C "$SRC_DIR" sparse-checkout set cmake runtimes libcxx libcxxabi libc llvm/cmake llvm/utils/llvm-lit

echo "==> Configuring MSan libc++ + libc++abi (MemoryWithOrigins)..."
cmake -G Ninja \
    -S "${SRC_DIR}/runtimes" \
    -B "$BUILD_DIR" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER="$CLANG_CC" \
    -DCMAKE_CXX_COMPILER="$CLANG_CXX" \
    -DCMAKE_INSTALL_PREFIX="$PREFIX" \
    -DLLVM_ENABLE_RUNTIMES="libcxx;libcxxabi" \
    -DLLVM_USE_SANITIZER=MemoryWithOrigins \
    -DLIBCXX_ENABLE_SHARED=OFF \
    -DLIBCXXABI_ENABLE_SHARED=OFF \
    -DLIBCXX_ENABLE_STATIC_ABI_LIBRARY=ON \
    -DLIBCXXABI_USE_LLVM_UNWINDER=OFF \
    -DLLVM_INCLUDE_TESTS=OFF \
    -DLIBCXX_INCLUDE_BENCHMARKS=OFF \
    -DLIBCXX_INCLUDE_TESTS=OFF \
    -DLIBCXXABI_INCLUDE_TESTS=OFF

echo "==> Building libc++ and libc++abi (-j${JOBS})..."
ninja -C "$BUILD_DIR" -j "$JOBS" cxx cxxabi

echo "==> Installing to ${PREFIX}..."
rm -rf "$PREFIX"
mkdir -p "$PREFIX"
ninja -C "$BUILD_DIR" install-cxx install-cxxabi

if [[ ! -f "${PREFIX}/lib/libc++.a" || ! -f "${PREFIX}/include/c++/v1/version" ]]; then
    echo "Error: expected artifacts missing in ${PREFIX}" >&2
    exit 1
fi

echo "==> Done! Temporary sources and build files will be removed automatically."
echo "    Installed prefix: ${PREFIX}"
echo "    Run MSan with:    ./scripts/run_sanitizers_and_fuzz.sh --modes msan"
