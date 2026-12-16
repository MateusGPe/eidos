#include <catch2/catch_test_macros.hpp>

#include "distiller.hpp"
#include "eidos.h"
#include <jsoncons/json.hpp>

#include <string>

TEST_CASE("eidos_distill_html strips noise, filters hashed classes, and collapses repeating items", "[distiller]") {
    std::string html =
        "<html><head><title>Shop</title><style>.x{color:red}</style></head>"
        "<body>"
        "<script>console.log('tracking noise payload');</script>"
        "<svg viewBox=\"0 0 100 100\"><path d=\"M10 10 H 90 V 90 H 10 Z\"/></svg>"
        "<!-- secret html comment -->"
        "<main><section class=\"products sc-1a2b3c4d css-9f8e7d\">";

    for (int i = 1; i <= 50; ++i) {
        html +=
            "<article class=\"card css-ab12cd34\">"
            "  <h2 class=\"title\">Product Item " + std::to_string(i) + " with a very long descriptive subtitle that exceeds the truncation limit easily</h2>"
            "  <span class=\"price\">$" + std::to_string(10 + i) + ".99</span>"
            "  <a class=\"buy\" href=\"/item/" + std::to_string(i) + "\">View Details</a>"
            "</article>";
    }
    html += "</section></main></body></html>";

    eidos_distill_config_t cfg = eidos_default_distill_config();
    cfg.max_instances_per_container = 2;
    cfg.max_text_chars = 40;

    char *distilled_c = eidos_distill_html(html.data(), html.size(), &cfg);
    REQUIRE(distilled_c != nullptr);
    const std::string distilled(distilled_c);
    eidos_free_string(distilled_c);

    // Noise stripped
    REQUIRE(distilled.find("<script") == std::string::npos);
    REQUIRE(distilled.find("<style") == std::string::npos);
    REQUIRE(distilled.find("<svg") == std::string::npos);
    REQUIRE(distilled.find("secret html comment") == std::string::npos);
    REQUIRE(distilled.find("sc-1a2b3c4d") == std::string::npos);
    REQUIRE(distilled.find("css-ab12cd34") == std::string::npos);

    // Repeating items collapsed with summary comment
    REQUIRE(distilled.find("Product Item 1") != std::string::npos);
    REQUIRE(distilled.find("Product Item 2") != std::string::npos);
    REQUIRE(distilled.find("Product Item 50") == std::string::npos);
    REQUIRE(distilled.find("48 more similar items") != std::string::npos);
    REQUIRE(distilled.find("...") != std::string::npos);

    // Massive byte/token reduction (>80% smaller)
    REQUIRE(distilled.size() < html.size() / 5);

    // Tree API matches HTML API
    lq_document_t *doc = eidos_doc_parse_html(html.data(), html.size());
    REQUIRE(doc != nullptr);
    char *tree_distilled_c = eidos_distill_tree(doc, &cfg);
    REQUIRE(tree_distilled_c != nullptr);
    REQUIRE(std::string(tree_distilled_c) == distilled);
    eidos_free_string(tree_distilled_c);
    eidos_doc_free(doc);
}

TEST_CASE("eidos_distill_html supports detail-page fallback, JSON format, and max_output_bytes", "[distiller]") {
    const std::string detail_html =
        "<html><body>"
        "<header><nav><a href=\"/\">Home</a></nav></header>"
        "<main class=\"product-detail\">"
        "  <h1 class=\"sku-title\">Studio Reference Headphones</h1>"
        "  <span class=\"price\">$349.00</span>"
        "  <p class=\"summary\">Open-back planar magnetic headphones for mastering.</p>"
        "</main>"
        "</body></html>";

    // Detail-page HTML mode
    char *detail_c = eidos_distill_html(detail_html.data(), detail_html.size(), nullptr);
    REQUIRE(detail_c != nullptr);
    const std::string detail_out(detail_c);
    eidos_free_string(detail_c);
    REQUIRE(detail_out.find("Studio Reference Headphones") != std::string::npos);
    REQUIRE(detail_out.find("$349.00") != std::string::npos);

    // JSON candidate-digest mode on repeating page
    const std::string list_html =
        "<html><body><ul class=\"items\">"
        "  <li><span>One</span><b>$1.00</b></li>"
        "  <li><span>Two</span><b>$2.00</b></li>"
        "  <li><span>Three</span><b>$3.00</b></li>"
        "</ul></body></html>";
    eidos_distill_config_t jcfg = eidos_default_distill_config();
    jcfg.format = EIDOS_DISTILL_JSON;
    char *json_c = eidos_distill_html(list_html.data(), list_html.size(), &jcfg);
    REQUIRE(json_c != nullptr);
    const auto parsed = jsoncons::json::parse(json_c);
    eidos_free_string(json_c);
    REQUIRE(parsed["mode"].as<std::string>() == "candidates");
    REQUIRE(parsed["raw_node_count"].as<int>() > 0);
    REQUIRE(parsed["candidates"].size() >= 1);
    REQUIRE(parsed["candidates"][0]["tag"].as<std::string>() == "ul");
    REQUIRE(parsed["candidates"][0]["instance_count"].as<int>() == 3);
    REQUIRE(parsed["candidates"][0]["simhash"].as<std::string>().size() == 16);
    REQUIRE_FALSE(parsed["candidates"][0]["html"].as<std::string>().empty());

    // max_output_bytes cap is respected
    eidos_distill_config_t cap_cfg = eidos_default_distill_config();
    cap_cfg.max_output_bytes = 120;
    char *capped_c = eidos_distill_html(detail_html.data(), detail_html.size(), &cap_cfg);
    REQUIRE(capped_c != nullptr);
    REQUIRE(std::string(capped_c).size() <= 120);
    eidos_free_string(capped_c);
}

