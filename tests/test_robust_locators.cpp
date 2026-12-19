#include <catch2/catch_test_macros.hpp>

#include "eidos.h"
#include "eidos_lxq.hpp"
#include "eval/robust_locator.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"
#include "model.hpp"

#include <jsoncons/json.hpp>

#include <string>
#include <vector>

namespace {

std::string extract_json(eidos_model_t *model, const std::string &html) {
    char *json_str = eidos_extract_html_json(model, html.c_str(), html.size());
    REQUIRE(json_str != nullptr);
    std::string out(json_str);
    eidos_free_string(json_str);
    return out;
}

} // namespace

TEST_CASE("Robula+: robust locators recover container after wrapper and class drift", "[robula][locator][drift]") {
    const std::string train_html = R"HTML(
        <html><body>
            <main id="app-main">
                <section class="feed-shell" data-testid="product-grid" aria-label="Featured Products">
                    <div class="card"><h2 class="title">Alpha</h2><span class="price">$10</span></div>
                    <div class="card"><h2 class="title">Beta</h2><span class="price">$20</span></div>
                    <div class="card"><h2 class="title">Gamma</h2><span class="price">$30</span></div>
                </section>
            </main>
        </body></html>
    )HTML";

    // Drifted page: container moved into extra wrapper, class renamed, tag changed from section -> div,
    // while data-testid="product-grid" remains as a Robula+ stable attribute locator.
    const std::string drifted_html = R"HTML(
        <html><body>
            <div class="new-layout">
                <div class="inner-shell">
                    <div class="renamed-grid" data-testid="product-grid" aria-label="Featured Products">
                        <div class="card"><h2 class="title">Delta</h2><span class="price">$40</span></div>
                        <div class="card"><h2 class="title">Epsilon</h2><span class="price">$50</span></div>
                    </div>
                </div>
            </div>
        </body></html>
    )HTML";

    eidos_config_t cfg = eidos_default_config();
    cfg.enable_robust_locators = true;
    const char *htmls[] = {train_html.c_str()};
    const size_t lens[] = {train_html.size()};
    eidos_model_t *model = eidos_fit_html(htmls, lens, 1, &cfg);
    REQUIRE(model != nullptr);
    CHECK(model->compiled->enable_robust_locators == true);
    CHECK(!model->compiled->container.robust_locators.empty());

    const std::string out = extract_json(model, drifted_html);
    const auto parsed = jsoncons::json::parse(out);
    REQUIRE(parsed.contains("records"));
    REQUIRE(parsed["records"].size() == 2);

    // Round-trip via rules.json preserves robust locators
    char *rules_json = eidos_save_rules_json(model);
    REQUIRE(rules_json != nullptr);
    const std::string rules_str(rules_json);
    eidos_free_string(rules_json);

    eidos_model_t *reloaded = eidos_load_rules_json(rules_str.c_str(), rules_str.size());
    REQUIRE(reloaded != nullptr);
    CHECK(reloaded->compiled->enable_robust_locators == true);
    CHECK(reloaded->compiled->container.robust_locators.size() ==
          model->compiled->container.robust_locators.size());
    CHECK(extract_json(reloaded, drifted_html) == out);

    eidos_free_model(reloaded);
    eidos_free_model(model);
}

namespace {

uint32_t find_node_by_id_attr(
    const eidos::FlatDom &dom,
    const eidos::StringInterner &interner,
    std::string_view target_id) {
    for (uint32_t i = 0; i < dom.nodes.size(); ++i) {
        const auto &fn = dom.nodes[i];
        if (fn.kind != eidos::FlatNodeKind::ELEMENT) continue;
        for (uint16_t a = 0; a < fn.attr_span_len; ++a) {
            const auto &fa = dom.attrs[fn.attr_span_offset + a];
            if (interner.resolve(fa.name_id) == "id" && dom.attr_value_view(fa) == target_id) {
                return i;
            }
        }
    }
    return eidos::EIDOS_NO_NODE;
}

eidos::FlatDom parse_flat(
    const std::string &html,
    eidos::StringInterner &interner,
    eidos::IngestScratch &scratch) {
    Document doc;
    REQUIRE(doc.parseMemory(html));
    eidos::FlatDom flat;
    REQUIRE(eidos::ingest_document(doc, interner, flat, scratch));
    return flat;
}

} // namespace

