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

// ===== Hardening additions =====

namespace {

eidos_model_t *lb_fit_products(const eidos_config_t *cfg = nullptr) {
    const std::string html =
        "<section class=\"products\">"
        "<article class=\"card\"><h2 class=\"title\">Keyboard</h2><span class=\"price\">$99.00</span></article>"
        "<article class=\"card\"><h2 class=\"title\">Mouse</h2><span class=\"price\">$49.00</span></article>"
        "<article class=\"card\"><h2 class=\"title\">Monitor</h2><span class=\"price\">$299.00</span></article>"
        "</section>";
    const char *docs[] = {html.data()};
    const size_t lens[] = {html.size()};
    eidos_model_t *m = eidos_fit_html(docs, lens, 1, cfg);
    REQUIRE(m != nullptr);
    return m;
}

eidos_model_t *lb_bind(const eidos_model_t *m, const std::string &mapping) {
    return eidos_bind_slots(m, mapping.data(), mapping.size());
}

std::string lb_extract_first(const eidos_model_t *m, const char *key) {
    const std::string html =
        "<section class=\"products\"><article class=\"card\"><h2 class=\"title\">T1</h2><span class=\"price\">$1.00</span></article>"
        "<article class=\"card\"><h2 class=\"title\">T2</h2><span class=\"price\">$2.00</span></article></section>";
    char *c = eidos_extract_html_json(m, html.data(), html.size());
    REQUIRE(c != nullptr);
    const auto j = jsoncons::json::parse(c);
    eidos_free_string(c);
    REQUIRE(j["records"].size() == 2);
    REQUIRE(j["records"][0].contains(key));
    return j["records"][0][key].as<std::string>();
}

} // namespace

TEST_CASE("bind_slots swaps two slot names atomically and extraction follows the new names", "[bind_slots][hardening]") {
    eidos_model_t *m = lb_fit_products();
    eidos_model_t *swapped = lb_bind(m, R"({"rename":{"title":"price","price":"title"}})");
    REQUIRE(swapped != nullptr);
    // The slot that held product names is now called "price" (and vice versa).
    REQUIRE(lb_extract_first(swapped, "price") == "T1");
    REQUIRE(lb_extract_first(swapped, "title") == "$1.00");
    // Names stay unique.
    std::set<std::string> names;
    for (const auto &s : swapped->compiled->slots) REQUIRE(names.insert(s.name).second);
    // Original model is untouched.
    REQUIRE(lb_extract_first(m, "title") == "T1");
    eidos_free_model(swapped);
    eidos_free_model(m);
}

TEST_CASE("bind_slots resolves original names after a rename within the same mapping and via later aliases", "[bind_slots][hardening]") {
    eidos_model_t *m = lb_fit_products();
    eidos_model_t *b1 = lb_bind(m, R"({"rename":{"title":"name"},"required":["title"],"optional":["price"]})");
    REQUIRE(b1 != nullptr);
    for (const auto &s : b1->compiled->slots) {
        if (s.name == "name") REQUIRE(s.required);
        if (s.name == "price") REQUIRE_FALSE(s.required);
    }
    // Second-generation binding may still refer to the first-generation (alias) name.
    eidos_model_t *b2 = lb_bind(b1, R"({"required":["title"],"rename":{"name":"label"}})");
    REQUIRE(b2 != nullptr);
    bool seen = false;
    for (const auto &s : b2->compiled->slots) {
        if (s.name == "label") { seen = true; REQUIRE(s.required); }
    }
    REQUIRE(seen);
    REQUIRE(b2->compiled->metadata.parent_version == b1->compiled->metadata.version_hash);
    REQUIRE(b1->compiled->metadata.parent_version == m->compiled->metadata.version_hash);
    REQUIRE(b2->compiled->metadata.version_hash != b1->compiled->metadata.version_hash);
    eidos_free_model(b2);
    eidos_free_model(b1);
    eidos_free_model(m);
}

