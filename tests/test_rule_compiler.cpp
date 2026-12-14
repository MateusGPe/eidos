#include <catch2/catch_test_macros.hpp>

#include "eidos.h"
#include "rule_compiler.hpp"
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

TEST_CASE("rules.json supports legacy v1 loading and round-trips baseline, metadata, and required flags", "[rule_compiler]") {
    // 1. Legacy v1 JSON without baseline, metadata, or required loads cleanly
    const std::string legacy_v1 = R"({
        "version": 1,
        "similarity_threshold": 0.65,
        "simhash_max_hamming": 12,
        "ignore_hashed_classes": true,
        "min_slot_entropy": 0.05,
        "stride": 1,
        "is_doc_root_fallback": false,
        "container": {"tag_name": "ul", "static_classes": [], "static_attrs": [], "anchor_path": []},
        "record_schema": {"tag_name": "li", "text_slot_id": 0},
        "slots": [{"slot_id": 0, "name": "item", "coverage": 1.0, "shannon_entropy": 1.0, "inferred_type": 0}]
    })";
    auto legacy_model = eidos::load_rules_json(legacy_v1);
    REQUIRE(legacy_model != nullptr);
    REQUIRE_FALSE(legacy_model->baseline.has_baseline);
    REQUIRE(legacy_model->slots.size() == 1);
    REQUIRE_FALSE(legacy_model->slots[0].required);
    REQUIRE(legacy_model->metadata.version_hash.size() == 16);
    REQUIRE(legacy_model->metadata.parent_version.empty());

    // 2. Fitted model populates baseline and deterministic version_hash
    const std::string html =
        "<ul class=\"list\"><li>Alpha</li><li>Beta</li><li>Gamma</li></ul>";
    const char *docs[] = {html.data()};
    const size_t lens[] = {html.size()};
    const eidos_config_t cfg = eidos_default_config();

    eidos_model_t *fitted_a = eidos_fit_html(docs, lens, 1, &cfg);
    eidos_model_t *fitted_b = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(fitted_a != nullptr);
    REQUIRE(fitted_b != nullptr);
    REQUIRE(fitted_a->compiled->baseline.has_baseline);
    REQUIRE(fitted_a->compiled->baseline.train_doc_count == 1);
    REQUIRE(fitted_a->compiled->baseline.train_record_count_min == 3);
    REQUIRE(fitted_a->compiled->baseline.train_record_count_max == 3);
    REQUIRE(fitted_a->compiled->baseline.train_record_count_total == 3);
    REQUIRE(fitted_a->compiled->baseline.centroid_simhash != 0);
    REQUIRE(fitted_a->compiled->metadata.version_hash.size() == 16);
    REQUIRE(fitted_a->compiled->metadata.version_hash == fitted_b->compiled->metadata.version_hash);

    // 3. Modifying slot required flag or name changes version_hash
    auto modified = std::make_unique<eidos::CompiledModel>(*fitted_a->compiled);
    modified->slots[0].required = true;
    modified->metadata.parent_version = fitted_a->compiled->metadata.version_hash;
    modified->metadata.slot_aliases.emplace_back(modified->slots[0].name, "label");
    modified->slots[0].name = "label";
    modified->metadata.version_hash = eidos::compute_model_version_hash(*modified);
    REQUIRE(modified->metadata.version_hash != fitted_a->compiled->metadata.version_hash);

    // 4. Round-trip preserves baseline, metadata, slot_aliases, and required
    const std::string saved = eidos::save_rules_json(*modified);
    const auto saved_j = jsoncons::json::parse(saved);
    REQUIRE(saved_j["version"].as<int>() == 1);
    REQUIRE(saved_j["baseline"]["centroid_simhash"].is_string());
    REQUIRE(saved_j["metadata"]["version_hash"].as<std::string>() == modified->metadata.version_hash);
    REQUIRE(saved_j["metadata"]["parent_version"].as<std::string>() == modified->metadata.parent_version);

    auto reloaded = eidos::load_rules_json(saved);
    REQUIRE(reloaded != nullptr);
    REQUIRE(reloaded->baseline.has_baseline);
    REQUIRE(reloaded->baseline.centroid_simhash == modified->baseline.centroid_simhash);
    REQUIRE(reloaded->baseline.train_record_count_total == 3);
    REQUIRE(reloaded->metadata.version_hash == modified->metadata.version_hash);
    REQUIRE(reloaded->metadata.parent_version == modified->metadata.parent_version);
    REQUIRE(reloaded->metadata.slot_aliases == modified->metadata.slot_aliases);
    REQUIRE(reloaded->slots[0].required);
    REQUIRE(reloaded->slots[0].name == "label");

    // 5. Malformed baseline/metadata types are rejected
    const std::string bad_baseline = R"({
        "version": 1,
        "container": {"tag_name": "ul"},
        "record_schema": {"tag_name": "li", "text_slot_id": 0},
        "slots": [{"slot_id": 0, "name": "item"}],
        "baseline": "not-an-object"
    })";
    REQUIRE(eidos::load_rules_json(bad_baseline) == nullptr);

    const std::string bad_meta = R"({
        "version": 1,
        "container": {"tag_name": "ul"},
        "record_schema": {"tag_name": "li", "text_slot_id": 0},
        "slots": [{"slot_id": 0, "name": "item"}],
        "metadata": []
    })";
    REQUIRE(eidos::load_rules_json(bad_meta) == nullptr);

    eidos_free_model(fitted_a);
    eidos_free_model(fitted_b);
}
