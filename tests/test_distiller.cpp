#include <catch2/catch_test_macros.hpp>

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
