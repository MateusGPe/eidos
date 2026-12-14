#include <catch2/catch_test_macros.hpp>

#include "eidos.h"
#include <jsoncons/json.hpp>

#include <string>

TEST_CASE("save_rules_json and load_rules_json round-trip yields identical extraction output", "[rule_compiler]") {
    const std::string train_html =
        "<section class=\"products\">"
        "  <article class=\"card\">"
        "    <h2 class=\"title\">Keyboard</h2>"
        "    <ul class=\"tags\"><li>Mechanical</li><li>RGB</li></ul>"
        "    <span class=\"price\">$99.00</span>"
        "    <a class=\"buy\" href=\"/p/1\">Add to Cart</a>"
        "  </article>"
        "  <article class=\"card featured\">"
        "    <h2 class=\"title\">Mouse</h2>"
        "    <span class=\"badge\">Sale</span>"
        "    <ul class=\"tags\"><li>Wireless</li></ul>"
        "    <span class=\"price\">$49.00</span>"
        "    <a class=\"buy\" href=\"/p/2\">Add to Cart</a>"
        "  </article>"
        "</section>";

    const char *docs[] = {train_html.data()};
    const size_t lens[] = {train_html.size()};
    const eidos_config_t cfg = eidos_default_config();

    eidos_model_t *orig = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(orig != nullptr);

    char *rules_c = eidos_save_rules_json(orig);
    REQUIRE(rules_c != nullptr);
    const std::string rules_json(rules_c);
    eidos_free_string(rules_c);

    const auto parsed_rules = jsoncons::json::parse(rules_json);
    REQUIRE(parsed_rules["version"].as<int>() == 1);
    REQUIRE(parsed_rules.contains("container"));
    REQUIRE(parsed_rules.contains("record_schema"));
    REQUIRE(parsed_rules.contains("slots"));

    eidos_model_t *loaded = eidos_load_rules_json(rules_json.data(), rules_json.size());
    REQUIRE(loaded != nullptr);

    const std::string test_html =
        "<section class=\"products\">"
        "  <article class=\"card featured\">"
        "    <h2 class=\"title\">Dock</h2>"
        "    <span class=\"badge\">Sale</span>"
        "    <ul class=\"tags\"><li>USB-C</li><li>PD</li></ul>"
        "    <span class=\"price\">$129.00</span>"
        "    <a class=\"buy\" href=\"/p/9\">Add to Cart</a>"
        "  </article>"
        "</section>";

    char *orig_out = eidos_extract_html_json(orig, test_html.data(), test_html.size());
    char *load_out = eidos_extract_html_json(loaded, test_html.data(), test_html.size());
    REQUIRE(orig_out != nullptr);
    REQUIRE(load_out != nullptr);
    REQUIRE(std::string(orig_out) == std::string(load_out));

    eidos_free_string(orig_out);
    eidos_free_string(load_out);
    eidos_free_model(orig);
    eidos_free_model(loaded);
}

TEST_CASE("load_rules_json rejects malformed, wrong-version, and inconsistent inputs", "[rule_compiler]") {
    REQUIRE(eidos_load_rules_json(nullptr, 0) == nullptr);
    REQUIRE(eidos_load_rules_json("", 0) == nullptr);

    const std::string bad_json = "{not valid json";
    REQUIRE(eidos_load_rules_json(bad_json.data(), bad_json.size()) == nullptr);

    const std::string empty_obj = "{}";
    REQUIRE(eidos_load_rules_json(empty_obj.data(), empty_obj.size()) == nullptr);

    const std::string bad_ver = R"({"version":999,"stride":1,"is_doc_root_fallback":false,"container":{},"record_schema":{},"slots":[]})";
    REQUIRE(eidos_load_rules_json(bad_ver.data(), bad_ver.size()) == nullptr);

    const std::string bad_slot_ref = R"({
        "version": 1,
        "stride": 1,
        "is_doc_root_fallback": false,
        "container": {"tag_name": "ul"},
        "record_schema": {"tag_name": "li", "text_slot_id": 5},
        "slots": []
    })";
    REQUIRE(eidos_load_rules_json(bad_slot_ref.data(), bad_slot_ref.size()) == nullptr);
}

TEST_CASE("export_xsel2_spec generates valid runnable xsel2 DSL", "[rule_compiler]") {
    const std::string train_html =
        "<section class=\"products\">"
        "  <article class=\"card\">"
        "    <h2 class=\"title\">Keyboard</h2>"
        "    <ul class=\"tags\"><li>Mechanical</li><li>RGB</li></ul>"
        "    <span class=\"price\">$99.00</span>"
        "    <a class=\"buy\" href=\"/p/1\">Add to Cart</a>"
        "  </article>"
        "  <article class=\"card featured\">"
        "    <h2 class=\"title\">Mouse</h2>"
        "    <ul class=\"tags\"><li>Wireless</li></ul>"
        "    <span class=\"price\">$49.00</span>"
        "    <a class=\"buy\" href=\"/p/2\">Add to Cart</a>"
        "  </article>"
        "</section>";

    const char *docs[] = {train_html.data()};
    const size_t lens[] = {train_html.size()};
    const eidos_config_t cfg = eidos_default_config();

    eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(model != nullptr);

    char *dsl_c = eidos_export_xsel2_spec(model);
    REQUIRE(dsl_c != nullptr);
    const std::string dsl(dsl_c);
    eidos_free_string(dsl_c);

    REQUIRE(dsl.find("eidos_scraper = Scraper()") != std::string::npos);
    REQUIRE(dsl.find("$(\"section.products > article.card\", \"records\")") != std::string::npos);
    REQUIRE(dsl.find("find(\"h2.title\", Value.Text) | squish -> \"title\"") != std::string::npos);
    REQUIRE(dsl.find("find(\"span.price\", Value.Text) | squish -> \"price\"") != std::string::npos);
    REQUIRE(dsl.find("find(\"a.buy\", Value.Attribute, \"href\") -> \"buy_href\"") != std::string::npos);
    REQUIRE(dsl.find("find_all(\"ul.tags > li\", Value.Text) | squish -> \"tags\"") != std::string::npos);
    REQUIRE(dsl.find("classes() -> \"card_classes\"") != std::string::npos);

    eidos_free_model(model);
}
