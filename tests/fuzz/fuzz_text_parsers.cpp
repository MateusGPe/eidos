#include "common/filter_matcher.hpp"
#include "common/utf8_text.hpp"
#include "context/runtime_context.hpp"
#include "eval/value_normalizer.hpp"
#include "fuzz_common.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (data == nullptr || size == 0 || size > eidos::fuzz::kMaxFuzzInputSize) {
        return 0;
    }

    eidos::fuzz::FuzzedInput in(data, size);
    const uint8_t sel = in.consume_byte();
    const std::string_view p1 = in.consume_delimited('\0');
    const std::string_view p2 = in.consume_delimited('\0');
    const std::string_view rest = in.remaining();

    // 1. UTF-8 text utilities
    {
        const std::string_view trimmed = eidos::common::trim_ws(p1);
        const std::string nfc = eidos::common::normalize_nfc(trimmed);
        const std::string folded1 = eidos::common::fold_case_utf8(p1);
        const std::string folded2 = eidos::common::fold_case_utf8(p1);
        eidos::fuzz::assert_same_string(folded1, folded2, "fold_case_utf8");
        (void)nfc;
        (void)eidos::common::contains_icase_utf8(p1, p2);
        (void)eidos::common::contains_word_icase_utf8(p1, p2);
    }

    // 2. FilterMatcher (exact, prefix, substring, word, optional RE2 regex)
    {
        eidos::common::FilterMatcher fm;
        if (!p1.empty() && p1.size() <= 128u) {
            switch (sel % 5u) {
            case 0:
                fm.add_exact(p1);
                break;
            case 1:
                fm.add_prefix(p1);
                break;
            case 2:
                fm.add_substring(p1);
                break;
            case 3:
                fm.add_word(p1);
                break;
            case 4:
                (void)fm.add_regex(p1, nullptr);
                break;
            }
            fm.compile();
            const bool m1 = fm.matches(rest);
            const bool m2 = fm.matches(rest);
            if (m1 != m2) {
                eidos::fuzz::assert_same_cstr("true", "false", "filter_matcher_determinism");
            }
        }
    }

    // 3. Value normalizer across SlotType variants
    {
        std::string out1;
        std::string out2;
        const auto slot_type = static_cast<eidos::SlotType>(sel % 6u);
        eidos::eval::append_normalized_json_value(out1, p2, slot_type, "https://example.com/");
        eidos::eval::append_normalized_json_value(out2, p2, slot_type, "https://example.com/");
        eidos::fuzz::assert_same_string(out1, out2, "value_normalizer");
    }

    // 4. RuntimeContext JSON parser
    {
        eidos::RuntimeContext ctx;
        (void)ctx.load_json(rest, (sel & 0x80u) != 0u);
        const std::string j1 = ctx.save_json();
        const std::string j2 = ctx.save_json();
        eidos::fuzz::assert_same_string(j1, j2, "runtime_context_save_json");
    }

    return 0;
}
