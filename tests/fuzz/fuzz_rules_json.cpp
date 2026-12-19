#include "eidos.h"
#include "fuzz_common.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (data == nullptr || size == 0 || size > eidos::fuzz::kMaxFuzzInputSize) {
        return 0;
    }

    eidos::fuzz::FuzzedInput in(data, size);
    const uint8_t schema_sel = in.consume_byte();
    const std::string_view rules_json = in.consume_delimited('\0');
    const std::string_view html = in.remaining();

    eidos_model_t *m1 = eidos_load_rules_json(rules_json.data(), rules_json.size());
    eidos_model_t *m2 = eidos_load_rules_json(rules_json.data(), rules_json.size());
    if ((m1 == nullptr) != (m2 == nullptr)) {
        if (m1 != nullptr) {
            eidos_free_model(m1);
        }
        if (m2 != nullptr) {
            eidos_free_model(m2);
        }
        eidos::fuzz::assert_same_cstr(
            m1 ? "non-null" : nullptr,
            m2 ? "non-null" : nullptr,
            "load_rules_json_nullness");
    }
    if (m1 == nullptr) {
        return 0;
    }

    char *saved1 = eidos_save_rules_json(m1);
    char *saved2 = eidos_save_rules_json(m2);
    eidos::fuzz::assert_same_cstr(saved1, saved2, "roundtrip_save_rules_json");
    eidos_free_string(saved1);
    eidos_free_string(saved2);

    char *ext1 = eidos_extract_html_json(m1, html.data(), html.size());
    char *ext2 = eidos_extract_html_json(m2, html.data(), html.size());
    eidos::fuzz::assert_same_cstr(ext1, ext2, "rules_extract_html_json");
    eidos_free_string(ext1);
    eidos_free_string(ext2);

    char *xsel = eidos_export_xsel2_spec(m1);
    eidos_free_string(xsel);

    const auto fmt = static_cast<eidos_schema_format_t>(schema_sel % 3u);
    char *schema = eidos_export_schema(m1, fmt);
    eidos_free_string(schema);

    const auto dialect = static_cast<eidos_template_dialect_t>(schema_sel % 2u);
    char *tmpl = eidos_emit_template(m1, dialect);
    eidos_free_string(tmpl);

    eidos_model_t *bound = eidos_bind_slots(m1, rules_json.data(), rules_json.size());
    if (bound != nullptr) {
        eidos_free_model(bound);
    }

    eidos_free_model(m1);
    eidos_free_model(m2);
    return 0;
}
