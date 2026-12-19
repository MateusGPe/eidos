#include <catch2/catch_test_macros.hpp>

#include "context/runtime_context.hpp"
#include "eidos.h"
#include "eidos_css.h"

#include <cstring>
#include <string>

using namespace eidos;

TEST_CASE("QA runtime_context_json: type errors and malformed JSON payloads",
          "[qa][context][json]") {
    RuntimeContext ctx;

    // Wrong container/element types must fail explicitly (return false)
    const char *bad_payloads[] = {
        R"({"toolkits": "tailwind"})",
        R"({"toolkits": [123]})",
        R"({"tag_slot_names": []})",
        R"({"tag_slot_names": {"a": 42}})",
        R"({"type_pattern_regexes": "bad"})",
        R"({"type_pattern_regexes": {"email": "not_an_array"}})",
        R"({"type_pattern_regexes": {"email": [1]}})",
        R"({"bad json)",
        R"(12345)",
    };

    for (const char *payload : bad_payloads) {
        CAPTURE(payload);
        CHECK_FALSE(ctx.load_json(payload, false));
    }

    // Wrong scalar types are ignored gracefully without crashing or corrupting valid fields
    const char *wrong_scalars = R"({
        "locale": 123,
        "decimal_separator": true,
        "thousands_separator": [],
        "default_phone_country": {},
        "default_slot_name": 456,
        "type_inference_min_ratio": "bad",
        "css_obfuscation_threshold": "bad",
        "css_min_hash_length": "bad",
        "css_max_utility_length": "bad"
    })";
    CHECK(ctx.load_json(wrong_scalars, true));

    // C ABI null / global guard paths
    eidos_context_free(nullptr);
    eidos_context_free(eidos_global_context());
    eidos_context_reset(nullptr);
    CHECK_FALSE(eidos_context_set_list(nullptr, "ignored_tags", nullptr, 0));
    CHECK_FALSE(eidos_context_load_json(nullptr, "{}", 2, false));

    eidos_context_t *cctx = eidos_context_create();
    REQUIRE(cctx != nullptr);
    CHECK_FALSE(eidos_context_load_json(cctx, nullptr, 0, false));
    CHECK_FALSE(eidos_context_load_json(cctx, "{}", 0, false));
    const char *item = "div";
    CHECK_FALSE(eidos_context_set_list(cctx, nullptr, &item, 1));
    CHECK_FALSE(eidos_context_set_list(cctx, "ignored_tags", nullptr, 2));
    eidos_context_free(cctx);
}

TEST_CASE("QA eidos_doc_api & eidos_distill_api: null, invalid, and default-config paths",
          "[qa][api][distill]") {
    // Doc API invalid / empty inputs
    CHECK(eidos_doc_parse_html(nullptr, 0) == nullptr);
    eidos_doc_free(nullptr);

    const char *valid_html = "<ul><li class='a'>1</li><li class='a'>2</li><li class='a'>3</li></ul>";
    lq_document_t *doc = eidos_doc_parse_html(valid_html, std::strlen(valid_html));
    REQUIRE(doc != nullptr);

    // Distill with nullptr config uses defaults
    char *distilled = eidos_distill_tree(doc, nullptr);
    REQUIRE(distilled != nullptr);
    CHECK(std::strlen(distilled) > 0);
    eidos_free_string(distilled);

    // Distill HTML with nullptr config
    char *distilled_html = eidos_distill_html(valid_html, std::strlen(valid_html), nullptr);
    REQUIRE(distilled_html != nullptr);
    CHECK(std::strlen(distilled_html) > 0);
    eidos_free_string(distilled_html);

    // Distill with CSS store attached
    const char *css_buf = ".a { color: red; }";
    const size_t css_len = std::strlen(css_buf);
    const size_t html_len = std::strlen(valid_html);
    eidos_css_config_t ccfg = eidos_css_default_config();
    eidos_css_store_t *store =
        eidos_css_analyze(&css_buf, &css_len, 1, &valid_html, &html_len, 1, nullptr, &ccfg);
    REQUIRE(store != nullptr);

    eidos_distill_config_t cfg = eidos_default_distill_config();
    cfg.css_store = store;
    char *d_css = eidos_distill_tree(doc, &cfg);
    REQUIRE(d_css != nullptr);
    eidos_free_string(d_css);

    // Invalid doc / html
    CHECK(eidos_distill_tree(nullptr, &cfg) == nullptr);
    CHECK(eidos_distill_html(nullptr, 0, &cfg) == nullptr);

    eidos_css_store_free(store);
    eidos_doc_free(doc);
}