// ===== Hardening additions =====

TEST_CASE("distill_dom handles empty DOMs and invalid tree handles in HTML and JSON modes", "[distiller][hardening]") {
    eidos::FlatDom empty_dom;
    eidos::StringInterner interner;
    eidos::DistillConfig hcfg;
    hcfg.format = eidos::DistillFormat::HTML;
    REQUIRE(eidos::distill_dom(empty_dom, interner, hcfg).empty());

    eidos::DistillConfig jcfg;
    jcfg.format = eidos::DistillFormat::JSON;
    const std::string empty_json = eidos::distill_dom(empty_dom, interner, jcfg);
    const auto parsed = jsoncons::json::parse(empty_json);
    REQUIRE(parsed["mode"].as<std::string>() == "empty");
    REQUIRE(parsed["raw_node_count"].as<int>() == 0);
    REQUIRE(parsed["candidates"].is_array());
    REQUIRE(parsed["candidates"].empty());

    REQUIRE(eidos_distill_tree(nullptr, nullptr) == nullptr);
}

TEST_CASE("distill_dom prunes non-content subtrees and filters attributes by allowlist and length", "[distiller][hardening]") {
    const std::string long_data(65, 'z');
    const std::string ok_data(64, 'k');
    const std::string html =
        "<html><head><title>T</title><meta name=\"x\" content=\"y\"><link rel=\"stylesheet\" href=\"a.css\"></head>"
        "<body>"
        "<iframe src=\"/frame\"></iframe>"
        "<svg><path d=\"M0 0\"/></svg>"
        "<noscript>nojs</noscript>"
        "<template><p>tpl</p></template>"
        "<main>"
        "  <a id=\"lnk\" href=\"/go\" title=\"Go &amp; See\" onclick=\"evil()\" style=\"color:red\" "
        "     data-ok=\"" + ok_data + "\" data-empty=\"\" data-toolong=\"" + long_data + "\">Click &lt;Here&gt;</a>"
        "</main>"
        "</body></html>";

    char *out_c = eidos_distill_html(html.data(), html.size(), nullptr);
    REQUIRE(out_c != nullptr);
    const std::string out(out_c);
    eidos_free_string(out_c);

    for (const char *pruned : {"<head", "<meta", "<link", "<iframe", "<svg", "<path", "<noscript", "<template"}) {
        INFO("pruned tag: " << pruned);
        REQUIRE(out.find(pruned) == std::string::npos);
    }
    REQUIRE(out.find("id=\"lnk\"") != std::string::npos);
    REQUIRE(out.find("href=\"/go\"") != std::string::npos);
    REQUIRE(out.find("title=\"Go &amp; See\"") != std::string::npos);
    REQUIRE(out.find("data-ok=\"" + ok_data + "\"") != std::string::npos);

    REQUIRE(out.find("onclick=") == std::string::npos);
    REQUIRE(out.find("style=") == std::string::npos);
    REQUIRE(out.find("data-empty=") == std::string::npos);
    REQUIRE(out.find("data-toolong=") == std::string::npos);
    REQUIRE(out.find("Click &lt;Here&gt;") != std::string::npos);
}