TEST_CASE("bind_slots rejects colliding, empty, mistyped and unknown mappings without side effects", "[bind_slots][hardening]") {
    eidos_model_t *m = lb_fit_products();
    const std::string before = m->compiled->metadata.version_hash;
    for (const std::string &bad : {
             std::string(R"({"rename":{"title":"price"}})"),               // collides with existing slot
             std::string(R"({"rename":{"title":"x","price":"x"}})"),       // two slots to one name
             std::string(R"({"rename":{"title":""}})"),                    // empty target
             std::string(R"({"rename":{"title":5}})"),                     // non-string target
             std::string(R"({"rename":{"ghost":"x"}})"),                   // unknown source slot
             std::string(R"({"rename":["title"]})"),                       // wrong container type
             std::string(R"({"required":["ghost"]})"),                     // unknown required slot
             std::string(R"({"required":"title"})"),                       // not an array
             std::string(R"({"optional":[1]})"),                           // non-string element
             std::string("[]"), std::string("\"title\""), std::string("null"), std::string("")}) {
        INFO("mapping: " << bad);
        if (bad.empty()) {
            REQUIRE(eidos_bind_slots(m, "", 0) == nullptr);
        } else {
            REQUIRE(lb_bind(m, bad) == nullptr);
        }
    }
    REQUIRE(m->compiled->metadata.version_hash == before);
    REQUIRE(lb_extract_first(m, "title") == "T1");
    // A no-op mapping is valid and yields a fresh immutable clone with lineage recorded.
    eidos_model_t *noop = lb_bind(m, "{}");
    REQUIRE(noop != nullptr);
    REQUIRE(noop != m);
    REQUIRE(noop->compiled->metadata.parent_version == before);
    eidos_free_model(noop);
    eidos_free_model(m);
}

TEST_CASE("Labeled seeds tolerate null entries, empty values and unmatched labels", "[labeled_seeds][hardening]") {
    const char *vals_with_null[] = {nullptr, "Keyboard", nullptr};
    const char *no_match[] = {"zzz-not-on-page"};
    const char *dup_a[] = {"Mouse"};
    const eidos_labeled_seed_t seeds[] = {
        {nullptr, vals_with_null, 3},       // null label
        {"orphan", nullptr, 2},             // null values pointer
        {"empty", vals_with_null, 0},       // zero values
        {"ghost_label", no_match, 1},       // matches nothing
        {"first", dup_a, 1},
        {"second", dup_a, 1},               // same evidence as "first"
    };
    eidos_config_t cfg = eidos_default_config();
    cfg.labeled_seeds = seeds;
    cfg.labeled_seeds_count = sizeof(seeds) / sizeof(seeds[0]);
    eidos_model_t *m = lb_fit_products(&cfg);

    std::set<std::string> names;
    for (const auto &s : m->compiled->slots) {
        REQUIRE_FALSE(s.name.empty());
        REQUIRE(names.insert(s.name).second);
    }
    // Unmatched / invalid labels must not create or rename anything.
    REQUIRE(names.count("ghost_label") == 0);
    REQUIRE(names.count("orphan") == 0);
    REQUIRE(names.count("empty") == 0);
    // "first" claims the slot containing "Mouse"; "second" must not steal the same slot.
    REQUIRE(names.count("first") == 1);
    REQUIRE(names.count("second") == 0);
    // Extraction under the bound name still works end-to-end.
    REQUIRE(lb_extract_first(m, "first") == "T1");
    eidos_free_model(m);
}

TEST_CASE("bind_slots emits deterministic slot_aliases order and version_hash for multi-slot renames", "[bind_slots][determinism]") {
    const char *html =
        "<html><body><div class=\"list\">"
        "<div class=\"item\"><span>N1</span><b>$10</b><em>InStock</em><i>SKU1</i><u>Red</u></div>"
        "<div class=\"item\"><span>N2</span><b>$20</b><em>Out</em><i>SKU2</i><u>Blue</u></div>"
        "<div class=\"item\"><span>N3</span><b>$30</b><em>Low</em><i>SKU3</i><u>Green</u></div>"
        "</div></body></html>";
    const char *docs[] = {html};
    const size_t lens[] = {std::strlen(html)};
    eidos_config_t cfg = eidos_default_config();
    eidos_model_t *m = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(m != nullptr);
    REQUIRE(m->compiled->slots.size() >= 5);

    jsoncons::json rename_obj = jsoncons::json::object();
    std::vector<std::pair<std::string, std::string>> expected_aliases;
    for (size_t i = 0; i < m->compiled->slots.size(); ++i) {
        const std::string &orig = m->compiled->slots[i].name;
        std::string target = "field_" + std::to_string(i);
        rename_obj[orig] = target;
        expected_aliases.emplace_back(orig, target);
    }
    jsoncons::json mapping;
    mapping["rename"] = std::move(rename_obj);
    const std::string mapping_str = mapping.to_string();

    eidos_model_t *b1 = lb_bind(m, mapping_str);
    eidos_model_t *b2 = lb_bind(m, mapping_str);
    REQUIRE(b1 != nullptr);
    REQUIRE(b2 != nullptr);
    REQUIRE(b1->compiled->metadata.slot_aliases == expected_aliases);
    REQUIRE(b1->compiled->metadata.slot_aliases == b2->compiled->metadata.slot_aliases);
    REQUIRE(b1->compiled->metadata.version_hash == b2->compiled->metadata.version_hash);
    REQUIRE(eidos::save_rules_json(*b1->compiled) == eidos::save_rules_json(*b2->compiled));

    eidos_free_model(b2);
    eidos_free_model(b1);
    eidos_free_model(m);
}
