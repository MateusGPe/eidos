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

// ===== Hardening additions =====

namespace {

const char *kHvProducts =
    "<section class=\"products\">"
    "<article class=\"card\"><h2 class=\"title\">Keyboard</h2><span class=\"price\">$99.00</span></article>"
    "<article class=\"card\"><h2 class=\"title\">Mouse</h2><span class=\"price\">$49.00</span></article>"
    "<article class=\"card\"><h2 class=\"title\">Monitor</h2><span class=\"price\">$299.00</span></article>"
    "</section>";

eidos_model_t *hv_fit_products() {
    const std::string html = kHvProducts;
    const char *docs[] = {html.data()};
    const size_t lens[] = {html.size()};
    eidos_model_t *m = eidos_fit_html(docs, lens, 1, nullptr);
    REQUIRE(m != nullptr);
    return m;
}

std::string hv_rules(const eidos_model_t *m) {
    char *c = eidos_save_rules_json(m);
    REQUIRE(c != nullptr);
    std::string s(c);
    eidos_free_string(c);
    return s;
}

bool hv_loads(const std::string &json) {
    eidos_model_t *m = eidos_load_rules_json(json.data(), json.size());
    if (m != nullptr) {
        eidos_free_model(m);
        return true;
    }
    return false;
}

} // namespace

