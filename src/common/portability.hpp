#pragma once

// ── OS & Platform Detection ──────────────────────────────────────────────────
#if defined(__EMSCRIPTEN__)
#  define EIDOS_OS_WASM 1
#else
#  define EIDOS_OS_WASM 0
#endif

#if defined(_WIN32)
#  define EIDOS_OS_WINDOWS 1
#else
#  define EIDOS_OS_WINDOWS 0
#endif

#if defined(__APPLE__) && defined(__MACH__)
#  define EIDOS_OS_MACOS 1
#else
#  define EIDOS_OS_MACOS 0
#endif

#if defined(__linux__) && !defined(__EMSCRIPTEN__)
#  define EIDOS_OS_LINUX 1
#else
#  define EIDOS_OS_LINUX 0
#endif

// ── Architecture Detection ───────────────────────────────────────────────────
#if defined(__x86_64__) || defined(_M_X64)
#  define EIDOS_ARCH_X86_64 1
#else
#  define EIDOS_ARCH_X86_64 0
#endif

#if defined(__aarch64__) || defined(_M_ARM64)
#  define EIDOS_ARCH_ARM64 1
#else
#  define EIDOS_ARCH_ARM64 0
#endif

// ── C++20 Feature-Test Macros ────────────────────────────────────────────────
#if defined(__has_include)
#  if __has_include(<version>)
#    include <version>
#  endif
#endif

// Apple libc++ gates floating-point std::to_chars/std::from_chars behind macOS 13.3+ availability.
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L && \
    !(EIDOS_OS_MACOS && defined(__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__) && \
      __ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__ < 130300)
#  define EIDOS_HAS_FLOAT_CHARCONV 1
#else
#  define EIDOS_HAS_FLOAT_CHARCONV 0
#endif

#include <atomic>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <locale>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#if EIDOS_OS_WINDOWS
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#else
#  include <climits>
#  include <sys/stat.h>
#  include <unistd.h>
#endif

// ── Deprecation Warning Suppression Helpers ──────────────────────────────────
#if defined(__clang__)
#  define EIDOS_PUSH_IGNORE_DEPRECATED() \
      _Pragma("clang diagnostic push") \
      _Pragma("clang diagnostic ignored \"-Wdeprecated-declarations\"")
#  define EIDOS_POP_IGNORE_DEPRECATED() _Pragma("clang diagnostic pop")
#elif defined(__GNUC__)
#  define EIDOS_PUSH_IGNORE_DEPRECATED() \
      _Pragma("GCC diagnostic push") \
      _Pragma("GCC diagnostic ignored \"-Wdeprecated-declarations\"")
#  define EIDOS_POP_IGNORE_DEPRECATED() _Pragma("GCC diagnostic pop")
#elif defined(_MSC_VER)
#  define EIDOS_PUSH_IGNORE_DEPRECATED() \
      __pragma(warning(push)) \
      __pragma(warning(disable : 4996))
#  define EIDOS_POP_IGNORE_DEPRECATED() __pragma(warning(pop))
#else
#  define EIDOS_PUSH_IGNORE_DEPRECATED()
#  define EIDOS_POP_IGNORE_DEPRECATED()
#endif

namespace eidos {

/// Portable atomic shared_ptr wrapper.
/// Uses C++20 std::atomic<std::shared_ptr<T>> when __cpp_lib_atomic_shared_ptr >= 201711L,
/// and falls back to std::atomic_*_explicit free functions on Apple libc++ / GCC < 12.
template <typename T>
class AtomicSharedPtr {
public:
    AtomicSharedPtr() noexcept = default;

    explicit AtomicSharedPtr(std::shared_ptr<T> desired) noexcept
        : val_(std::move(desired)) {}

    AtomicSharedPtr(const AtomicSharedPtr &) = delete;
    AtomicSharedPtr &operator=(const AtomicSharedPtr &) = delete;

    [[nodiscard]] std::shared_ptr<T> load(
        std::memory_order order = std::memory_order_seq_cst) const noexcept {
#if defined(__cpp_lib_atomic_shared_ptr) && __cpp_lib_atomic_shared_ptr >= 201711L
        return val_.load(order);
#else
        EIDOS_PUSH_IGNORE_DEPRECATED()
        auto res = std::atomic_load_explicit(&val_, order);
        EIDOS_POP_IGNORE_DEPRECATED()
        return res;
#endif
    }

    void store(
        std::shared_ptr<T> desired,
        std::memory_order order = std::memory_order_seq_cst) noexcept {
#if defined(__cpp_lib_atomic_shared_ptr) && __cpp_lib_atomic_shared_ptr >= 201711L
        val_.store(std::move(desired), order);
#else
        EIDOS_PUSH_IGNORE_DEPRECATED()
        std::atomic_store_explicit(&val_, std::move(desired), order);
        EIDOS_POP_IGNORE_DEPRECATED()
#endif
    }

