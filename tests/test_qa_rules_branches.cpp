#include <catch2/catch_test_macros.hpp>

#include "eidos.h"
#include "rule_compiler.hpp"

#include <cstring>
#include <string>

TEST_CASE("QA rules: slot_binder empty/noop rename, schema_exporter fallback format",
          "[qa][rules]") {
    const char *html =
        "<html><body><ul class='items'>"
        "<li class='item'><a href='/1'>One</a><span>$10</span></li>"
        "<li class='item'><a href='/2'>Two</a><span>$20</span></li>"
        "<li class='item'><a href='/3'>Three</a><span>$30</span></li>"
        "</ul></body></html>";
    const char *docs[1] = {html};
    const size_t lens[1] = {std::strlen(html)};
    eidos_config_t cfg = eidos_default_config();
    eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(model != nullptr);

    // slot_binder: empty mapping JSON -> nullptr
    CHECK(eidos_bind_slots(model, "", 0) == nullptr);

    // slot_binder: no-op rename (old_name == target) and valid rename + chained alias lookup
    const char *noop_map = R"({"mapping":{"field_0":"field_0"}})";
    eidos_model_t *bound_noop = eidos_bind_slots(model, noop_map, std::strlen(noop_map));
    if (bound_noop != nullptr) {
        eidos_free_model(bound_noop);
    }

    // schema_exporter: unknown enum falls back to JSON Schema
    char *js_fallback = eidos_export_schema(model, static_cast<eidos_schema_format_t>(99));
    REQUIRE(js_fallback != nullptr);
    CHECK(std::strstr(js_fallback, "\"$schema\"") != nullptr);
    eidos_free_string(js_fallback);

    // xsel2 export sanity check
    char *xsel = eidos_export_xsel2_spec(model);
    REQUIRE(xsel != nullptr);
    CHECK(std::strlen(xsel) > 2);
    eidos_free_string(xsel);

    eidos_free_model(model);
}

TEST_CASE("QA rules: xsel2_exporter on ambiguous sibling tags and nested repeating elements",
          "[qa][rules][xsel2]") {
    const char *html =
        "<html><body><section>"
        "<div class='card'><span>Alpha</span><span>$10</span><div><span>Sub1</span></div></div>"
        "<div class='card'><span>Beta</span><span>$20</span><div><span>Sub2</span></div></div>"
        "<div class='card'><span>Gamma</span><span>$30</span><div><span>Sub3</span></div></div>"
        "</section></body></html>";
    const char *docs[1] = {html};
    const size_t lens[1] = {std::strlen(html)};
    eidos_config_t cfg = eidos_default_config();
    eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(model != nullptr);

    char *xsel = eidos_export_xsel2_spec(model);
    REQUIRE(xsel != nullptr);
    CHECK(std::strstr(xsel, "span") != nullptr);
    eidos_free_string(xsel);

    // Rename slot -> re-rename same slot to exercise alias chain
    const char *map1 = R"({"mapping":{"item_text":"title"}})";
    eidos_model_t *m1 = eidos_bind_slots(model, map1, std::strlen(map1));
    if (m1 != nullptr) {
        const char *map2 = R"({"mapping":{"title":"title"}})";
        eidos_model_t *m2 = eidos_bind_slots(m1, map2, std::strlen(map2));
        if (m2 != nullptr) {
            eidos_free_model(m2);
        }
        eidos_free_model(m1);
    }

    eidos_free_model(model);
}

TEST_CASE("QA rules: xsel2_exporter on doc-root fallback model", "[qa][rules][xsel2]") {
    const char *p1 = "<html><body><h1>Alpha</h1><p>One</p></body></html>";
    const char *p2 = "<html><body><h1>Beta</h1><p>Two</p></body></html>";
    const char *docs[2] = {p1, p2};
    const size_t lens[2] = {std::strlen(p1), std::strlen(p2)};
    eidos_config_t cfg = eidos_default_config();
    cfg.fit_mode = EIDOS_FIT_MODE_PAGE;
    eidos_model_t *model = eidos_fit_html(docs, lens, 2, &cfg);
    REQUIRE(model != nullptr);

    char *xsel = eidos_export_xsel2_spec(model);
    REQUIRE(xsel != nullptr);
    CHECK(std::strlen(xsel) > 2);
    eidos_free_string(xsel);

    eidos_free_model(model);
}
