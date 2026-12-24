#include "eidos.h"
#if defined(EIDOS_HAS_CSS_SIGNATURES) && EIDOS_HAS_CSS_SIGNATURES
#include "eidos_css.h"
#endif

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EIDOS_CHECK(cond)                                                     \
    do {                                                                      \
        if (!(cond)) {                                                        \
            fprintf(stderr, "CHECK FAILED at %s:%d: %s\n", __FILE__,          \
                    __LINE__, #cond);                                         \
            return 1;                                                         \
        }                                                                     \
    } while (0)

int main(void) {
    /* Verify default configuration values */
    eidos_config_t cfg = eidos_default_config();
    EIDOS_CHECK(fabsf(cfg.similarity_threshold - 0.65f) < 1e-6f);
    EIDOS_CHECK(cfg.simhash_max_hamming == 12);
    EIDOS_CHECK(cfg.ignore_hashed_classes == true);
    EIDOS_CHECK(fabsf(cfg.min_slot_entropy - 0.05f) < 1e-6f);
    EIDOS_CHECK(cfg.wanted_seeds == NULL);
    EIDOS_CHECK(cfg.wanted_seeds_count == 0);
    EIDOS_CHECK(cfg.labeled_seeds == NULL);
    EIDOS_CHECK(cfg.labeled_seeds_count == 0);
    EIDOS_CHECK(cfg.enable_wrapper_contraction == true);
    EIDOS_CHECK(cfg.enable_dbscan_clustering == true);
    EIDOS_CHECK(cfg.enable_token_lcs == true);
    EIDOS_CHECK(cfg.enable_partial_tree_alignment == true);
    EIDOS_CHECK(cfg.enable_minhash_lsh == true);
    EIDOS_CHECK(cfg.enable_weighted_stm == true);
    EIDOS_CHECK(cfg.enable_landmark_anchoring == true);
    EIDOS_CHECK(cfg.enable_context_propagation == true);

    eidos_diag_config_t dcfg = eidos_default_diag_config();
    EIDOS_CHECK(fabsf(dcfg.min_required_fill_rate - 0.90f) < 1e-6f);
    EIDOS_CHECK(fabsf(dcfg.min_type_conformance - 0.80f) < 1e-6f);
    EIDOS_CHECK(dcfg.max_simhash_hamming == 0);
    EIDOS_CHECK(dcfg.min_record_count == 1);
    EIDOS_CHECK(fabsf(dcfg.max_cardinality_drop_ratio - 0.0f) < 1e-6f);

    eidos_distill_config_t kcfg = eidos_default_distill_config();
    EIDOS_CHECK(kcfg.top_k_containers == 3);
    EIDOS_CHECK(kcfg.max_instances_per_container == 2);
    EIDOS_CHECK(kcfg.max_text_chars == 120);
    EIDOS_CHECK(kcfg.max_output_bytes == 16384);
    EIDOS_CHECK(kcfg.ignore_hashed_classes == true);
    EIDOS_CHECK(kcfg.format == EIDOS_DISTILL_HTML);

    /* Null-safety and empty input handling for all public ABI entry points */
    EIDOS_CHECK(eidos_doc_parse_html(NULL, 0) == NULL);
    EIDOS_CHECK(eidos_doc_parse_html("", 0) == NULL);
    EIDOS_CHECK(eidos_doc_parse_html("   \t\n ", 6) == NULL);
    eidos_doc_free(NULL);

    const char *html = "<ul><li>One</li><li>Two</li></ul>";
    lq_document_t *doc = eidos_doc_parse_html(html, strlen(html));
    EIDOS_CHECK(doc != NULL);
    eidos_doc_free(doc);

    EIDOS_CHECK(eidos_fit_html(NULL, NULL, 0, NULL) == NULL);
    EIDOS_CHECK(eidos_fit_trees(NULL, 0, NULL) == NULL);
    EIDOS_CHECK(eidos_extract_html_json(NULL, html, strlen(html)) == NULL);
    EIDOS_CHECK(eidos_extract_tree_json(NULL, NULL) == NULL);
    EIDOS_CHECK(eidos_extract_html_with_diag(NULL, html, strlen(html), NULL) == NULL);
    EIDOS_CHECK(eidos_extract_tree_with_diag(NULL, NULL, NULL) == NULL);
    EIDOS_CHECK(eidos_bind_slots(NULL, "{}", 2) == NULL);
    EIDOS_CHECK(eidos_distill_html(NULL, 0, NULL) == NULL);
    EIDOS_CHECK(eidos_distill_tree(NULL, NULL) == NULL);

    char *distilled = eidos_distill_html(html, strlen(html), NULL);
    EIDOS_CHECK(distilled != NULL);
    eidos_free_string(distilled);
    EIDOS_CHECK(eidos_emit_template(NULL, EIDOS_TEMPLATE_JINJA2) == NULL);
    EIDOS_CHECK(eidos_save_rules_json(NULL) == NULL);
    EIDOS_CHECK(eidos_export_xsel2_spec(NULL) == NULL);
    EIDOS_CHECK(eidos_load_rules_json(NULL, 0) == NULL);

    eidos_free_model(NULL);
    eidos_free_string(NULL);

    /* Context lifecycle & NULL safety */
    EIDOS_CHECK(eidos_global_context() != NULL);
    eidos_context_t *ctx = eidos_context_create();
    EIDOS_CHECK(ctx != NULL);
    char *ctx_json = eidos_context_save_json(ctx);
    EIDOS_CHECK(ctx_json != NULL);
    EIDOS_CHECK(eidos_context_load_json(ctx, ctx_json, strlen(ctx_json), false));
    eidos_free_string(ctx_json);
    const char *cur[] = {"CHF"};
    EIDOS_CHECK(eidos_context_set_list(ctx, "currency_prefixes", cur, 1));
    EIDOS_CHECK(eidos_context_add_list_item(ctx, "currency_prefixes", "USD"));
    const char *tk[] = {"core_web"};
    const char *lg[] = {"en"};
    EIDOS_CHECK(eidos_context_set_list(ctx, "toolkits", tk, 1));
    EIDOS_CHECK(eidos_context_set_list(ctx, "languages", lg, 1));
    EIDOS_CHECK(eidos_context_set_float(ctx, "type_inference_min_ratio", 0.75f));
    eidos_context_reset(ctx);
    eidos_context_free(ctx);
    eidos_context_free(NULL);
    EIDOS_CHECK(eidos_context_save_json(NULL) == NULL);
    EIDOS_CHECK(!eidos_context_load_json(NULL, "{}", 2, false));

    /* Built-in pack discovery */
    const size_t tk_count = eidos_pack_toolkit_count();
    EIDOS_CHECK(tk_count >= 3);
    EIDOS_CHECK(eidos_pack_toolkit_id(0) != NULL);
    EIDOS_CHECK(eidos_pack_toolkit_id(tk_count) == NULL);

    const size_t lg_count = eidos_pack_language_count();
    EIDOS_CHECK(lg_count >= 9);
    EIDOS_CHECK(eidos_pack_language_id(0) != NULL);
    EIDOS_CHECK(eidos_pack_language_id(lg_count) == NULL);
    bool saw_es = false, saw_fr = false, saw_de = false, saw_ja = false, saw_zh = false, saw_ar = false;
    for (size_t i = 0; i < lg_count; ++i) {
        const char *id = eidos_pack_language_id(i);
        EIDOS_CHECK(id != NULL);
        if (strcmp(id, "es") == 0) saw_es = true;
        if (strcmp(id, "fr") == 0) saw_fr = true;
        if (strcmp(id, "de") == 0) saw_de = true;
        if (strcmp(id, "ja") == 0) saw_ja = true;
        if (strcmp(id, "zh") == 0) saw_zh = true;
        if (strcmp(id, "ar") == 0) saw_ar = true;
    }
    EIDOS_CHECK(saw_es && saw_fr && saw_de && saw_ja && saw_zh && saw_ar);

    /* CSS pipeline options & NULL safety */
    eidos_extract_options_t ext_opts = eidos_default_extract_options();
    EIDOS_CHECK(ext_opts.css_buffers == NULL);
    EIDOS_CHECK(ext_opts.css_buffers_count == 0);
    EIDOS_CHECK(eidos_extract_html_with_options(NULL, html, strlen(html), &ext_opts) == NULL);
    EIDOS_CHECK(eidos_extract_tree_with_options(NULL, NULL, &ext_opts) == NULL);
    EIDOS_CHECK(eidos_extract_html_with_diag_options(NULL, html, strlen(html), &ext_opts) == NULL);
    EIDOS_CHECK(eidos_extract_tree_with_diag_options(NULL, NULL, &ext_opts) == NULL);

#if defined(EIDOS_HAS_CSS_SIGNATURES) && EIDOS_HAS_CSS_SIGNATURES
    {
        eidos_css_config_t ccfg = eidos_css_default_config();
        EIDOS_CHECK(fabsf(ccfg.min_prop_jaccard - 0.75f) < 1e-6f);
        EIDOS_CHECK(ccfg.max_simhash_hamming == 14);
        EIDOS_CHECK(ccfg.include_inline_styles == true);
        EIDOS_CHECK(ccfg.resolve_local_links == false);
        EIDOS_CHECK(ccfg.base_dir == NULL);
        EIDOS_CHECK(ccfg.detect_minified == true);

        /* Null / invalid pointer guards */
        EIDOS_CHECK(eidos_css_analyze(NULL, NULL, 1, NULL, NULL, 0, NULL, NULL) == NULL);
        EIDOS_CHECK(eidos_css_analyze(NULL, NULL, 0, NULL, NULL, 1, NULL, NULL) == NULL);
        EIDOS_CHECK(eidos_css_export_json(NULL) == NULL);
        EIDOS_CHECK(eidos_css_import_json(NULL, 0) == NULL);
        EIDOS_CHECK(eidos_css_import_json("", 0) == NULL);
        EIDOS_CHECK(eidos_css_import_json("{bad", 4) == NULL);
        EIDOS_CHECK(eidos_css_match_json(NULL, NULL, 0.75f, 14) == NULL);
        eidos_css_free_string(NULL);
        eidos_css_store_free(NULL);

        /* Deterministic sorted JSON key order in eidos_css_match_json */
        const char *ref_css[] = {
            ".css-z9x1k2 { color: #111111; font-weight: bold; } "
            ".css-a9x1k2 { display: flex; gap: 8px; } "
            ".css-m9x1k2 { margin: 4px; padding: 6px; }"
        };
        const char *ref_html[] = {
            "<div class=\"css-z9x1k2\">Z</div><div class=\"css-a9x1k2\">A</div><div class=\"css-m9x1k2\">M</div>"
        };
        const size_t ref_css_len[] = { strlen(ref_css[0]) };
        const size_t ref_html_len[] = { strlen(ref_html[0]) };
        eidos_css_store_t *ref = eidos_css_analyze(
            ref_css, ref_css_len, 1, ref_html, ref_html_len, 1, NULL, &ccfg);
        EIDOS_CHECK(ref != NULL);

        const char *obs_css[] = {
            ".css-z8y2j3 { color: #111111; font-weight: bold; } "
            ".css-a8y2j3 { display: flex; gap: 8px; } "
            ".css-m8y2j3 { margin: 4px; padding: 6px; }"
        };
        const char *obs_html[] = {
            "<div class=\"css-z8y2j3\">Z</div><div class=\"css-a8y2j3\">A</div><div class=\"css-m8y2j3\">M</div>"
        };
        const size_t obs_css_len[] = { strlen(obs_css[0]) };
        const size_t obs_html_len[] = { strlen(obs_html[0]) };
        eidos_css_store_t *obs = eidos_css_analyze(
            obs_css, obs_css_len, 1, obs_html, obs_html_len, 1, NULL, &ccfg);
        EIDOS_CHECK(obs != NULL);

        char *match_json = eidos_css_match_json(obs, ref, 0.75f, 14);
        EIDOS_CHECK(match_json != NULL);
        const char *pos_a = strstr(match_json, "\"css-a8y2j3\"");
        const char *pos_m = strstr(match_json, "\"css-m8y2j3\"");
        const char *pos_z = strstr(match_json, "\"css-z8y2j3\"");
        EIDOS_CHECK(pos_a != NULL && pos_m != NULL && pos_z != NULL);
        EIDOS_CHECK(pos_a < pos_m && pos_m < pos_z);
        eidos_css_free_string(match_json);

        char *exported = eidos_css_export_json(ref);
        EIDOS_CHECK(exported != NULL);
        eidos_css_store_t *imported = eidos_css_import_json(exported, strlen(exported));
        EIDOS_CHECK(imported != NULL);
        eidos_css_store_free(imported);
        eidos_css_free_string(exported);
        eidos_css_store_free(obs);
        eidos_css_store_free(ref);
    }
#endif

    {
        eidos_config_t def_cfg = eidos_default_config();
        EIDOS_CHECK(def_cfg.enable_robust_locators == false);
        EIDOS_CHECK(def_cfg.enable_bipartite_slot_matching == false);
        EIDOS_CHECK(def_cfg.enable_sais_suffix_array == false);
        EIDOS_CHECK(def_cfg.enable_hdbscan_clustering == false);
        EIDOS_CHECK(def_cfg.enable_multipage_exalg_trinity == false);
        EIDOS_CHECK(def_cfg.enable_cetd_boilerplate_removal == false);

        eidos_extract_options_t def_ext = eidos_default_extract_options();
        EIDOS_CHECK(def_ext.enable_bipartite_slot_matching == false);

        eidos_distill_config_t def_dist = eidos_default_distill_config();
        EIDOS_CHECK(def_dist.enable_cetd_boilerplate_removal == false);

        eidos_selector_options_t sel_opts = eidos_default_selector_options();
        EIDOS_CHECK(sel_opts.format == EIDOS_SELECTOR_JSON);
        EIDOS_CHECK(sel_opts.include_xpath == false);
        EIDOS_CHECK(eidos_export_selectors(NULL, NULL) == NULL);
        EIDOS_CHECK(eidos_export_selectors(NULL, &sel_opts) == NULL);
    }

    return 0;
}