    [[nodiscard]] std::shared_ptr<T> exchange(
        std::shared_ptr<T> desired,
        std::memory_order order = std::memory_order_seq_cst) noexcept {
#if defined(__cpp_lib_atomic_shared_ptr) && __cpp_lib_atomic_shared_ptr >= 201711L
        return val_.exchange(std::move(desired), order);
#else
        EIDOS_PUSH_IGNORE_DEPRECATED()
        auto res = std::atomic_exchange_explicit(&val_, std::move(desired), order);
        EIDOS_POP_IGNORE_DEPRECATED()
        return res;
#endif
    }

    bool compare_exchange_weak(
        std::shared_ptr<T> &expected,
        std::shared_ptr<T> desired,
        std::memory_order success = std::memory_order_seq_cst,
        std::memory_order failure = std::memory_order_seq_cst) noexcept {
#if defined(__cpp_lib_atomic_shared_ptr) && __cpp_lib_atomic_shared_ptr >= 201711L
        return val_.compare_exchange_weak(expected, std::move(desired), success, failure);
#else
        EIDOS_PUSH_IGNORE_DEPRECATED()
        bool ok = std::atomic_compare_exchange_weak_explicit(
            &val_, &expected, std::move(desired), success, failure);
        EIDOS_POP_IGNORE_DEPRECATED()
        return ok;
#endif
    }

