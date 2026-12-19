#include "eidos.h"
#include "fuzz_common.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace {

eidos_config_t make_config(uint8_t flags, uint8_t mode_byte) {
    eidos_config_t cfg = eidos_default_config();
    cfg.fit_mode = static_cast<eidos_fit_mode_t>(mode_byte % 4u);
    cfg.enable_wrapper_contraction = (flags & 0x01u) != 0u;
    cfg.enable_apted_alignment = (flags & 0x02u) != 0u;
    cfg.enable_disjunctive_schemas = (flags & 0x04u) != 0u;
    cfg.enable_unordered_sibling_alignment = (flags & 0x08u) != 0u;
    cfg.enable_robust_locators = (flags & 0x10u) != 0u;
    cfg.enable_sais_suffix_array = (flags & 0x20u) != 0u;
    cfg.enable_hdbscan_clustering = (flags & 0x40u) != 0u;
    cfg.enable_cetd_boilerplate_removal = (flags & 0x80u) != 0u;
    cfg.apted_max_nodes = 64u;
    cfg.top_k_regions = 1u + (mode_byte % 3u);
    return cfg;
}

void check_fit_and_extract(
    std::string_view html,
    const eidos_config_t &cfg,
    bool run_second_pass) {
    const char *docs[1] = {html.data()};
    const size_t lens[1] = {html.size()};

    eidos_model_t *m1 = eidos_fit_html(docs, lens, 1, &cfg);
    if (m1 == nullptr) {
        if (run_second_pass) {
            eidos_model_t *m2 = eidos_fit_html(docs, lens, 1, &cfg);
            if (m2 != nullptr) {
                eidos_free_model(m2);
                eidos::fuzz::assert_same_cstr(nullptr, "non-null", "fit_html_nullness");
            }
        }
        return;
    }

    char *r1 = eidos_save_rules_json(m1);
    char *e1 = eidos_extract_html_json(m1, html.data(), html.size());
    char *t1 = eidos_emit_template(m1, EIDOS_TEMPLATE_JINJA2);

    if (run_second_pass) {
        eidos_model_t *m2 = eidos_fit_html(docs, lens, 1, &cfg);
        if (m2 != nullptr) {
            char *r2 = eidos_save_rules_json(m2);
            char *e2 = eidos_extract_html_json(m2, html.data(), html.size());
            char *t2 = eidos_emit_template(m2, EIDOS_TEMPLATE_JINJA2);
            eidos::fuzz::assert_same_cstr(r1, r2, "save_rules_json");
            eidos::fuzz::assert_same_cstr(e1, e2, "extract_html_json");
            eidos::fuzz::assert_same_cstr(t1, t2, "emit_template");
            eidos_free_string(r2);
            eidos_free_string(e2);
            eidos_free_string(t2);
            eidos_free_model(m2);
        } else {
            eidos::fuzz::assert_same_cstr("non-null", nullptr, "fit_html_nullness");
        }
    }

    eidos_free_string(r1);
    eidos_free_string(e1);
    eidos_free_string(t1);
    eidos_free_model(m1);
}

void check_distill(std::string_view html, uint8_t flags, uint8_t mode_byte) {
    eidos_distill_config_t dcfg = eidos_default_distill_config();
    dcfg.format = static_cast<eidos_distill_format_t>(mode_byte % 3u);
    dcfg.ignore_hashed_classes = (flags & 0x01u) != 0u;
    dcfg.enable_cetd_boilerplate_removal = (flags & 0x80u) != 0u;
    dcfg.max_output_bytes = 16u * 1024u;

    char *d1 = eidos_distill_html(html.data(), html.size(), &dcfg);
    char *d2 = eidos_distill_html(html.data(), html.size(), &dcfg);
    eidos::fuzz::assert_same_cstr(d1, d2, "distill_html");
    eidos_free_string(d1);
    eidos_free_string(d2);
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (data == nullptr || size == 0 || size > eidos::fuzz::kMaxFuzzInputSize) {
        return 0;
    }

    eidos::fuzz::FuzzedInput in(data, size);
    const uint8_t flags = in.consume_byte();
    const uint8_t mode_byte = in.consume_byte();
    const std::string_view html = in.remaining();
    if (html.empty()) {
        return 0;
    }

    const eidos_config_t cfg = make_config(flags, mode_byte);
    check_fit_and_extract(html, cfg, /*run_second_pass=*/true);
    check_distill(html, flags, mode_byte);
    return 0;
}
