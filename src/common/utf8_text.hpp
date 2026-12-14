#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace eidos::common {

/// Returns true iff every byte in `s` is 7-bit ASCII (< 0x80).
[[nodiscard]] inline bool is_ascii_only(std::string_view s) noexcept {
    for (unsigned char c : s) {
        if (c >= 0x80u) {
            return false;
        }
    }
    return true;
}

/// Trims leading and trailing ASCII whitespace (and Unicode whitespace when
/// EIDOS_HAS_UTF8PROC=1). Returns a zero-copy slice of `s`.
[[nodiscard]] std::string_view trim_ws(std::string_view s) noexcept;

/// Appends NFC-normalized UTF-8 of `s` into `out` (clears `out` first).
/// Fast-path copies directly when `s` is ASCII-only or EIDOS_HAS_UTF8PROC=0.
void normalize_nfc_into(std::string_view s, std::string &out);
[[nodiscard]] std::string normalize_nfc(std::string_view s);

/// Appends NFC + Unicode case-folded UTF-8 of `s` into `out` (clears `out` first).
/// Fast-path lowercases ASCII directly when `s` is ASCII-only or EIDOS_HAS_UTF8PROC=0.
void fold_case_utf8_into(std::string_view s, std::string &out);
[[nodiscard]] std::string fold_case_utf8(std::string_view s);

/// Case-insensitive substring check (UTF-8 aware when EIDOS_HAS_UTF8PROC=1).
[[nodiscard]] bool contains_icase_utf8(std::string_view hay, std::string_view needle);

/// Case-insensitive whole-word check (UTF-8 aware when EIDOS_HAS_UTF8PROC=1).
[[nodiscard]] bool contains_word_icase_utf8(std::string_view hay, std::string_view needle);

/// Returns true if `pos` in a case-folded UTF-8 string is a word boundary
/// (either at start/end or adjacent to a non-letter/non-digit codepoint).
[[nodiscard]] bool is_word_boundary_at(std::string_view s, size_t start, size_t len) noexcept;

} // namespace eidos::common
