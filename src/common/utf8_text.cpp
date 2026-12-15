#include "common/utf8_text.hpp"
#include "common/portability.hpp"

#include <cstdlib>

#if EIDOS_HAS_UTF8PROC
#include <utf8proc.h>
#endif

namespace eidos::common {
namespace {

constexpr bool is_ascii_ws(unsigned char c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

constexpr bool is_ascii_alnum(unsigned char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

void ascii_lower_into(std::string_view s, std::string &out) {
    out.resize(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        out[i] = (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : static_cast<char>(c);
    }
}

#if EIDOS_HAS_UTF8PROC
bool is_unicode_ws_cp(utf8proc_int32_t cp) noexcept {
    if (cp < 0x80) {
        return is_ascii_ws(static_cast<unsigned char>(cp));
    }
    if (cp == 0x0085 || cp == 0x2028 || cp == 0x2029) {
        return true;
    }
    const utf8proc_category_t cat = utf8proc_category(cp);
    return cat == UTF8PROC_CATEGORY_ZS ||
           cat == UTF8PROC_CATEGORY_ZL ||
           cat == UTF8PROC_CATEGORY_ZP;
}

bool is_unicode_alnum_cp(utf8proc_int32_t cp) noexcept {
    if (cp < 0x80) {
        return is_ascii_alnum(static_cast<unsigned char>(cp));
    }
    const utf8proc_category_t cat = utf8proc_category(cp);
    return (cat >= UTF8PROC_CATEGORY_LU && cat <= UTF8PROC_CATEGORY_LO) ||
           (cat >= UTF8PROC_CATEGORY_ND && cat <= UTF8PROC_CATEGORY_NO);
}

bool map_utf8proc_into(std::string_view s, utf8proc_option_t opts, std::string &out) {
    if (s.empty()) {
        out.clear();
        return true;
    }
    utf8proc_uint8_t *mapped = nullptr;
    const utf8proc_ssize_t len = utf8proc_map(
        reinterpret_cast<const utf8proc_uint8_t *>(s.data()),
        static_cast<utf8proc_ssize_t>(s.size()),
        &mapped,
        opts);
    if (len < 0 || mapped == nullptr) {
        std::free(mapped);
        return false;
    }
    out.assign(reinterpret_cast<const char *>(mapped), static_cast<size_t>(len));
    std::free(mapped);
    return true;
}
#endif

bool contains_icase_ascii(std::string_view hay, std::string_view needle) noexcept {
    if (needle.empty() || hay.size() < needle.size()) {
        return false;
    }
    for (size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        bool eq = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            if (ascii_tolower(static_cast<unsigned char>(hay[i + j])) !=
                ascii_tolower(static_cast<unsigned char>(needle[j]))) {
                eq = false;
                break;
            }
        }
        if (eq) {
            return true;
        }
    }
    return false;
}

bool contains_word_icase_ascii(std::string_view hay, std::string_view needle) noexcept {
    if (needle.empty() || hay.size() < needle.size()) {
        return false;
    }
    for (size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        if (i > 0 && is_ascii_alnum(static_cast<unsigned char>(hay[i - 1]))) {
            continue;
        }
        if (i + needle.size() < hay.size() &&
            is_ascii_alnum(static_cast<unsigned char>(hay[i + needle.size()]))) {
            continue;
        }
        bool eq = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            if (ascii_tolower(static_cast<unsigned char>(hay[i + j])) !=
                ascii_tolower(static_cast<unsigned char>(needle[j]))) {
                eq = false;
                break;
            }
        }
        if (eq) {
            return true;
        }
    }
    return false;
}

} // namespace

std::string_view trim_ws(std::string_view s) noexcept {
    while (!s.empty() && is_ascii_ws(static_cast<unsigned char>(s.front()))) {
        s.remove_prefix(1);
    }
    while (!s.empty() && is_ascii_ws(static_cast<unsigned char>(s.back()))) {
        s.remove_suffix(1);
    }
#if EIDOS_HAS_UTF8PROC
    while (!s.empty() && static_cast<unsigned char>(s.front()) >= 0x80u) {
        utf8proc_int32_t cp = -1;
        const utf8proc_ssize_t n = utf8proc_iterate(
            reinterpret_cast<const utf8proc_uint8_t *>(s.data()),
            static_cast<utf8proc_ssize_t>(s.size()),
            &cp);
        if (n <= 0 || cp < 0 || !is_unicode_ws_cp(cp)) {
            break;
        }
        s.remove_prefix(static_cast<size_t>(n));
        while (!s.empty() && is_ascii_ws(static_cast<unsigned char>(s.front()))) {
            s.remove_prefix(1);
        }
    }
    while (!s.empty() && static_cast<unsigned char>(s.back()) >= 0x80u) {
        // Walk back up to 4 bytes to find the UTF-8 lead byte.
        size_t start = s.size();
        size_t back = 0;
        while (start > 0 && back < 4) {
            --start;
            ++back;
            if ((static_cast<unsigned char>(s[start]) & 0xC0u) != 0x80u) {
                break;
            }
        }
        utf8proc_int32_t cp = -1;
        const utf8proc_ssize_t n = utf8proc_iterate(
            reinterpret_cast<const utf8proc_uint8_t *>(s.data() + start),
            static_cast<utf8proc_ssize_t>(s.size() - start),
            &cp);
        if (n <= 0 || static_cast<size_t>(n) != (s.size() - start) || cp < 0 ||
            !is_unicode_ws_cp(cp)) {
            break;
        }
        s.remove_suffix(static_cast<size_t>(n));
        while (!s.empty() && is_ascii_ws(static_cast<unsigned char>(s.back()))) {
            s.remove_suffix(1);
        }
    }
#endif
    return s;
}

void normalize_nfc_into(std::string_view s, std::string &out) {
#if EIDOS_HAS_UTF8PROC
    if (!is_ascii_only(s) &&
        map_utf8proc_into(s, static_cast<utf8proc_option_t>(UTF8PROC_STABLE | UTF8PROC_COMPOSE), out)) {
        return;
    }
#endif
    out.assign(s);
}

std::string normalize_nfc(std::string_view s) {
    std::string out;
    normalize_nfc_into(s, out);
    return out;
}

void fold_case_utf8_into(std::string_view s, std::string &out) {
#if EIDOS_HAS_UTF8PROC
    if (!is_ascii_only(s) &&
        map_utf8proc_into(
            s,
            static_cast<utf8proc_option_t>(UTF8PROC_STABLE | UTF8PROC_COMPOSE | UTF8PROC_CASEFOLD),
            out)) {
        return;
    }
#endif
    ascii_lower_into(s, out);
}

std::string fold_case_utf8(std::string_view s) {
    std::string out;
    fold_case_utf8_into(s, out);
    return out;
}

bool is_word_boundary_at(std::string_view s, size_t start, size_t len) noexcept {
    if (start > 0) {
        const unsigned char prev = static_cast<unsigned char>(s[start - 1]);
        if (prev < 0x80u) {
            if (is_ascii_alnum(prev)) {
                return false;
            }
        } else {
#if EIDOS_HAS_UTF8PROC
            size_t cp_start = start;
            size_t back = 0;
            while (cp_start > 0 && back < 4) {
                --cp_start;
                ++back;
                if ((static_cast<unsigned char>(s[cp_start]) & 0xC0u) != 0x80u) {
                    break;
                }
            }
            utf8proc_int32_t cp = -1;
            const utf8proc_ssize_t n = utf8proc_iterate(
                reinterpret_cast<const utf8proc_uint8_t *>(s.data() + cp_start),
                static_cast<utf8proc_ssize_t>(start - cp_start),
                &cp);
            if (n > 0 && static_cast<size_t>(n) == (start - cp_start) && cp >= 0 &&
                is_unicode_alnum_cp(cp)) {
                return false;
            }
#endif
        }
    }

    const size_t end = start + len;
    if (end < s.size()) {
        const unsigned char next = static_cast<unsigned char>(s[end]);
        if (next < 0x80u) {
            if (is_ascii_alnum(next)) {
                return false;
            }
        } else {
#if EIDOS_HAS_UTF8PROC
            utf8proc_int32_t cp = -1;
            const utf8proc_ssize_t n = utf8proc_iterate(
                reinterpret_cast<const utf8proc_uint8_t *>(s.data() + end),
                static_cast<utf8proc_ssize_t>(s.size() - end),
                &cp);
            if (n > 0 && cp >= 0 && is_unicode_alnum_cp(cp)) {
                return false;
            }
#endif
        }
    }
    return true;
}

bool contains_icase_utf8(std::string_view hay, std::string_view needle) {
    if (needle.empty() || hay.empty()) {
        return false;
    }
    if (is_ascii_only(hay) && is_ascii_only(needle)) {
        return contains_icase_ascii(hay, needle);
    }
    const std::string h = fold_case_utf8(hay);
    const std::string n = fold_case_utf8(needle);
    return !n.empty() && h.find(n) != std::string::npos;
}

bool contains_word_icase_utf8(std::string_view hay, std::string_view needle) {
    if (needle.empty() || hay.empty()) {
        return false;
    }
    if (is_ascii_only(hay) && is_ascii_only(needle)) {
        return contains_word_icase_ascii(hay, needle);
    }
    const std::string h = fold_case_utf8(hay);
    const std::string n = fold_case_utf8(needle);
    if (n.empty()) {
        return false;
    }
    size_t pos = 0;
    while ((pos = h.find(n, pos)) != std::string::npos) {
        if (is_word_boundary_at(h, pos, n.size())) {
            return true;
        }
        ++pos;
    }
    return false;
}

} // namespace eidos::common
