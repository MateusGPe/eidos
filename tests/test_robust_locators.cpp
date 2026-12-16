#include <catch2/catch_test_macros.hpp>

#include "eidos.h"
#include "model.hpp"

#include <jsoncons/json.hpp>

#include <string>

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
