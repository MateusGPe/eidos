#include "eval/value_normalizer.hpp"
#include "fuzz_common.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace {

constexpr size_t kHeaderBytes = 2u;
constexpr size_t kMaxParts = 2u; // [base_url]\0[raw_value]

constexpr std::array<std::string_view, 8> kBaseUrlTokens = {
    "https://example.com/list/",
    "https://shop.example.com/a/b/c?x=1",
    "http://localhost:8080/",
    "//cdn.example.com/img/",
    "not-a-url",
    "ftp://files.example.com/",
    "",
    "https://[invalid]/",
};

constexpr std::array<std::string_view, 22> kValueTokens = {
    "$1,234.56",
    "R$ 1.234,56",
    "€ 99,90",
    "£1,000.00",
    "¥12,345",
    "-123.45e+10",
    "1.2.3.4",
    "1,23,456",
    "2026-12-19",
    "2026-12-19T15:30:00Z",
    "19/12/2026",
    "Dec 19, 2026",
    "2026-02-30",
    "+1 (555) 123-4567",
    "+55 11 98765-4321",
    "0800-123-456",
    "user@example.com",
    "/relative/path?a=1#frag",
    "javascript:alert(1)",
    "NaN",
    "Infinity",
    "2147483647",
};

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (data == nullptr || size <= kHeaderBytes || size > eidos::fuzz::kMaxFuzzInputSize) {
        return 0;
    }

    const uint8_t type_sel = data[0];
    const uint8_t locale_sel = data[1];
    std::string_view cursor(reinterpret_cast<const char *>(data + kHeaderBytes), size - kHeaderBytes);
    const std::string_view base_url = eidos::fuzz::consume_delimited(cursor, '\0');
    const std::string_view raw_val = cursor;

    const auto slot_type = static_cast<eidos::SlotType>(type_sel % 6u);

    std::string out1;
    std::string out2;
    if ((locale_sel & 0x01u) == 0u) {
        eidos::eval::append_normalized_json_value(out1, raw_val, slot_type, base_url);
        eidos::eval::append_normalized_json_value(out2, raw_val, slot_type, base_url);
    } else {
        eidos::CompiledContext ctx;
        switch ((locale_sel >> 1) & 0x03u) {
        case 0:
            ctx.decimal_separator = ',';
            ctx.thousands_separator = '.';
            ctx.default_phone_country = "BR";
            break;
        case 1:
            ctx.decimal_separator = '.';
            ctx.thousands_separator = ',';
            ctx.default_phone_country = "US";
            break;
        case 2:
            ctx.decimal_separator = ',';
            ctx.thousands_separator = ' ';
            ctx.default_phone_country = "FR";
            break;
        case 3:
            ctx.decimal_separator = '\0';
            ctx.thousands_separator = '\0';
            ctx.default_phone_country = "ZZ";
            break;
        }
        eidos::eval::append_normalized_json_value(out1, raw_val, slot_type, base_url, &ctx);
        eidos::eval::append_normalized_json_value(out2, raw_val, slot_type, base_url, &ctx);
    }

    eidos::fuzz::assert_same_string(out1, out2, "value_normalizer_determinism");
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
        kBaseUrlTokens, kValueTokens);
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
