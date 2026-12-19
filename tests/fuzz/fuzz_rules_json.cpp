#include "eidos.h"
#include "fuzz_common.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace {

constexpr size_t kHeaderBytes = 2u;
constexpr size_t kMaxParts = 3u; // [rules_json]\0[mapping_json]\0[html]

constexpr std::array<std::string_view, 16> kRulesJsonTokens = {
    R"({"version":1,"container":{"tag_name":"div"},"record_schema":{"tag_name":"div","children":[]},"slots":[]})",
    R"("similarity_threshold":0.65)",
    R"("simhash_max_hamming":12)",
    R"("stride":1)",
    R"("anchor_path":[{"tag_name":"body","required_classes":[],"required_id":"","sibling_index_fallback":0}])",
    R"("landmark":{"tag_name":"h2","text":"Products","lca_up_steps":1,"down_tags":["div"]})",
    R"("robust_locators":[{"tag_name":"div","specificity_score":10}])",
    R"("baseline":{"centroid_simhash":"0123456789abcdef","train_doc_count":1})",
    R"("metadata":{"version_hash":"abc","slot_aliases":{"old":"new"}})",
    R"("variants":[{"tag_name":"span","text_slot_id":0}])",
    R"("regions":[)",
    R"("css_canonicalization":{"enabled":true,"config":{"min_prop_jaccard":0.75}})",
    R"("inferred_type":2)",
    R"("dynamic_attrs":[{"name":"href","slot_id":0}])",
    R"("is_disjunction":true)",
    R"("unordered_children":true)",
};

constexpr std::array<std::string_view, 10> kMappingOrHtmlTokens = {
    R"({"rename":{"slot_0":"title"},"required":["title"],"optional":[]})",
    R"({"rename":{"price":"amount"}})",
    R"({"required":["slot_0"]})",
    R"({"optional":["slot_0"]})",
    R"({"rename":{},"required":[]})",
    R"(<div><span class="price">$10</span></div>)",
    R"(<ul><li>A</li><li>B</li></ul>)",
    R"(<a href="/x">link</a>)",
    "NaN",
    "null",
};

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (data == nullptr || size <= kHeaderBytes || size > eidos::fuzz::kMaxFuzzInputSize) {
        return 0;
    }

    const uint8_t schema_sel = data[0];
    const uint8_t edge_sel = data[1];

    std::string_view cursor(reinterpret_cast<const char *>(data + kHeaderBytes), size - kHeaderBytes);
    const std::string_view rules_json = eidos::fuzz::consume_delimited(cursor, '\0');
    const std::string_view mapping_json = eidos::fuzz::consume_delimited(cursor, '\0');
    const std::string_view html = cursor;

    eidos_model_t *m1 = eidos_load_rules_json(rules_json.data(), rules_json.size());
    eidos_model_t *m2 = eidos_load_rules_json(rules_json.data(), rules_json.size());
    if ((m1 == nullptr) != (m2 == nullptr)) {
        if (m1 != nullptr) eidos_free_model(m1);
        if (m2 != nullptr) eidos_free_model(m2);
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

    // Exercise bind_slots with dedicated mapping_json (and fallback empty probe).
    eidos_model_t *bound = eidos_bind_slots(m1, mapping_json.data(), mapping_json.size());
    if (bound != nullptr) {
        char *bsaved = eidos_save_rules_json(bound);
        eidos_free_string(bsaved);
        char *bext = eidos_extract_html_json(bound, html.data(), html.size());
        eidos_free_string(bext);
        eidos_free_model(bound);
    }

    // Exercise extract_html_with_diag_options with boundary floats/ints.
    eidos_diag_config_t dcfg = eidos_default_diag_config();
    dcfg.min_required_fill_rate = eidos::fuzz::pick_boundary_float(edge_sel, 0.90f);
    dcfg.min_type_conformance = eidos::fuzz::pick_boundary_float(static_cast<uint8_t>(edge_sel >> 2), 0.80f);
    dcfg.max_simhash_hamming = eidos::fuzz::pick_boundary_hamming(static_cast<uint8_t>(edge_sel >> 4));
    dcfg.min_record_count = eidos::fuzz::pick_boundary_u32(static_cast<uint8_t>(edge_sel >> 1), 1u);
    eidos_extract_options_t eopts = eidos_default_extract_options();
    eopts.diag_cfg = &dcfg;
    eopts.normalize_values = (edge_sel & 0x40u) != 0u;
    eopts.enable_bipartite_slot_matching = (edge_sel & 0x80u) != 0u;
    char *diag = eidos_extract_html_with_diag_options(m1, html.data(), html.size(), &eopts);
    eidos_free_string(diag);

    eidos_free_model(m1);
    eidos_free_model(m2);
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
        kRulesJsonTokens, kMappingOrHtmlTokens);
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