    bool compare_exchange_strong(
        std::shared_ptr<T> &expected,
        std::shared_ptr<T> desired,
        std::memory_order success = std::memory_order_seq_cst,
        std::memory_order failure = std::memory_order_seq_cst) noexcept {
#if defined(__cpp_lib_atomic_shared_ptr) && __cpp_lib_atomic_shared_ptr >= 201711L
        return val_.compare_exchange_strong(expected, std::move(desired), success, failure);
#else
        EIDOS_PUSH_IGNORE_DEPRECATED()
        bool ok = std::atomic_compare_exchange_strong_explicit(
            &val_, &expected, std::move(desired), success, failure);
        EIDOS_POP_IGNORE_DEPRECATED()
        return ok;
#endif
    }

private:
#if defined(__cpp_lib_atomic_shared_ptr) && __cpp_lib_atomic_shared_ptr >= 201711L
    std::atomic<std::shared_ptr<T>> val_;
#else
    std::shared_ptr<T> val_;
#endif
};

namespace common {

// ── Locale-Independent ASCII Character Helpers ───────────────────────────────
[[nodiscard]] constexpr bool ascii_isspace(unsigned char c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

[[nodiscard]] constexpr bool is_ascii_blank(std::string_view s) noexcept {
    for (unsigned char c : s) {
        if (!ascii_isspace(c)) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] constexpr unsigned char ascii_tolower(unsigned char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<unsigned char>(c + ('a' - 'A')) : c;
}

[[nodiscard]] constexpr unsigned char ascii_toupper(unsigned char c) noexcept {
    return (c >= 'a' && c <= 'z') ? static_cast<unsigned char>(c - ('a' - 'A')) : c;
}

[[nodiscard]] constexpr bool ascii_iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        if (ascii_tolower(static_cast<unsigned char>(a[i])) !=
            ascii_tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

// ── Locale-Independent Floating-Point Parsing & Formatting ───────────────────
[[nodiscard]] inline bool parse_double_c(std::string_view s, double &out) noexcept {
    if (s.empty() || ascii_isspace(static_cast<unsigned char>(s.front()))) {
        return false;
    }
#if EIDOS_HAS_FLOAT_CHARCONV
    const char *begin = s.data();
    const char *end = begin + s.size();
    double val = 0.0;
    auto [ptr, ec] = std::from_chars(begin, end, val);
    if (ec != std::errc() || ptr != end || !std::isfinite(val)) {
        return false;
    }
    out = val;
    return true;
#else
    if (ascii_isspace(static_cast<unsigned char>(s.back()))) {
        return false;
    }
    try {
        std::istringstream iss{std::string(s)};
        iss.imbue(std::locale::classic());
        double val = 0.0;
        if (!(iss >> val) || !std::isfinite(val)) {
            return false;
        }
        char trailing = '\0';
        if (iss.get(trailing)) {
            return false;
        }
        out = val;
        return true;
    } catch (...) {
        return false;
    }
#endif
}

inline void append_fixed_4(std::string &out, double val) {
#if EIDOS_HAS_FLOAT_CHARCONV
    char buf[64];
    auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), val, std::chars_format::fixed, 4);
    if (ec == std::errc()) {
        out.append(buf, static_cast<size_t>(ptr - buf));
        return;
    }
#endif
    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    oss << std::fixed << std::setprecision(4) << val;
    out.append(oss.str());
}

inline void append_double_c(std::string &out, double val) {
    if (!std::isfinite(val)) {
        out.push_back('0');
        return;
    }
#if EIDOS_HAS_FLOAT_CHARCONV
    char buf[64];
    auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), val);
    if (ec == std::errc{}) {
        out.append(buf, static_cast<size_t>(ptr - buf));
        return;
    }
#endif
    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    oss << std::setprecision(15) << val;
    out.append(oss.str());
}

// ── Portable Local File & Containment Helper (Replaces std::filesystem) ──────
namespace detail {

[[nodiscard]] inline bool is_absolute_rel_path(std::string_view p) noexcept {
    if (p.empty()) {
        return false;
    }
    if (p.front() == '/' || p.front() == '\\') {
        return true;
    }
    if (p.size() >= 2 &&
        ((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) &&
        p[1] == ':') {
        return true;
    }
    return false;
}

[[nodiscard]] inline bool canonicalize_existing_path(
    std::string_view raw,
    std::string &out_canon,
    bool &out_is_regular_file) {
    if (raw.empty()) {
        return false;
    }
    const std::string raw_str(raw);
#if EIDOS_OS_WINDOWS
    char buf[MAX_PATH * 4];
    const DWORD len = GetFullPathNameA(raw_str.c_str(), static_cast<DWORD>(sizeof(buf)), buf, nullptr);
    if (len == 0 || len >= sizeof(buf)) {
        return false;
    }
    const DWORD attrs = GetFileAttributesA(buf);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        return false;
    }
    out_is_regular_file = (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
    out_canon.assign(buf, len);
    while (out_canon.size() > 3 && (out_canon.back() == '\\' || out_canon.back() == '/')) {
        out_canon.pop_back();
    }
    return true;
#else
    char *resolved = ::realpath(raw_str.c_str(), nullptr);
    if (resolved == nullptr) {
        return false;
    }
    out_canon.assign(resolved);
    std::free(resolved);
    struct stat st {};
    if (::stat(out_canon.c_str(), &st) != 0) {
        return false;
    }
    out_is_regular_file = S_ISREG(st.st_mode);
    return true;
#endif
}

[[nodiscard]] inline bool path_is_strictly_within(
    std::string_view base,
    std::string_view target) noexcept {
    if (target.size() <= base.size()) {
        return false;
    }
#if EIDOS_OS_WINDOWS
    for (size_t i = 0; i < base.size(); ++i) {
        const unsigned char bc = ascii_tolower(static_cast<unsigned char>(base[i]));
        const unsigned char tc = ascii_tolower(static_cast<unsigned char>(target[i]));
        if (bc != tc) {
            return false;
        }
    }
    const char sep = target[base.size()];
    return base.back() == '\\' || base.back() == '/' || sep == '\\' || sep == '/';
#else
    if (target.substr(0, base.size()) != base) {
        return false;
    }
    return base.back() == '/' || target[base.size()] == '/';
#endif
}

} // namespace detail

/// Safely reads a local regular file at `rel_path` strictly contained within `base_dir`.
/// Rejects URLs, absolute paths, and `..` path traversal without requiring std::filesystem.
[[nodiscard]] inline bool read_contained_regular_file(
    std::string_view base_dir,
    std::string_view rel_path,
    std::string &out_contents) {
    if (base_dir.empty() || rel_path.empty()) {
        return false;
    }
    if (rel_path.find("://") != std::string_view::npos || rel_path.starts_with("//")) {
        return false;
    }
    const size_t q = rel_path.find_first_of("?#");
    if (q != std::string_view::npos) {
        rel_path = rel_path.substr(0, q);
    }
    if (rel_path.empty() || detail::is_absolute_rel_path(rel_path)) {
        return false;
    }

    std::string canon_base;
    bool base_is_file = false;
    if (!detail::canonicalize_existing_path(base_dir, canon_base, base_is_file) || base_is_file) {
        return false;
    }

    std::string joined = canon_base;
#if EIDOS_OS_WINDOWS
    if (joined.back() != '\\' && joined.back() != '/') {
        joined.push_back('\\');
    }
#else
    if (joined.back() != '/') {
        joined.push_back('/');
    }
#endif
    joined.append(rel_path);

    std::string canon_target;
    bool target_is_file = false;
    if (!detail::canonicalize_existing_path(joined, canon_target, target_is_file) || !target_is_file) {
        return false;
    }
    if (!detail::path_is_strictly_within(canon_base, canon_target)) {
        return false;
    }

    std::ifstream in(canon_target, std::ios::binary);
    if (!in) {
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    out_contents = ss.str();
    return true;
}

} // namespace common
} // namespace eidos
