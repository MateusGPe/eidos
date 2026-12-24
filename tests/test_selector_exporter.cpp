#include "eidos.h"
#include "rules/selector_exporter.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <jsoncons/json.hpp>

#include <string>

using namespace eidos;
using namespace eidos::rules;

namespace {

CompiledModel make_product_model() {
    CompiledModel m;
    m.region_name = "primary";
    m.container.tag_name = "div";
    m.container.static_classes = {"product-list", "eidos-css:g1"};

    RobustLocatorCandidate rl;
    rl.tag_name = "section";
    rl.required_id = "catalog";
    rl.required_classes = {"grid"};
    rl.stable_attrs = {{"data-section", "items"}};
    rl.specificity_score = 100;
    m.container.robust_locators.push_back(rl);

    m.record_schema.tag_name = "article";
    m.record_schema.static_classes = {"card", "eidos-css:g2"};

    SlotMetrics s_title;
    s_title.slot_id = 0;
    s_title.name = "title";
    s_title.coverage = 1.0f;
    s_title.inferred_type = SlotType::TEXT;
    s_title.required = true;
    m.slots.push_back(s_title);

    SlotMetrics s_link;
    s_link.slot_id = 1;
    s_link.name = "link";
    s_link.coverage = 0.95f;
    s_link.inferred_type = SlotType::URL;
    s_link.required = true;
    m.slots.push_back(s_link);

    SlotMetrics s_p1;
    s_p1.slot_id = 2;
    s_p1.name = "meta_first";
    s_p1.coverage = 0.8f;
    s_p1.inferred_type = SlotType::TEXT;
    s_p1.required = false;
    m.slots.push_back(s_p1);

    SlotMetrics s_p2;
    s_p2.slot_id = 3;
    s_p2.name = "meta_second";
    s_p2.coverage = 0.7f;
    s_p2.inferred_type = SlotType::TEXT;
    s_p2.required = false;
    m.slots.push_back(s_p2);

    SchemaNode h2;
    h2.tag_name = "h2";
    h2.static_classes = {"title", "sm:text-lg", "w-1/2"};
    h2.static_attrs = {{"itemprop", "name"}};
    h2.text_slot_id = 0;
    m.record_schema.children.push_back(h2);

    SchemaNode a;
    a.tag_name = "a";
    a.static_classes = {"cta"};
    a.dynamic_attrs = {{"href", 1}};
    m.record_schema.children.push_back(a);

    // Two ambiguous <span> siblings without static classes -> :nth-of-type(1) / (2)
    SchemaNode sp1;
    sp1.tag_name = "span";
    sp1.text_slot_id = 2;
    m.record_schema.children.push_back(sp1);

    SchemaNode sp2;
    sp2.tag_name = "span";
    sp2.text_slot_id = 3;
    m.record_schema.children.push_back(sp2);

    return m;
}

} // namespace

TEST_CASE("SelectorExporter exports JSON with escaped CSS classes, css_groups, and alternatives", "[selector_exporter]") {
    CompiledModel model = make_product_model();
    SelectorExportOptions opts;
    opts.format = SelectorExportFormat::JSON;
    opts.include_xpath = false;

    const std::string out = export_model_selectors(model, opts);
    const auto j = jsoncons::json::parse(out);

    CHECK(j["region"].as<std::string>() == "primary");

    // Container separates raw classes from eidos-css:* groups
    const auto &cont = j["container"];
    CHECK(cont["tag"].as<std::string>() == "div");
    CHECK(cont["selector"].as<std::string>() == "div.product-list");
    REQUIRE(cont["classes"].size() == 1);
    CHECK(cont["classes"][0].as<std::string>() == "product-list");
    REQUIRE(cont["css_groups"].size() == 1);
    CHECK(cont["css_groups"][0].as<std::string>() == "eidos-css:g1");
    REQUIRE(!cont["alternatives"].empty());
    CHECK(cont["alternatives"][0].as<std::string>() == "section#catalog.grid[data-section=\"items\"]");
    CHECK_FALSE(cont.contains("xpath"));

    // Record selector combines container > record
    const auto &rec = j["record"];
    CHECK(rec["tag"].as<std::string>() == "article");
    CHECK(rec["selector"].as<std::string>() == "div.product-list > article.card");
    CHECK(rec["relative_selector"].as<std::string>() == "article.card");
    REQUIRE(rec["classes"].size() == 1);
    CHECK(rec["classes"][0].as<std::string>() == "card");
    REQUIRE(rec["css_groups"].size() == 1);
    CHECK(rec["css_groups"][0].as<std::string>() == "eidos-css:g2");

    // Slots cover CSS escaping, target types, and ambiguous sibling :nth-of-type
    const auto &slots = j["slots"];
    REQUIRE(slots.size() == 4);

    CHECK(slots[0]["name"].as<std::string>() == "title");
    CHECK(slots[0]["type"].as<std::string>() == "TEXT");
    CHECK(slots[0]["target"].as<std::string>() == "text");
    CHECK(slots[0]["required"].as<bool>() == true);
    CHECK(slots[0]["selector"].as<std::string>() == R"(h2.title.sm\:text-lg.w-1\/2)");
    CHECK(slots[0]["absolute_selector"].as<std::string>() == R"(div.product-list > article.card > h2.title.sm\:text-lg.w-1\/2)");
    REQUIRE(!slots[0]["alternatives"].empty());
    CHECK(slots[0]["alternatives"][0].as<std::string>() == R"(h2[itemprop="name"])");

    CHECK(slots[1]["name"].as<std::string>() == "link");
    CHECK(slots[1]["target"].as<std::string>() == "attr:href");
    CHECK(slots[1]["selector"].as<std::string>() == "a.cta");

    CHECK(slots[2]["name"].as<std::string>() == "meta_first");
    CHECK(slots[2]["selector"].as<std::string>() == "span:nth-of-type(1)");
    CHECK(slots[3]["name"].as<std::string>() == "meta_second");
    CHECK(slots[3]["selector"].as<std::string>() == "span:nth-of-type(2)");
}

