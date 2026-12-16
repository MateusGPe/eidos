#include <catch2/catch_test_macros.hpp>

#include "eidos.h"
#include "model.hpp"

#include <jsoncons/json.hpp>

#include <string>

TEST_CASE("EXALG / Trinity: multi-page template induction isolates variable slots across pages", "[exalg][trinity][multipage]") {
    const std::string p1 = R"HTML(
        <html><body>
            <header class="site-hdr"><a href="/">Shop</a><span>Help</span></header>
            <main class="detail">
                <h1 class="prod-name">Widget Pro</h1>
                <div class="prod-price">$99.00</div>
                <div class="prod-sku">SKU-1001</div>
            </main>
            <footer class="site-ftr">Copyright 2026</footer>
        </body></html>
    )HTML";
    const std::string p2 = R"HTML(
        <html><body>
            <header class="site-hdr"><a href="/">Shop</a><span>Help</span></header>
            <main class="detail">
                <h1 class="prod-name">Gadget Mini</h1>
                <div class="prod-price">$49.50</div>
                <div class="prod-sku">SKU-2002</div>
            </main>
            <footer class="site-ftr">Copyright 2026</footer>
        </body></html>
    )HTML";
    const std::string p3 = R"HTML(
        <html><body>
            <header class="site-hdr"><a href="/">Shop</a><span>Help</span></header>
            <main class="detail">
                <h1 class="prod-name">Sensor Max</h1>
                <div class="prod-price">$149.00</div>
                <div class="prod-sku">SKU-3003</div>
            </main>
            <footer class="site-ftr">Copyright 2026</footer>
        </body></html>
    )HTML";

    eidos_config_t cfg = eidos_default_config();
    cfg.fit_mode = EIDOS_FIT_MODE_PAGE;
    cfg.enable_multipage_exalg_trinity = true;

    const char *htmls[] = {p1.c_str(), p2.c_str(), p3.c_str()};
    const size_t lens[] = {p1.size(), p2.size(), p3.size()};
    eidos_model_t *model = eidos_fit_html(htmls, lens, 3, &cfg);
    REQUIRE(model != nullptr);
    CHECK(model->compiled->enable_multipage_exalg_trinity == true);

    char *out = eidos_extract_html_json(model, p2.c_str(), p2.size());
    REQUIRE(out != nullptr);
    const auto parsed = jsoncons::json::parse(out);
    eidos_free_string(out);

    REQUIRE(parsed["records"].size() == 1);
    const auto &rec = parsed["records"][0];
    bool has_name = false;
    bool has_price = false;
    bool has_sku = false;
    for (const auto &kv : rec.object_range()) {
        const std::string v = kv.value().as<std::string>();
        if (v == "Gadget Mini") has_name = true;
        if (v == "$49.50") has_price = true;
        if (v == "SKU-2002") has_sku = true;
    }
    CHECK(has_name);
    CHECK(has_price);
    CHECK(has_sku);

    eidos_free_model(model);
}