TEST_CASE("Robula+: ephemeral IDs are rejected while stable IDs are synthesized", "[robula][locator]") {
    eidos::StringInterner interner;
    eidos::IngestScratch scratch;

    // Empty inputs return no locators
    {
        eidos::ContainerCandidate empty_cand;
        std::vector<eidos::FlatDom> empty_doms;
        CHECK(eidos::eval::synthesize_robust_locators(empty_doms, interner, empty_cand, true).empty());
    }

    // All-EIDOS_NO_NODE or out-of-range ref node returns empty
    {
        auto dom = parse_flat("<html><body><div id='x'></div></body></html>", interner, scratch);
        eidos::ContainerCandidate cand;
        cand.container_node_per_doc = {eidos::EIDOS_NO_NODE};
        CHECK(eidos::eval::synthesize_robust_locators({dom}, interner, cand, true).empty());
        cand.container_node_per_doc = {99999u};
        CHECK(eidos::eval::synthesize_robust_locators({dom}, interner, cand, true).empty());
    }

    // Numeric ephemeral ID (>=6 digits and >50% digits) is excluded; stable ID is included
    const std::string html = R"HTML(
        <html><body>
            <section id="12345678" class="list-a">
                <div class="row">One</div>
                <div class="row">Two</div>
            </section>
            <section id="catalog-root" class="list-b">
                <h2>Featured Items</h2>
                <div class="row">Three</div>
            </section>
        </body></html>
    )HTML";
    auto dom = parse_flat(html, interner, scratch);
    const uint32_t eph_idx = find_node_by_id_attr(dom, interner, "12345678");
    const uint32_t stable_idx = find_node_by_id_attr(dom, interner, "catalog-root");
    REQUIRE(eph_idx != eidos::EIDOS_NO_NODE);
    REQUIRE(stable_idx != eidos::EIDOS_NO_NODE);

    {
        eidos::ContainerCandidate cand;
        cand.container_node_per_doc = {eph_idx};
        const auto locs = eidos::eval::synthesize_robust_locators({dom}, interner, cand, true);
        for (const auto &l : locs) {
            CHECK(l.required_id != "12345678");
        }
    }

    {
        eidos::ContainerCandidate cand;
        cand.container_node_per_doc = {stable_idx};
        const auto locs = eidos::eval::synthesize_robust_locators({dom}, interner, cand, true);
        REQUIRE(!locs.empty());
        CHECK(locs.front().required_id == "catalog-root");
        CHECK(locs.front().specificity_score == 100);

        bool saw_landmark = false;
        for (const auto &l : locs) {
            if (l.landmark_text == "Featured Items") {
                saw_landmark = true;
            }
        }
        CHECK(saw_landmark);
    }

    // Very long ID (>64 chars) is treated as ephemeral; heading >80 chars ignored
    const std::string long_id(70, 'a');
    const std::string long_heading(90, 'H');
    const std::string html_long =
        "<html><body><section id=\"" + long_id + "\"><h3>" + long_heading +
        "</h3><div>Item</div></section></body></html>";
    auto dom_long = parse_flat(html_long, interner, scratch);
    const uint32_t long_idx = find_node_by_id_attr(dom_long, interner, long_id);
    REQUIRE(long_idx != eidos::EIDOS_NO_NODE);
    {
        eidos::ContainerCandidate cand;
        cand.container_node_per_doc = {long_idx};
        const auto locs = eidos::eval::synthesize_robust_locators({dom_long}, interner, cand, true);
        CHECK(locs.empty());
    }
}

TEST_CASE("Robula+: locate_via_robust_locators matches landmark, nth_of_type, and returns EIDOS_NO_NODE on miss", "[robula][locator]") {
    eidos::StringInterner interner;
    eidos::IngestScratch scratch;
    const std::string html = R"HTML(
        <html><body>
            <section id="s1"><h2>First</h2><div>A</div></section>
            <section id="s2"><h2>Second</h2><div>B</div></section>
        </body></html>
    )HTML";
    auto dom = parse_flat(html, interner, scratch);
    const uint32_t s2_idx = find_node_by_id_attr(dom, interner, "s2");
    REQUIRE(s2_idx != eidos::EIDOS_NO_NODE);

    // Miss returns EIDOS_NO_NODE
    {
        eidos::CompiledModel model;
        eidos::RobustLocatorCandidate miss;
        miss.tag_name = "section";
        miss.required_id = "does-not-exist";
        model.container.robust_locators.push_back(miss);
        CHECK(eidos::eval::locate_via_robust_locators(model, dom, interner) == eidos::EIDOS_NO_NODE);
    }

    // Match by landmark text
    {
        eidos::CompiledModel model;
        eidos::RobustLocatorCandidate lm;
        lm.tag_name = "section";
        lm.landmark_text = "Second";
        model.container.robust_locators.push_back(lm);
        CHECK(eidos::eval::locate_via_robust_locators(model, dom, interner) == s2_idx);
    }

    // Match by nth_of_type
    {
        eidos::CompiledModel model;
        eidos::RobustLocatorCandidate nth;
        nth.tag_name = "section";
        nth.nth_of_type = 2;
        model.container.robust_locators.push_back(nth);
        CHECK(eidos::eval::locate_via_robust_locators(model, dom, interner) == s2_idx);

        model.container.robust_locators[0].nth_of_type = 3;
        CHECK(eidos::eval::locate_via_robust_locators(model, dom, interner) == eidos::EIDOS_NO_NODE);
    }

    // Landmark mismatch falls through cleanly
    {
        eidos::CompiledModel model;
        eidos::RobustLocatorCandidate lm;
        lm.tag_name = "section";
        lm.landmark_text = "Nonexistent Heading";
        model.container.robust_locators.push_back(lm);
        CHECK(eidos::eval::locate_via_robust_locators(model, dom, interner) == eidos::EIDOS_NO_NODE);
    }
}