TEST_CASE("QA eidos_model_api: fit_trees with CSS store, null docs, and eval edge cases",
          "[qa][api][model]") {
    const char *p1 = "<html><body><ul id='items'>"
                     "<li class='p'><span>Alpha</span><b>10</b></li>"
                     "<li class='p'><span>Beta</span><b>20</b></li>"
                     "<li class='p'><span>Gamma</span><b>30</b></li>"
                     "</ul></body></html>";
    const char *p2 = "<html><body><ul id='items'>"
                     "<li class='p'><span>Delta</span><b>40</b></li>"
                     "<li class='p'><span>Epsilon</span><b>50</b></li>"
                     "<li class='p'><span>Zeta</span><b>60</b></li>"
                     "</ul></body></html>";

    lq_document_t *d1 = eidos_doc_parse_html(p1, std::strlen(p1));
    lq_document_t *d2 = eidos_doc_parse_html(p2, std::strlen(p2));
    REQUIRE(d1 != nullptr);
    REQUIRE(d2 != nullptr);

    // Fit with nullptr / 0 count
    eidos_config_t cfg = eidos_default_config();
    CHECK(eidos_fit_trees(nullptr, 0, &cfg) == nullptr);

    // Fit with mixed nullptr doc + CSS store
    const char *css_buf = ".p { color: red; }";
    const size_t css_len = std::strlen(css_buf);
    const size_t p1_len = std::strlen(p1);
    eidos_css_config_t ccfg = eidos_css_default_config();
    eidos_css_store_t *store =
        eidos_css_analyze(&css_buf, &css_len, 1, &p1, &p1_len, 1, nullptr, &ccfg);
    REQUIRE(store != nullptr);

    cfg.css_store = store;
    const lq_document_t *docs[3] = {d1, nullptr, d2};
    eidos_model_t *model = eidos_fit_trees(docs, 3, &cfg);
    REQUIRE(model != nullptr);

    // Eval edge cases: null model, null html, zero len
    CHECK(eidos_extract_html_json(nullptr, p1, std::strlen(p1)) == nullptr);
    CHECK(eidos_extract_html_json(model, nullptr, 0) == nullptr);
    CHECK(eidos_extract_html_json(model, p1, 0) == nullptr);

    char *out = eidos_extract_html_json(model, p1, std::strlen(p1));
    REQUIRE(out != nullptr);
    CHECK(std::strstr(out, "Alpha") != nullptr);
    eidos_free_string(out);

    eidos_free_model(model);
    eidos_css_store_free(store);
    eidos_doc_free(d1);
    eidos_doc_free(d2);
}

TEST_CASE("QA fit_orchestrator & fit_full_page: CETD, seeds, modal filtering, region fallback",
          "[qa][api][fit]") {
    const char *page1 =
        "<html><body>"
        "<div class='cookie-modal' aria-modal='true'><p>Accept</p><p>Accept</p><p>Accept</p></div>"
        "<div role='dialog'><p>Dialog 1</p><p>Dialog 2</p><p>Dialog 3</p></div>"
        "<div hidden><p>Hidden 1</p><p>Hidden 2</p><p>Hidden 3</p></div>"
        "<div style='DISPLAY: NONE'><p>None 1</p><p>None 2</p><p>None 3</p></div>"
        "<div class='toast'><p>Toast 1</p><p>Toast 2</p><p>Toast 3</p></div>"
        "<div class='snackbar'><p>Snack 1</p><p>Snack 2</p><p>Snack 3</p></div>"
        "<section>"
        "  <div><span>A1</span><b>10</b></div>"
        "  <div><span>A2</span><b>20</b></div>"
        "  <div><span>A3</span><b>30</b></div>"
        "</section>"
        "<div>"
        "  <p><a>Link 1</a><em>x</em></p>"
        "  <p><a>Link 2</a><em>y</em></p>"
        "  <p><a>Link 3</a><em>z</em></p>"
        "</div>"
        "</body></html>";

    const char *page2 =
        "<html><body>"
        "<section>"
        "  <div><span>B1</span><b>40</b></div>"
        "  <div><span>B2</span><b>50</b></div>"
        "  <div><span>B3</span><b>60</b></div>"
        "</section>"
        "</body></html>";

    lq_document_t *d1 = eidos_doc_parse_html(page1, std::strlen(page1));
    lq_document_t *d2 = eidos_doc_parse_html(page2, std::strlen(page2));
    REQUIRE(d1 != nullptr);
    REQUIRE(d2 != nullptr);

    // 1. CETD boilerplate removal + wanted_seeds + labeled_seeds (with nullptr elements)
    eidos_config_t cfg = eidos_default_config();
    cfg.enable_cetd_boilerplate_removal = true;
    cfg.top_k_regions = 3;
    const char *wanted[] = {"A1", nullptr, "B1"};
    cfg.wanted_seeds = wanted;
    cfg.wanted_seeds_count = 3;

    const char *lbl_vals[] = {"A1", nullptr};
    eidos_labeled_seed_t lseeds[2]{};
    lseeds[0].slot_name = "title";
    lseeds[0].values = lbl_vals;
    lseeds[0].values_count = 2;
    lseeds[1].slot_name = "empty";
    lseeds[1].values = nullptr;
    lseeds[1].values_count = 0;
    cfg.labeled_seeds = lseeds;
    cfg.labeled_seeds_count = 2;

    const lq_document_t *docs[2] = {d1, d2};
    eidos_model_t *m = eidos_fit_trees(docs, 2, &cfg);
    REQUIRE(m != nullptr);

    char *rules = eidos_save_rules_json(m);
    REQUIRE(rules != nullptr);
    CHECK(std::strlen(rules) > 10);
    eidos_free_string(rules);
    eidos_free_model(m);

    // 2. Multi-page EXALG/Trinity in PAGE mode
    eidos_config_t pcfg = eidos_default_config();
    pcfg.fit_mode = EIDOS_FIT_MODE_PAGE;
    pcfg.enable_multipage_exalg_trinity = true;
    eidos_model_t *pm = eidos_fit_trees(docs, 2, &pcfg);
    if (pm != nullptr) {
        eidos_free_model(pm);
    }

    eidos_doc_free(d1);
    eidos_doc_free(d2);
}
