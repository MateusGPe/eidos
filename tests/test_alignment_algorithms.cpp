#include <catch2/catch_test_macros.hpp>

#include "eidos.h"
#include "aligner_stm.hpp"
#include "eidos_lxq.hpp"
#include "flat_dom.hpp"
#include "induction/apted_aligner.hpp"
#include "interner.hpp"
#include "model.hpp"

#include <jsoncons/json.hpp>

#include <string>
#include <vector>

namespace {

std::string extract_json_with_model(eidos_model_t *model, const std::string &html) {
    char *json_str = eidos_extract_html_json(model, html.c_str(), html.size());
    REQUIRE(json_str != nullptr);
    std::string out(json_str);
    eidos_free_string(json_str);
    return out;
}

} // namespace

TEST_CASE("AP-TED: cross-depth alignment aligns price across extra classed wrapper", "[apted]") {
    const std::string html = R"HTML(
        <div class="catalog">
            <div class="item">
                <h2 class="title">Item Alpha</h2>
                <span class="price">$19.99</span>
            </div>
            <div class="item">
                <h2 class="title">Item Beta</h2>
                <div class="promo-wrap" data-promo="1"><span class="price">$29.99</span></div>
            </div>
            <div class="item">
                <h2 class="title">Item Gamma</h2>
                <span class="price">$39.99</span>
            </div>
            <div class="item">
                <h2 class="title">Item Delta</h2>
                <div class="promo-wrap" data-promo="2"><span class="price">$49.99</span></div>
            </div>
        </div>
    )HTML";

    eidos_config_t cfg = eidos_default_config();
    cfg.enable_apted_alignment = true;
    cfg.apted_max_nodes = 512;

    const char *htmls[] = {html.c_str()};
    const size_t lens[] = {html.size()};
    eidos_model_t *model = eidos_fit_html(htmls, lens, 1, &cfg);
    REQUIRE(model != nullptr);

    const std::string out = extract_json_with_model(model, html);
    const auto parsed = jsoncons::json::parse(out);
    REQUIRE(parsed.contains("records"));
    REQUIRE(parsed["records"].size() == 4);

    // Every record must have both title and price extracted into unified slots
    for (const auto &rec : parsed["records"].array_range()) {
        bool has_title = false;
        bool has_price = false;
        for (const auto &kv : rec.object_range()) {
            const std::string val = kv.value().as<std::string>();
            if (val.find("Item ") != std::string::npos) has_title = true;
            if (val.find('$') != std::string::npos) has_price = true;
        }
        CHECK(has_title);
        CHECK(has_price);
    }

    eidos_free_model(model);
}

TEST_CASE("AP-TED: respects apted_max_nodes cap and falls back cleanly", "[apted]") {
    const std::string html = R"HTML(
        <ul class="list">
            <li><span class="name">One</span><span class="val">1</span></li>
            <li><span class="name">Two</span><span class="val">2</span></li>
            <li><span class="name">Three</span><span class="val">3</span></li>
        </ul>
    )HTML";

    eidos_config_t cfg = eidos_default_config();
    cfg.enable_apted_alignment = true;
    cfg.apted_max_nodes = 2; // Force fallback to weighted STM

    const char *htmls[] = {html.c_str()};
    const size_t lens[] = {html.size()};
    eidos_model_t *model = eidos_fit_html(htmls, lens, 1, &cfg);
    REQUIRE(model != nullptr);

    const std::string out = extract_json_with_model(model, html);
    const auto parsed = jsoncons::json::parse(out);
    REQUIRE(parsed["records"].size() == 3);
    eidos_free_model(model);
}

TEST_CASE("Hungarian: unordered sibling alignment aligns swapped badge and price", "[hungarian]") {
    const std::string html = R"HTML(
        <div class="cards">
            <div class="card">
                <h3 class="title">Alpha</h3>
                <span class="badge">NEW</span>
                <span class="price">$10</span>
            </div>
            <div class="card">
                <h3 class="title">Beta</h3>
                <span class="price">$20</span>
                <span class="badge">SALE</span>
            </div>
            <div class="card">
                <h3 class="title">Gamma</h3>
                <span class="badge">HOT</span>
                <span class="price">$30</span>
            </div>
            <div class="card">
                <h3 class="title">Delta</h3>
                <span class="price">$40</span>
                <span class="badge">TOP</span>
            </div>
        </div>
    )HTML";

    eidos_config_t cfg = eidos_default_config();
    cfg.enable_unordered_sibling_alignment = true;

    const char *htmls[] = {html.c_str()};
    const size_t lens[] = {html.size()};
    eidos_model_t *model = eidos_fit_html(htmls, lens, 1, &cfg);
    REQUIRE(model != nullptr);

    const auto &schema = model->compiled->record_schema;
    CHECK(schema.unordered_children == true);

    const std::string out = extract_json_with_model(model, html);
    const auto parsed = jsoncons::json::parse(out);
    REQUIRE(parsed["records"].size() == 4);

    // Verify all 4 records have the exact same 3 populated fields (no split duplicate slots)
    for (const auto &rec : parsed["records"].array_range()) {
        CHECK(rec.size() == 3);
    }

    eidos_free_model(model);
}

