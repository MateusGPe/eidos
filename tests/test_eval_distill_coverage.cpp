#include <catch2/catch_test_macros.hpp>

#include "distiller.hpp"
#include "eidos.h"
#include "eval/anchor_locator.hpp"
#include "eval/record_extractor.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"
#include "model.hpp"
#include <Document.h>

#include <string>

namespace {
std::string distill_html_helper(const std::string &html, eidos_distill_format_t fmt) {
    eidos_distill_config_t cfg = eidos_default_distill_config();
    cfg.format = fmt;
    char *res = eidos_distill_html(html.c_str(), html.size(), &cfg);
    if (res == nullptr) {
        return {};
    }
    std::string out(res);
    eidos_free_string(res);
    return out;
}
} // namespace

TEST_CASE("Distiller coverage: OVERLAY_HTML with and without MDR candidates",
          "[distiller][coverage]") {
    // 1. No repeating MDR candidates -> empty-state overlay message
    const std::string empty_html = "<html><body><h1>Just a title</h1><p>One paragraph.</p></body></html>";
    const std::string empty_overlay = distill_html_helper(empty_html, EIDOS_DISTILL_OVERLAY_HTML);
    CHECK(empty_overlay.find("Eidos MDR Distill Overlay") != std::string::npos);
    CHECK(empty_overlay.find("No repeating MDR candidate containers detected.") != std::string::npos);
    CHECK(empty_overlay.find("</body></html>") != std::string::npos);

    // 2. Repeating MDR candidates -> candidate badge + instances + stride
    const std::string list_html =
        "<html><body><ul class=\"products\">"
        "<li class=\"card\"><h2 class=\"name\">Item One</h2><span class=\"price\">$10</span></li>"
        "<li class=\"card\"><h2 class=\"name\">Item Two</h2><span class=\"price\">$20</span></li>"
        "<li class=\"card\"><h2 class=\"name\">Item Three</h2><span class=\"price\">$30</span></li>"
        "<li class=\"card\"><h2 class=\"name\">Item Four</h2><span class=\"price\">$40</span></li>"
        "</ul></body></html>";
    const std::string list_overlay = distill_html_helper(list_html, EIDOS_DISTILL_OVERLAY_HTML);
    CHECK(list_overlay.find("Candidate #0") != std::string::npos);
    CHECK(list_overlay.find("instances:") != std::string::npos);
    CHECK(list_overlay.find("stride:") != std::string::npos);
    CHECK(list_overlay.find("</body></html>") != std::string::npos);

    // 3. Empty HTML
    CHECK(distill_html_helper("", EIDOS_DISTILL_HTML).empty());
}

TEST_CASE("Eval coverage: anchor_locator sibling_index_fallback & attr-only landmark",
          "[eval][anchor_locator][coverage]") {
    const std::string html =
        "<html><body>"
        "<section class=\"box\"><div class=\"row\"><span class=\"t\">First</span></div></section>"
        "<section class=\"box\"><div class=\"row\"><span class=\"t\">Second</span></div>"
        "<span id=\"marker\" data-role=\"catalog-anchor\"></span></section>"
        "</body></html>";

    Document doc;
    REQUIRE(doc.parseMemory(html));
    eidos::StringInterner interner;
    eidos::FlatDom dom;
    REQUIRE(eidos::ingest_document(doc, interner, dom));

    // Sibling index fallback selects the second <section class="box">
    eidos::CompiledModel model;
    model.is_doc_root_fallback = true;
    eidos::AnchorStep step;
    step.tag_name = "section";
    step.required_classes = {"box"};
    step.sibling_index_fallback = 1;
    model.container.anchor_path.push_back(step);

    auto res = eidos::eval::locate_container_detailed(model, dom, interner);
    CHECK(res.matched_via_anchor);
    CHECK(res.container_idx != eidos::EIDOS_NO_NODE);

    // Bottom-up attribute-only landmark anchoring (lm.text empty, attr_name/value set)
    eidos::CompiledModel lm_model;
    lm_model.is_doc_root_fallback = true;
    lm_model.enable_landmark_anchoring = true;
    lm_model.container.landmark.valid = true;
    lm_model.container.landmark.tag_name = "span";
    lm_model.container.landmark.required_id = "marker";
    lm_model.container.landmark.attr_name = "data-role";
    lm_model.container.landmark.attr_value = "catalog-anchor";
    lm_model.container.landmark.lca_up_steps = 1;
    lm_model.record_schema.tag_name = "div";
    lm_model.record_schema.static_classes = {"row"};

    auto lm_res = eidos::eval::locate_container_detailed(lm_model, dom, interner);
    CHECK(lm_res.container_idx != eidos::EIDOS_NO_NODE);
    CHECK(interner.resolve(dom.nodes[lm_res.container_idx].tag_id) == "section");
}