TEST_CASE("Model version hash is 16 lowercase hex chars, stable through save/load, sensitive to slot names", "[rule_compiler][hardening]") {
    eidos_model_t *m = hv_fit_products();
    const std::string h = eidos::compute_model_version_hash(*m->compiled);
    REQUIRE(h.size() == 16);
    for (char c : h) REQUIRE(((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')));
    REQUIRE(eidos::compute_model_version_hash(*m->compiled) == h);

    const std::string rules = hv_rules(m);
    eidos_model_t *loaded = eidos_load_rules_json(rules.data(), rules.size());
    REQUIRE(loaded != nullptr);
    REQUIRE(eidos::compute_model_version_hash(*loaded->compiled) == h);
    REQUIRE(loaded->compiled->metadata.version_hash == m->compiled->metadata.version_hash);

    eidos::CompiledModel tweaked = *m->compiled;
    tweaked.slots.at(0).name += "_x";
    REQUIRE(eidos::compute_model_version_hash(tweaked) != h);
    eidos::CompiledModel flagged = *m->compiled;
    flagged.slots.at(0).required = !flagged.slots.at(0).required;
    REQUIRE(eidos::compute_model_version_hash(flagged) != h);

    eidos_free_model(loaded);
    eidos_free_model(m);
}

TEST_CASE("load_rules_json rejects out-of-range numeric fields instead of silently truncating", "[rule_compiler][hardening]") {
    eidos_model_t *m = hv_fit_products();
    const auto base = jsoncons::json::parse(hv_rules(m));
    REQUIRE(hv_loads(base.to_string()));

    auto mutated = [&](auto &&fn) {
        jsoncons::json j = base;
        fn(j);
        return j.to_string();
    };
    // simhash_max_hamming is a uint8_t; 300 would wrap to 44.
    CHECK_FALSE(hv_loads(mutated([](jsoncons::json &j) { j["simhash_max_hamming"] = 300; })));
    CHECK_FALSE(hv_loads(mutated([](jsoncons::json &j) { j["simhash_max_hamming"] = -1; })));
    // Unknown SlotType enumerator.
    CHECK_FALSE(hv_loads(mutated([](jsoncons::json &j) { j["slots"][0]["inferred_type"] = 200; })));
    // Slot ids that point outside the slot table.
    CHECK_FALSE(hv_loads(mutated([](jsoncons::json &j) { j["record_schema"]["children"][0]["text_slot_id"] = 999; })));
    CHECK_FALSE(hv_loads(mutated([](jsoncons::json &j) { j["record_schema"]["children"][0]["text_slot_id"] = -2; })));
    // Structural nonsense.
    CHECK_FALSE(hv_loads(mutated([](jsoncons::json &j) { j["stride"] = 0; })));
    CHECK_FALSE(hv_loads(mutated([](jsoncons::json &j) { j["slots"][0]["name"] = ""; })));
    CHECK_FALSE(hv_loads(mutated([](jsoncons::json &j) { j["container"]["tag_name"] = ""; })));
    CHECK_FALSE(hv_loads(mutated([](jsoncons::json &j) { j["version"] = 2; })));
    eidos_free_model(m);
}

TEST_CASE("load_rules_json tolerates unknown keys but rejects trailing garbage and truncation", "[rule_compiler][hardening]") {
    eidos_model_t *m = hv_fit_products();
    const std::string rules = hv_rules(m);
    auto j = jsoncons::json::parse(rules);
    j["future_field"] = jsoncons::json::parse("{\"a\":[1,2,3]}");
    j["record_schema"]["future_node_field"] = true;
    CHECK(hv_loads(j.to_string()));
    CHECK_FALSE(hv_loads(rules + "garbage"));
    CHECK_FALSE(hv_loads(rules + "}"));
    CHECK_FALSE(hv_loads(rules.substr(0, rules.size() - 1)));
    CHECK_FALSE(hv_loads(std::string(rules.size(), '\0')));
    CHECK_FALSE(hv_loads("\xEF\xBB\xBF{"));
    eidos_free_model(m);
}

TEST_CASE("save -> load -> save is a fixed point including aliases, baseline and required flags", "[rule_compiler][hardening]") {
    eidos_model_t *m = hv_fit_products();
    const std::string mapping = R"({"rename":{"title":"product_name"},"required":["product_name","price"]})";
    eidos_model_t *bound = eidos_bind_slots(m, mapping.data(), mapping.size());
    REQUIRE(bound != nullptr);

    const std::string s1 = hv_rules(bound);
    eidos_model_t *l1 = eidos_load_rules_json(s1.data(), s1.size());
    REQUIRE(l1 != nullptr);
    const std::string s2 = hv_rules(l1);
    REQUIRE(s1 == s2);

    REQUIRE(l1->compiled->baseline.has_baseline);
    REQUIRE(l1->compiled->baseline.train_record_count_total == 3);
    REQUIRE(l1->compiled->metadata.parent_version == m->compiled->metadata.version_hash);
    bool found_alias = false;
    for (const auto &[orig, now] : l1->compiled->metadata.slot_aliases) {
        if (orig == "title" && now == "product_name") found_alias = true;
    }
    REQUIRE(found_alias);
    for (const auto &s : l1->compiled->slots) {
        if (s.name == "product_name" || s.name == "price") REQUIRE(s.required);
    }
    eidos_free_model(l1);
    eidos_free_model(bound);
    eidos_free_model(m);
}

TEST_CASE("xsel2 export never emits a name that can break out of its quoted DSL string", "[rule_compiler][hardening]") {
    eidos_model_t *m = hv_fit_products();
    char *base_c = eidos_export_xsel2_spec(m);
    REQUIRE(base_c != nullptr);
    const std::string base(base_c);
    eidos_free_string(base_c);
    const auto lines = [](const std::string &s) { return std::count(s.begin(), s.end(), '\n'); };

    for (const std::string &evil : {std::string("a\nb"), std::string("q\"uote"), std::string("back\\slash"),
                                    std::string("tab\there"), std::string("cr\rlf")}) {
        jsoncons::json mj(jsoncons::json_object_arg);
        jsoncons::json ren(jsoncons::json_object_arg);
        ren["title"] = evil;
        mj["rename"] = ren;
        const std::string ms = mj.to_string();
        eidos_model_t *bound = eidos_bind_slots(m, ms.data(), ms.size());
        if (bound == nullptr) {
            continue; // rejecting the unsafe name up-front is an acceptable contract
        }
        char *spec_c = eidos_export_xsel2_spec(bound);
        REQUIRE(spec_c != nullptr);
        const std::string spec(spec_c);
        eidos_free_string(spec_c);
        INFO("slot name: " << evil);
        // A raw newline/CR inside a quoted string splits one step across lines => invalid DSL.
        CHECK(lines(spec) == lines(base));
        CHECK(spec.find('\r') == std::string::npos);
        // Quotes/backslashes must be escaped: no unescaped quote immediately after the raw name's quote char.
        CHECK(spec.find("q\"uote") == std::string::npos);
        eidos_free_model(bound);
    }
    eidos_free_model(m);
}

TEST_CASE("xsel2 export handles repeating text/attr/child nodes, virtual roots, eidos-css filtering, and nth-of-type", "[rule_compiler][xsel2]") {
    using eidos::CompiledModel;
    using eidos::SchemaNode;
    using eidos::SlotMetrics;

    CompiledModel model;
    model.container.tag_name = "div";
    model.container.static_classes = {"list", "eidos-css:grp_123"};

    auto add_slot = [&](std::string name) -> int32_t {
        SlotMetrics sm;
        sm.name = std::move(name);
        model.slots.push_back(std::move(sm));
        return static_cast<int32_t>(model.slots.size() - 1);
    };

    model.record_schema.tag_name = "article";
    model.record_schema.static_classes = {"card", "eidos-css:grp_456"};
    model.record_schema.class_slot_id = add_slot("root_cls");
    model.record_schema.text_slot_id = add_slot("root_txt");
    model.record_schema.dynamic_attrs.emplace_back("data-id", add_slot("data_id"));

    // Ambiguous bare <span> siblings -> :nth-of-type(1) and :nth-of-type(2)
    SchemaNode s1;
    s1.tag_name = "span";
    s1.text_slot_id = add_slot("s1_txt");
    SchemaNode s2;
    s2.tag_name = "span";
    s2.dynamic_attrs.emplace_back("title", add_slot("s2_title"));

    // Repeating text node
    SchemaNode rep_txt;
    rep_txt.tag_name = "li";
    rep_txt.is_repeating = true;
    rep_txt.text_slot_id = add_slot("tags");

    // Repeating attr node
    SchemaNode rep_attr;
    rep_attr.tag_name = "a";
    rep_attr.is_repeating = true;
    rep_attr.dynamic_attrs.emplace_back("href", add_slot("links"));

    // Repeating container with child text slot
    SchemaNode rep_wrap;
    rep_wrap.tag_name = "div";
    rep_wrap.is_repeating = true;
    SchemaNode rep_child;
    rep_child.tag_name = "b";
    rep_child.text_slot_id = add_slot("child_val");
    rep_wrap.children.push_back(std::move(rep_child));

    model.record_schema.children.push_back(std::move(s1));
    model.record_schema.children.push_back(std::move(s2));
    model.record_schema.children.push_back(std::move(rep_txt));
    model.record_schema.children.push_back(std::move(rep_attr));
    model.record_schema.children.push_back(std::move(rep_wrap));

    const std::string spec = eidos::export_xsel2_spec(model);
    REQUIRE(spec.find("eidos-css:") == std::string::npos);
    REQUIRE(spec.find("$(\"div.list > article.card\", \"records\")") != std::string::npos);
    REQUIRE(spec.find("classes() -> \"root_cls\"") != std::string::npos);
    REQUIRE(spec.find("text | squish -> \"root_txt\"") != std::string::npos);
    REQUIRE(spec.find("@\"data-id\" -> \"data_id\"") != std::string::npos);
    REQUIRE(spec.find("span:nth-of-type(1)") != std::string::npos);
    REQUIRE(spec.find("span:nth-of-type(2)") != std::string::npos);
    REQUIRE(spec.find("find_all(\"li\", Value.Text)") != std::string::npos);
    REQUIRE(spec.find("find_all(\"a\", Value.Attribute, \"href\")") != std::string::npos);
    REQUIRE(spec.find("find_all(\"div > b\", Value.Text)") != std::string::npos);

    // Virtual record root with body container
    CompiledModel vmodel = model;
    vmodel.container.tag_name = "body";
    vmodel.container.static_classes.clear();
    vmodel.record_schema.is_virtual_record = true;
    const std::string vspec = eidos::export_xsel2_spec(vmodel);
    REQUIRE(vspec.find("$(\"body\", \"records\")") != std::string::npos);
}