TEST_CASE("distill_dom respects ignore_hashed_classes=false, max_text_chars=0, and max_instances_per_container=0", "[distiller][hardening]") {
    const std::string long_text(200, 'a');
    std::string html = "<html><body><section class=\"list\">";
    for (int i = 0; i < 5; ++i) {
        html += "<div class=\"card css-1a2b3c4\"><span>" + long_text + "</span></div>";
    }
    html += "</section></body></html>";

    eidos_distill_config_t cfg = eidos_default_distill_config();
    cfg.ignore_hashed_classes = false;
    cfg.max_text_chars = 0; // disable truncation
    cfg.max_instances_per_container = 0;

    char *zero_inst_c = eidos_distill_html(html.data(), html.size(), &cfg);
    REQUIRE(zero_inst_c != nullptr);
    const std::string zero_inst(zero_inst_c);
    eidos_free_string(zero_inst_c);
    REQUIRE(zero_inst.find("<!-- ... 5 more similar items ... -->") != std::string::npos);
    REQUIRE(zero_inst.find(long_text) == std::string::npos);

    cfg.max_instances_per_container = 1;
    char *one_inst_c = eidos_distill_html(html.data(), html.size(), &cfg);
    REQUIRE(one_inst_c != nullptr);
    const std::string one_inst(one_inst_c);
    eidos_free_string(one_inst_c);
    REQUIRE(one_inst.find("css-1a2b3c4") != std::string::npos);
    REQUIRE(one_inst.find(long_text) != std::string::npos);
    REQUIRE(one_inst.find(long_text + "...") == std::string::npos);
    REQUIRE(one_inst.find("<!-- ... 4 more similar items ... -->") != std::string::npos);
}

TEST_CASE("distill_dom respects top_k_containers across multiple distinct lists", "[distiller][hardening]") {
    const std::string html =
        "<html><body>"
        "<nav class=\"menu\"><ul>"
        "  <li><a href=\"/1\">Home</a></li>"
        "  <li><a href=\"/2\">Docs</a></li>"
        "  <li><a href=\"/3\">Blog</a></li>"
        "</ul></nav>"
        "<section class=\"catalog\">"
        "  <article class=\"item\"><h2>Alpha</h2><span class=\"price\">$10</span><p>Desc A</p></article>"
        "  <article class=\"item\"><h2>Beta</h2><span class=\"price\">$20</span><p>Desc B</p></article>"
        "  <article class=\"item\"><h2>Gamma</h2><span class=\"price\">$30</span><p>Desc C</p></article>"
        "</section>"
        "</body></html>";

    eidos_distill_config_t cfg1 = eidos_default_distill_config();
    cfg1.top_k_containers = 1;
    cfg1.format = EIDOS_DISTILL_JSON;
    char *j1_c = eidos_distill_html(html.data(), html.size(), &cfg1);
    REQUIRE(j1_c != nullptr);
    const auto j1 = jsoncons::json::parse(j1_c);
    eidos_free_string(j1_c);
    REQUIRE(j1["candidates"].size() == 1);
    REQUIRE(j1["candidates"][0]["tag"].as<std::string>() == "section");

    eidos_distill_config_t cfg2 = cfg1;
    cfg2.top_k_containers = 2;
    char *j2_c = eidos_distill_html(html.data(), html.size(), &cfg2);
    REQUIRE(j2_c != nullptr);
    const auto j2 = jsoncons::json::parse(j2_c);
    eidos_free_string(j2_c);
    REQUIRE(j2["candidates"].size() == 2);

    cfg2.format = EIDOS_DISTILL_HTML;
    char *h2_c = eidos_distill_html(html.data(), html.size(), &cfg2);
    REQUIRE(h2_c != nullptr);
    const std::string h2(h2_c);
    eidos_free_string(h2_c);
    REQUIRE(h2.find("<section class=\"catalog\">") != std::string::npos);
    REQUIRE(h2.find("<ul>") != std::string::npos);
}

TEST_CASE("Distiller handles empty, whitespace-only, and script-only documents cleanly", "[distiller][adversarial]") {
    eidos_distill_config_t cfg = eidos_default_distill_config();
    cfg.format = EIDOS_DISTILL_JSON;
    REQUIRE(eidos_distill_html("", 0, &cfg) == nullptr);
    REQUIRE(eidos_distill_html(nullptr, 0, &cfg) == nullptr);
    REQUIRE(eidos_distill_html("   \n\t ", 6, &cfg) == nullptr);

    const std::string script_only = "<html><head><script>1+1</script><style>a{}</style></head><body></body></html>";
    {
        char *out = eidos_distill_html(script_only.data(), script_only.size(), &cfg);
        REQUIRE(out != nullptr);
        const auto parsed = jsoncons::json::parse(out);
        eidos_free_string(out);
        REQUIRE(parsed.contains("candidates"));
    }

    cfg.format = EIDOS_DISTILL_HTML;
    REQUIRE(eidos_distill_html("", 0, &cfg) == nullptr);
}