TEST_CASE("SelectorExporter emits XPath automatically for text landmarks and when include_xpath is true", "[selector_exporter]") {
    CompiledModel model = make_product_model();
    model.container.landmark.valid = true;
    model.container.landmark.tag_name = "h2";
    model.container.landmark.text = "Featured Products";
    model.container.landmark.lca_up_steps = 1;
    model.container.landmark.down_tags = {"div"};

    SelectorExportOptions auto_opts;
    auto_opts.format = SelectorExportFormat::JSON;
    auto_opts.include_xpath = false;

    const auto j_auto = jsoncons::json::parse(export_model_selectors(model, auto_opts));
    REQUIRE(j_auto["container"].contains("xpath"));
    CHECK(j_auto["container"]["xpath"].as<std::string>().find("Featured Products") != std::string::npos);

    SelectorExportOptions full_opts;
    full_opts.format = SelectorExportFormat::JSON;
    full_opts.include_xpath = true;

    const auto j_full = jsoncons::json::parse(export_model_selectors(model, full_opts));
    REQUIRE(j_full["container"].contains("xpath"));
    REQUIRE(j_full["record"].contains("xpath"));
    REQUIRE(j_full["slots"][0].contains("xpath"));
}

TEST_CASE("SelectorExporter supports compact text format, multi-region models, and determinism", "[selector_exporter]") {
    CompiledModel model = make_product_model();
    CompiledModel sub;
    sub.region_name = "reviews";
    sub.container.tag_name = "ul";
    sub.container.static_classes = {"reviews"};
    sub.record_schema.tag_name = "li";
    sub.record_schema.text_slot_id = 0;
    SlotMetrics body;
    body.slot_id = 0;
    body.name = "body";
    body.coverage = 1.0f;
    body.inferred_type = SlotType::TEXT;
    body.required = true;
    sub.slots.push_back(body);
    model.regions.push_back(sub);

    SelectorExportOptions json_opts;
    json_opts.format = SelectorExportFormat::JSON;
    const std::string j1 = export_model_selectors(model, json_opts);
    const std::string j2 = export_model_selectors(model, json_opts);
    CHECK(j1 == j2);

    const auto j = jsoncons::json::parse(j1);
    REQUIRE(j.contains("regions"));
    REQUIRE(j["regions"].size() == 1);
    CHECK(j["regions"][0]["region"].as<std::string>() == "reviews");
    CHECK(j["regions"][0]["slots"][0]["name"].as<std::string>() == "body");

    SelectorExportOptions text_opts;
    text_opts.format = SelectorExportFormat::TEXT;
    const std::string txt = export_model_selectors(model, text_opts);
    CHECK(txt.find("region: primary") != std::string::npos);
    CHECK(txt.find("div.product-list") != std::string::npos);
    CHECK(txt.find("title") != std::string::npos);
    CHECK(txt.find("region: reviews") != std::string::npos);
}
