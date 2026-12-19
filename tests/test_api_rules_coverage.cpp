#include <catch2/catch_test_macros.hpp>

#include "eidos.h"
#include "eidos_css.h"

#include <cstring>
#include <string>
#include <vector>

TEST_CASE("API & Rules coverage: C ABI error boundaries & corrupt rules.json",
          "[api][rules][coverage]") {
    // Null destroy calls must be safe no-ops
    eidos_free_model(nullptr);
    eidos_free_string(nullptr);
    eidos_css_store_free(nullptr);
    eidos_css_free_string(nullptr);

    // Null/empty inputs to model load/fit/extract
    CHECK(eidos_load_rules_json(nullptr, 0) == nullptr);
    CHECK(eidos_load_rules_json("", 0) == nullptr);
    CHECK(eidos_load_rules_json("{truncated", 10) == nullptr);
    CHECK(eidos_load_rules_json("[]", 2) == nullptr);

    const char *empty_arr[1] = {""};
    const size_t empty_len[1] = {0};
    CHECK(eidos_fit_html(nullptr, nullptr, 0, nullptr) == nullptr);
    CHECK(eidos_fit_html(empty_arr, empty_len, 1, nullptr) == nullptr);

    CHECK(eidos_extract_html_json(nullptr, "<html></html>", 13) == nullptr);
    CHECK(eidos_inspect_html(nullptr, nullptr, 0, nullptr) == nullptr);
}

TEST_CASE("API & Rules coverage: fit_full_page with chrome/toast/id-anchored regions",
          "[api][fit_full_page][coverage]") {
    const std::string html =
        "<html><body>"
        "<script>var x = 1;</script>"
        "<div class=\"toast-banner\">Cookie notice</div>"
        "<div class=\"snackbar\">Saved!</div>"
        "<div class=\"modal-overlay\" aria-modal=\"true\">Modal</div>"
        "<div role=\"dialog\">Dialog</div>"
        "<div hidden>Hidden</div>"
        "<div style=\"display: none\">Invisible</div>"
        "<div id=\"catalog-grid\" class=\"products\">"
        "<div class=\"card\"><h2 class=\"title\">Alpha</h2><span class=\"price\">$10</span></div>"
        "<div class=\"card\"><h2 class=\"title\">Beta</h2><span class=\"price\">$20</span></div>"
        "<div class=\"card\"><h2 class=\"title\">Gamma</h2><span class=\"price\">$30</span></div>"
        "</div>"
        "</body></html>";

    const char *docs[1] = {html.c_str()};
    const size_t lens[1] = {html.size()};
    eidos_model_t *m = eidos_fit_html(docs, lens, 1, nullptr);
    REQUIRE(m != nullptr);

    char *extracted = eidos_extract_html_json(m, html.c_str(), html.size());
    REQUIRE(extracted != nullptr);
    const std::string json(extracted);
    CHECK(json.find("Alpha") != std::string::npos);
    CHECK(json.find("Beta") != std::string::npos);
    CHECK(json.find("Gamma") != std::string::npos);
    eidos_free_string(extracted);

    // Zero-record extraction on empty HTML must return valid JSON without crashing
    char *empty_out = eidos_extract_html_json(m, "<html><body></body></html>", 26);
    REQUIRE(empty_out != nullptr);
    CHECK(std::strlen(empty_out) >= 2);
    eidos_free_string(empty_out);

    eidos_free_model(m);
}

TEST_CASE("API & Rules coverage: CSS canonicalize with base_dir & ref_store",
          "[api][css][coverage]") {
    const std::string html =
        "<html><head><style>.a1b2c3 { color: red; font-size: 14px; display: block; }</style></head>"
        "<body><ul class=\"list\">"
        "<li class=\"a1b2c3\"><span class=\"t\">One</span></li>"
        "<li class=\"a1b2c3\"><span class=\"t\">Two</span></li>"
        "<li class=\"a1b2c3\"><span class=\"t\">Three</span></li>"
        "</ul></body></html>";

    eidos_css_config_t cfg = eidos_css_default_config();
    cfg.base_dir = "/tmp";
    cfg.include_inline_styles = 1;
    cfg.resolve_local_links = 0;

    const char *docs[1] = {html.c_str()};
    const size_t lens[1] = {html.size()};
    eidos_css_store_t *store = eidos_css_analyze(docs, lens, 1, nullptr, nullptr, 0, nullptr, &cfg);
    REQUIRE(store != nullptr);

    char *exported = eidos_css_export_json(store);
    REQUIRE(exported != nullptr);
    eidos_css_store_t *reloaded = eidos_css_import_json(exported, std::strlen(exported));
    REQUIRE(reloaded != nullptr);

    char *matched = eidos_css_match_json(store, reloaded, cfg.min_prop_jaccard, cfg.max_simhash_hamming);
    REQUIRE(matched != nullptr);
    CHECK(std::strlen(matched) >= 2);
    eidos_css_free_string(matched);

    // Adversarial import JSON
    CHECK(eidos_css_import_json(nullptr, 0) == nullptr);
    CHECK(eidos_css_import_json("{bad", 4) == nullptr);
    CHECK(eidos_css_match_json(nullptr, reloaded, 0.75f, 16) == nullptr);

    eidos_css_store_free(reloaded);
    eidos_css_free_string(exported);
    eidos_css_store_free(store);
}