TEST_CASE("FiVaTech: disjunctive schema induction handles mixed card variants end-to-end", "[fivatech][disjunctive]") {
    const std::string html = R"HTML(
        <div class="feed">
            <div class="card">
                <h2 class="product-title">Laptop Pro</h2>
                <span class="product-price">$1299</span>
            </div>
            <div class="card">
                <div class="ad-banner">Sponsored Offer</div>
                <a class="cta-link" href="https://example.com/deal">Claim Deal</a>
            </div>
            <div class="card">
                <h2 class="product-title">Tablet Air</h2>
                <span class="product-price">$599</span>
            </div>
            <div class="card">
                <div class="ad-banner">Holiday Promo</div>
                <a class="cta-link" href="https://example.com/holiday">Shop Now</a>
            </div>
        </div>
    )HTML";

    eidos_config_t cfg = eidos_default_config();
    cfg.enable_disjunctive_schemas = true;
    cfg.similarity_threshold = 0.50f;

    const char *htmls[] = {html.c_str()};
    const size_t lens[] = {html.size()};
    eidos_model_t *model = eidos_fit_html(htmls, lens, 1, &cfg);
    REQUIRE(model != nullptr);

    const auto &schema = model->compiled->record_schema;
    REQUIRE(schema.is_disjunction == true);
    REQUIRE(schema.variants.size() == 2);

    // Extract on live HTML
    const std::string out = extract_json_with_model(model, html);
    const auto parsed = jsoncons::json::parse(out);
    REQUIRE(parsed["records"].size() == 4);

    // Round-trip via rules.json
    char *rules_json = eidos_save_rules_json(model);
    REQUIRE(rules_json != nullptr);
    const std::string rules_str(rules_json);
    eidos_model_t *reloaded = eidos_load_rules_json(rules_str.c_str(), rules_str.size());
    eidos_free_string(rules_json);
    REQUIRE(reloaded != nullptr);
    CHECK(reloaded->compiled->record_schema.is_disjunction == true);
    CHECK(reloaded->compiled->record_schema.variants.size() == 2);

    const std::string out2 = extract_json_with_model(reloaded, html);
    CHECK(out == out2);

    // Template emitter should succeed and emit conditional branches
    char *tmpl = eidos_emit_template(reloaded, EIDOS_TEMPLATE_JINJA2);
    REQUIRE(tmpl != nullptr);
    const std::string tmpl_str(tmpl);
    eidos_free_string(tmpl);
    CHECK(tmpl_str.find("{% if") != std::string::npos);

    // Schema exporter should succeed
    char *json_schema = eidos_export_schema(reloaded, EIDOS_SCHEMA_JSON_SCHEMA);
    REQUIRE(json_schema != nullptr);
    eidos_free_string(json_schema);

    eidos_free_model(reloaded);
    eidos_free_model(model);
}

