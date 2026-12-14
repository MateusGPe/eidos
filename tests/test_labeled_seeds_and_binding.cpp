#include <catch2/catch_test_macros.hpp>

#include "eidos.h"
#include "rule_compiler.hpp"
#include <jsoncons/json.hpp>

#include <string>

TEST_CASE("labeled_seeds disambiguate nav vs catalog and bind semantic slot names", "[labeled_seeds]") {
    const std::string html =
        "<html><body>"
        "<nav class=\"sidebar\"><ul>"
        "  <li><a href=\"/home\">Home</a></li>"
        "  <li><a href=\"/about\">About</a></li>"
        "  <li><a href=\"/blog\">Blog</a></li>"
        "  <li><a href=\"/faq\">FAQ</a></li>"
        "</ul></nav>"
        "<main><div class=\"catalog\">"
        "  <div class=\"box\"><span>Widget Alpha</span><b>$19.99</b><a href=\"/w/1\">Buy</a></div>"
        "  <div class=\"box\"><span>Widget Beta</span><b>$29.99</b><a href=\"/w/2\">Buy</a></div>"
        "</div></main>"
        "</body></html>";

    const char *title_vals[] = {"Widget Alpha", "Widget Beta"};
    const char *price_vals[] = {"$19.99", "$29.99"};
    const eidos_labeled_seed_t lseeds[] = {
        {"product_title", title_vals, 2},
        {"unit_price", price_vals, 2},
    };

    eidos_config_t cfg = eidos_default_config();
    cfg.labeled_seeds = lseeds;
    cfg.labeled_seeds_count = 2;

    const char *docs[] = {html.data()};
    const size_t lens[] = {html.size()};
    eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(model != nullptr);

    char *json_c = eidos_extract_html_json(model, html.data(), html.size());
    REQUIRE(json_c != nullptr);
    const auto extracted = jsoncons::json::parse(json_c);
    eidos_free_string(json_c);

    REQUIRE(extracted["records"].size() == 2);
    REQUIRE(extracted["records"][0]["product_title"].as<std::string>() == "Widget Alpha");
    REQUIRE(extracted["records"][0]["unit_price"].as<std::string>() == "$19.99");
    REQUIRE(extracted["records"][1]["product_title"].as<std::string>() == "Widget Beta");
    REQUIRE(extracted["records"][1]["unit_price"].as<std::string>() == "$29.99");

    // Template and xsel2 export reflect bound slot names
    char *tmpl_c = eidos_emit_template(model, EIDOS_TEMPLATE_JINJA2);
    REQUIRE(tmpl_c != nullptr);
    const std::string tmpl(tmpl_c);
    eidos_free_string(tmpl_c);
    REQUIRE(tmpl.find("item.product_title") != std::string::npos);
    REQUIRE(tmpl.find("item.unit_price") != std::string::npos);

    char *dsl_c = eidos_export_xsel2_spec(model);
    REQUIRE(dsl_c != nullptr);
    const std::string dsl(dsl_c);
    eidos_free_string(dsl_c);
    REQUIRE(dsl.find("\"product_title\"") != std::string::npos);
    REQUIRE(dsl.find("\"unit_price\"") != std::string::npos);

    // rules.json records slot_aliases
    char *rules_c = eidos_save_rules_json(model);
    REQUIRE(rules_c != nullptr);
    const auto rules_j = jsoncons::json::parse(rules_c);
    eidos_free_string(rules_c);
    REQUIRE(rules_j["metadata"].contains("slot_aliases"));

    eidos_free_model(model);
}

TEST_CASE("eidos_bind_slots returns immutable clone, chains parent_version, and rejects invalid mappings", "[bind_slots]") {
    const std::string html =
        "<section class=\"products\">"
        "  <article class=\"card\">"
        "    <h2 class=\"title\">Keyboard</h2>"
        "    <span class=\"badge\">Sale</span>"
        "    <span class=\"price\">$99.00</span>"
        "  </article>"
        "  <article class=\"card\">"
        "    <h2 class=\"title\">Mouse</h2>"
        "    <span class=\"price\">$49.00</span>"
        "  </article>"
        "</section>";

    const char *docs[] = {html.data()};
    const size_t lens[] = {html.size()};
    const eidos_config_t cfg = eidos_default_config();
    eidos_model_t *orig = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(orig != nullptr);

    const std::string orig_version = orig->compiled->metadata.version_hash;

    // Invalid inputs return nullptr and leave orig untouched
    REQUIRE(eidos_bind_slots(nullptr, "{}", 2) == nullptr);
    REQUIRE(eidos_bind_slots(orig, nullptr, 0) == nullptr);
    REQUIRE(eidos_bind_slots(orig, "{bad", 4) == nullptr);
    REQUIRE(eidos_bind_slots(orig, "[]", 2) == nullptr);

    const std::string unknown_slot = R"({"rename":{"nonexistent_slot":"foo"}})";
    REQUIRE(eidos_bind_slots(orig, unknown_slot.data(), unknown_slot.size()) == nullptr);

    const std::string empty_target = R"({"rename":{"title":""}})";
    REQUIRE(eidos_bind_slots(orig, empty_target.data(), empty_target.size()) == nullptr);

    const std::string collision = R"({"rename":{"title":"price"}})";
    REQUIRE(eidos_bind_slots(orig, collision.data(), collision.size()) == nullptr);

    // Valid binding produces an immutable clone
    const std::string mapping = R"({
        "rename": {"title": "product_name", "price": "sale_price"},
        "required": ["product_name", "sale_price"],
        "optional": ["badge"]
    })";
    eidos_model_t *bound = eidos_bind_slots(orig, mapping.data(), mapping.size());
    REQUIRE(bound != nullptr);

    // Original model is completely unchanged
    REQUIRE(orig->compiled->metadata.version_hash == orig_version);
    char *orig_out_c = eidos_extract_html_json(orig, html.data(), html.size());
    const auto orig_out = jsoncons::json::parse(orig_out_c);
    eidos_free_string(orig_out_c);
    REQUIRE(orig_out["records"][0].contains("title"));
    REQUIRE(orig_out["records"][0].contains("price"));

    // Bound model has new names, required flags, and chained version
    REQUIRE(bound->compiled->metadata.parent_version == orig_version);
    REQUIRE(bound->compiled->metadata.version_hash != orig_version);

    char *bound_out_c = eidos_extract_html_json(bound, html.data(), html.size());
    const auto bound_out = jsoncons::json::parse(bound_out_c);
    eidos_free_string(bound_out_c);
    REQUIRE(bound_out["records"][0]["product_name"].as<std::string>() == "Keyboard");
    REQUIRE(bound_out["records"][0]["sale_price"].as<std::string>() == "$99.00");

    bool found_pname = false;
    bool found_badge = false;
    for (const auto &sm : bound->compiled->slots) {
        if (sm.name == "product_name") {
            REQUIRE(sm.required);
            found_pname = true;
        }
        if (sm.name == "badge") {
            REQUIRE_FALSE(sm.required);
            found_badge = true;
        }
    }
    REQUIRE(found_pname);
    REQUIRE(found_badge);

    eidos_free_model(orig);
    eidos_free_model(bound);
}
