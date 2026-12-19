#include "common/filter_matcher.hpp"
#include "common/utf8_text.hpp"
#include "fuzz_common.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace {

constexpr size_t kHeaderBytes = 1u;
constexpr size_t kMaxParts = 2u; // [pattern]\0[text]

constexpr std::array<std::string_view, 14> kPatternTokens = {
    "^[a-z]+-[0-9]+$",
    "(?:foo|bar)+",
    "(?i)price|preco",
    "\\b[0-9]{1,3}\\.[0-9]{2}\\b",
    "([a-z]+)(?:\\1)",
    "\\x00",
    "a{1,100}",
    "[^\\s]+",
    "café",
    "straße",
    "価格",
    "السعر",
    "\xEF\xBB\xBF",
    "\xED\xA0\x80",
};

constexpr std::array<std::string_view, 10> kTextTokens = {
    "  CAFÉ Latte  ",
    "straße 123.45",
    "price: $99.99",
    "foo-bar-baz 007",
    "価格 1,234円",
    "السعر 50",
    "a\tb\nc\rd",
    "\xFF\xFE\x00\x80",
    "",
    "prefix_word_suffix",
};

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (data == nullptr || size <= kHeaderBytes || size > eidos::fuzz::kMaxFuzzInputSize) {
        return 0;
    }

    const uint8_t sel = data[0];
    std::string_view cursor(reinterpret_cast<const char *>(data + kHeaderBytes), size - kHeaderBytes);
    const std::string_view pattern = eidos::fuzz::consume_delimited(cursor, '\0');
    const std::string_view text = cursor;

    // 1. UTF-8 text utilities (determinism + normalization + case-folding + search)
    {
        const std::string_view trimmed = eidos::common::trim_ws(text);
        const std::string nfc1 = eidos::common::normalize_nfc(trimmed);
        const std::string nfc2 = eidos::common::normalize_nfc(trimmed);
        eidos::fuzz::assert_same_string(nfc1, nfc2, "normalize_nfc");

        const std::string folded1 = eidos::common::fold_case_utf8(text);
        const std::string folded2 = eidos::common::fold_case_utf8(text);
        eidos::fuzz::assert_same_string(folded1, folded2, "fold_case_utf8");

        (void)eidos::common::contains_icase_utf8(text, pattern);
        (void)eidos::common::contains_word_icase_utf8(text, pattern);
    }

    // 2. FilterMatcher across all 5 modes (exact, prefix, substring, word, optional RE2 regex)
    {
        eidos::common::FilterMatcher fm;
        if (!pattern.empty() && pattern.size() <= 256u) {
            switch (sel % 5u) {
            case 0:
                fm.add_exact(pattern);
                break;
            case 1:
                fm.add_prefix(pattern);
                break;
            case 2:
                fm.add_substring(pattern);
                break;
            case 3:
                fm.add_word(pattern);
                break;
            case 4:
                (void)fm.add_regex(pattern, nullptr);
                break;
            }
            if ((sel & 0x20u) != 0u) {
                fm.add_substring(pattern.substr(0, std::min<size_t>(pattern.size(), 8u)));
            }
            fm.compile();
            const bool m1 = fm.matches(text);
            const bool m2 = fm.matches(text);
            if (m1 != m2) {
                eidos::fuzz::assert_same_cstr("true", "false", "filter_matcher_determinism");
            }
        }
    }

    return 0;
}

#if defined(EIDOS_FUZZ_LIBFUZZER)
extern "C" size_t LLVMFuzzerCustomMutator(
    uint8_t *data,
    size_t size,
    size_t max_size,
    unsigned int seed) {
    return eidos::fuzz::custom_mutate_delimited(
        data, size, max_size, seed,
        kHeaderBytes, '\0', kMaxParts,
        kPatternTokens, kTextTokens);
}

extern "C" size_t LLVMFuzzerCustomCrossOver(
    const uint8_t *data1,
    size_t size1,
    const uint8_t *data2,
    size_t size2,
    uint8_t *out,
    size_t max_out_size,
    unsigned int seed) {
    return eidos::fuzz::custom_crossover_delimited(
        data1, size1, data2, size2, out, max_out_size, seed,
        kHeaderBytes, '\0', kMaxParts);
}
#endif