TEST_CASE("AP-TED: direct boundary checks, wrapper skipping, and optional subtree splicing", "[apted]") {
    eidos::StringInterner interner;
    eidos::IngestScratch scratch;
    Document doc;
    REQUIRE(doc.parseMemory(
        "<div class=\"card\">"
        "  <h2>Title</h2>"
        "  <section class=\"wrap\"><span class=\"price\">$10</span></section>"
        "  <aside data-note=\"new\"><em>Extra</em></aside>"
        "</div>"));
    eidos::FlatDom dom;
    REQUIRE(eidos::ingest_document(doc, interner, dom, scratch));

    uint32_t card_idx = eidos::EIDOS_NO_NODE;
    for (uint32_t i = 0; i < dom.nodes.size(); ++i) {
        if (dom.nodes[i].kind == eidos::FlatNodeKind::ELEMENT &&
            interner.resolve(dom.nodes[i].tag_id) == "div") {
            card_idx = i;
            break;
        }
    }
    REQUIRE(card_idx != eidos::EIDOS_NO_NODE);

    eidos::SchemaNode schema;
    schema.tag_name = "div";
    schema.tag_id = interner.find("div");
    schema.static_classes.push_back("card");
    eidos::SchemaNode h2_node;
    h2_node.tag_name = "h2";
    h2_node.tag_id = interner.find("h2");
    eidos::SchemaNode price_node;
    price_node.tag_name = "span";
    price_node.tag_id = interner.find("span");
    price_node.static_classes.push_back("price");
    schema.children.push_back(h2_node);
    schema.children.push_back(price_node);

    // max_nodes == 0 returns false
    {
        eidos::AptedMappingResult res;
        CHECK_FALSE(eidos::compute_apted_mapping(schema, dom, card_idx, interner, true, true, 0, res));
        CHECK_FALSE(res.executed);
        // apply_apted_mapping_to_schema on unexecuted result is a no-op
        eidos::apply_apted_mapping_to_schema(schema, dom, card_idx, interner, true, true, res);
        CHECK(schema.obs.instance_hits == 0);
    }

    // EIDOS_NO_NODE returns false
    {
        eidos::AptedMappingResult res;
        CHECK_FALSE(eidos::compute_apted_mapping(schema, dom, eidos::EIDOS_NO_NODE, interner, true, true, 64, res));
        CHECK_FALSE(res.executed);
    }

    // Valid mapping skips intermediate <section class="wrap"> and splices <aside> as optional subtree
    {
        eidos::AptedMappingResult res;
        REQUIRE(eidos::compute_apted_mapping(schema, dom, card_idx, interner, true, false, 64, res));
        REQUIRE(res.executed);
        eidos::apply_apted_mapping_to_schema(schema, dom, card_idx, interner, true, false, res);

        CHECK(schema.obs.instance_hits == 1);
        CHECK(schema.children[0].obs.instance_hits == 1);
        CHECK(schema.children[1].obs.instance_hits == 1);
        REQUIRE(schema.children.size() == 3);
        CHECK(schema.children[2].tag_name == "aside");
        CHECK(schema.children[2].is_optional == true);
        CHECK(schema.children[2].obs.attr_presence_counts["data-note"] == 1);
        REQUIRE(schema.children[2].children.size() == 1);
        CHECK(schema.children[2].children[0].tag_name == "em");
    }
}

TEST_CASE("AP-TED: inserting unmapped sibling before mapped sibling does not cause UAF", "[apted][regression]") {
    eidos::StringInterner interner;
    eidos::IngestScratch scratch;
    Document doc;
    REQUIRE(doc.parseMemory(
        R"(<div class="card"><aside>ad</aside><aside>promo</aside><h2>Title</h2><p>Body</p></div>)"));
    eidos::FlatDom dom;
    REQUIRE(eidos::ingest_document(doc, interner, dom, scratch));

    uint32_t card_idx = eidos::EIDOS_NO_NODE;
    for (uint32_t i = 0; i < dom.nodes.size(); ++i) {
        if (dom.nodes[i].kind == eidos::FlatNodeKind::ELEMENT &&
            interner.resolve(dom.nodes[i].tag_id) == "div") {
            card_idx = i;
            break;
        }
    }
    REQUIRE(card_idx != eidos::EIDOS_NO_NODE);

    eidos::SchemaNode schema;
    schema.tag_name = "div";
    schema.tag_id = interner.find("div");
    eidos::SchemaNode h2;
    h2.tag_name = "h2";
    h2.tag_id = interner.find("h2");
    eidos::SchemaNode p;
    p.tag_name = "p";
    p.tag_id = interner.find("p");
    schema.children.push_back(h2);
    schema.children.push_back(p);
    schema.children.shrink_to_fit();

    eidos::AptedMappingResult res;
    REQUIRE(eidos::compute_apted_mapping(schema, dom, card_idx, interner, true, false, 64, res));
    REQUIRE(res.executed);
    eidos::apply_apted_mapping_to_schema(schema, dom, card_idx, interner, true, false, res);

    CHECK(schema.obs.instance_hits == 1);
    REQUIRE(schema.children.size() == 4);
    CHECK(schema.children[0].tag_name == "h2");
    CHECK(schema.children[0].obs.instance_hits == 1);
    CHECK(schema.children[1].tag_name == "p");
    CHECK(schema.children[1].obs.instance_hits == 1);
    CHECK(schema.children[2].tag_name == "aside");
    CHECK(schema.children[2].is_optional == true);
    CHECK(schema.children[3].tag_name == "aside");
    CHECK(schema.children[3].is_optional == true);
}
