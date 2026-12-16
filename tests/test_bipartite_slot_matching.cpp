#include <catch2/catch_test_macros.hpp>

#include "eidos.h"
#include "model.hpp"

#include <jsoncons/json.hpp>

#include <string>

TEST_CASE("Bipartite slot matching: recovers mutated/reordered slots at extraction time", "[bipartite][drift]") {
    const std::string train_html = R"HTML(
        <div class="catalog">
            <div class="item">
                <h2 class="title">Alpha</h2>
                <span class="badge">NEW</span>
                <span class="price">$10.00</span>
            </div>
            <div class="item">
                <h2 class="title">Beta</h2>
                <span class="badge">SALE</span>
                <span class="price">$20.00</span>
            </div>
            <div class="item">
                <h2 class="title">Gamma</h2>
                <span class="badge">HOT</span>
                <span class="price">$30.00</span>
            </div>
        </div>
    )HTML";

    // Mutated extraction DOM: an extra promo <div class="promo"> is injected before title,
    // and price/badge are reordered inside the item.
    const std::string mutated_html = R"HTML(
        <div class="catalog">
            <div class="item">
                <div class="promo">Flash</div>
                <span class="price">$40.00</span>
                <h2 class="title">Delta</h2>
                <span class="badge">TOP</span>
            </div>
            <div class="item">
                <div class="promo">Deal</div>
                <span class="price">$50.00</span>
                <h2 class="title">Epsilon</h2>
                <span class="badge">VIP</span>
            </div>
        </div>
    )HTML";

    eidos_config_t cfg = eidos_default_config();
    const char *htmls[] = {train_html.c_str()};
    const size_t lens[] = {train_html.size()};
    eidos_model_t *model = eidos_fit_html(htmls, lens, 1, &cfg);
    REQUIRE(model != nullptr);

    // Without bipartite matching, greedy positional alignment misses reordered slots
    eidos_extract_options_t opts_off = eidos_default_extract_options();
    opts_off.enable_bipartite_slot_matching = false;
    char *json_off = eidos_extract_html_with_options(model, mutated_html.c_str(), mutated_html.size(), &opts_off);
    REQUIRE(json_off != nullptr);
    const auto parsed_off = jsoncons::json::parse(json_off);
    eidos_free_string(json_off);

    // With bipartite matching enabled in extract options, all 3 slots are recovered on both records
    eidos_extract_options_t opts_on = eidos_default_extract_options();
    opts_on.enable_bipartite_slot_matching = true;
    char *json_on = eidos_extract_html_with_options(model, mutated_html.c_str(), mutated_html.size(), &opts_on);
    REQUIRE(json_on != nullptr);
    const auto parsed_on = jsoncons::json::parse(json_on);
    eidos_free_string(json_on);

    REQUIRE(parsed_on["records"].size() == 2);
    for (const auto &rec : parsed_on["records"].array_range()) {
        CHECK(rec.size() == 3);
        bool has_price = false;
        bool has_title = false;
        bool has_badge = false;
        for (const auto &kv : rec.object_range()) {
            const std::string v = kv.value().as<std::string>();
            if (v.find('$') != std::string::npos) has_price = true;
            if (v == "Delta" || v == "Epsilon") has_title = true;
            if (v == "TOP" || v == "VIP") has_badge = true;
        }
        CHECK(has_price);
        CHECK(has_title);
        CHECK(has_badge);
    }
    CHECK(parsed_on["records"][0].size() >= parsed_off["records"][0].size());

    eidos_free_model(model);
}
