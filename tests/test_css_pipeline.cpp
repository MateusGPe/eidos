#ifdef EIDOS_HAS_CSS_SIGNATURES

#include "eidos.h"
#include "eidos_css.h"
#include "eidos_css.hpp"

#include <catch2/catch_test_macros.hpp>
#include <jsoncons/json.hpp>

#include <string>
#include <vector>

namespace {

std::string make_train_html_hashed_v1() {
    return R"html(
        <html><head><style>
            .sc-a1b2c3 { display: flex; padding: 12px; border: 1px solid #ddd; margin-bottom: 8px; }
            .sc-t9u8v7 { font-size: 18px; font-weight: 700; color: #111; }
            .sc-p4q5r6 { color: #0a7; font-weight: 600; }
        </style></head>
        <body>
            <main>
                <div class="catalog">
                    <article class="sc-a1b2c3">
                        <h2 class="sc-t9u8v7">Alpha Widget</h2>
                        <span class="sc-p4q5r6">$19.99</span>
                    </article>
                    <article class="sc-a1b2c3">
                        <h2 class="sc-t9u8v7">Beta Widget</h2>
                        <span class="sc-p4q5r6">$29.99</span>
                    </article>
                    <article class="sc-a1b2c3">
                        <h2 class="sc-t9u8v7">Gamma Widget</h2>
                        <span class="sc-p4q5r6">$39.99</span>
                    </article>
                </div>
            </main>
        </body></html>
    )html";
}

std::string make_test_html_hashed_v2() {
    return R"html(
        <html><head><style>
            .sc-z9y8x7 { margin-bottom: 8px; border: 1px solid #ddd; padding: 12px; display: flex; }
            .sc-m1n2o3 { color: #111; font-weight: 700; font-size: 18px; }
            .sc-k7l8m9 { font-weight: 600; color: #0a7; }
        </style></head>
        <body>
            <main>
                <div class="catalog">
                    <article class="sc-z9y8x7">
                        <h2 class="sc-m1n2o3">Delta Gadget</h2>
                        <span class="sc-k7l8m9">$49.99</span>
                    </article>
                    <article class="sc-z9y8x7">
                        <h2 class="sc-m1n2o3">Epsilon Gadget</h2>
                        <span class="sc-k7l8m9">$59.99</span>
                    </article>
                </div>
            </main>
        </body></html>
    )html";
}

} // namespace

TEST_CASE("CSS canonicalization enables fit + extract across renamed hashed classes", "[css][pipeline]") {
    const std::string train_html = make_train_html_hashed_v1();
    const std::string test_html = make_test_html_hashed_v2();

    const char *docs[] = {train_html.c_str()};
    const size_t lens[] = {train_html.size()};

    eidos_config_t cfg = eidos_default_config();
    cfg.enable_css_canonicalization = true;

    eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(model != nullptr);

    // Rules JSON round-trip must preserve CSS store and canonicalization behavior
    char *rules_raw = eidos_save_rules_json(model);
    REQUIRE(rules_raw != nullptr);
    const std::string rules_json(rules_raw);
    eidos_free_string(rules_raw);

    const auto rules_parsed = jsoncons::json::parse(rules_json);
    REQUIRE(rules_parsed.contains("css_canonicalization"));
    CHECK(rules_parsed["css_canonicalization"]["enabled"].as<bool>());

    eidos_model_t *reloaded = eidos_load_rules_json(rules_json.data(), rules_json.size());
    REQUIRE(reloaded != nullptr);

    char *extracted_raw = eidos_extract_html_json(reloaded, test_html.data(), test_html.size());
    REQUIRE(extracted_raw != nullptr);
    const std::string extracted_json(extracted_raw);
    eidos_free_string(extracted_raw);

    const auto res = jsoncons::json::parse(extracted_json);
    REQUIRE(res.contains("records"));
    REQUIRE(res["records"].size() == 2);

    // xsel2 export must not leak synthetic eidos-css: tokens
    char *xsel2_raw = eidos_export_xsel2_spec(reloaded);
    REQUIRE(xsel2_raw != nullptr);
    const std::string xsel2(xsel2_raw);
    eidos_free_string(xsel2_raw);
    CHECK(xsel2.find("eidos-css:") == std::string::npos);

    eidos_free_model(reloaded);
    eidos_free_model(model);
}

TEST_CASE("eidos_extract_html_with_options accepts external CSS buffers", "[css][pipeline]") {
    const std::string train_css = R"css(
        .a { display: grid; gap: 6px; padding: 10px; }
        .b { font-weight: bold; color: #333; }
    )css";
    const std::string train_html = R"html(
        <html><body><ul>
            <li class="a"><span class="b">Row 1</span></li>
            <li class="a"><span class="b">Row 2</span></li>
            <li class="a"><span class="b">Row 3</span></li>
        </ul></body></html>
    )html";

    const std::string test_css = R"css(
        .x { padding: 10px; gap: 6px; display: grid; }
        .y { color: #333; font-weight: bold; }
    )css";
    const std::string test_html = R"html(
        <html><body><ul>
            <li class="x"><span class="y">New 1</span></li>
            <li class="x"><span class="y">New 2</span></li>
        </ul></body></html>
    )html";

    const char *docs[] = {train_html.c_str()};
    const size_t lens[] = {train_html.size()};
    const char *train_css_bufs[] = {train_css.c_str()};
    const size_t train_css_lens[] = {train_css.size()};

    eidos_config_t cfg = eidos_default_config();
    // Auto-enabled when css_buffers_count > 0
    cfg.css_buffers = train_css_bufs;
    cfg.css_lens = train_css_lens;
    cfg.css_buffers_count = 1;

    eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(model != nullptr);

    const char *test_css_bufs[] = {test_css.c_str()};
    const size_t test_css_lens[] = {test_css.size()};
    eidos_extract_options_t opts = eidos_default_extract_options();
    opts.css_buffers = test_css_bufs;
    opts.css_lens = test_css_lens;
    opts.css_buffers_count = 1;

    char *out_raw = eidos_extract_html_with_options(model, test_html.data(), test_html.size(), &opts);
    REQUIRE(out_raw != nullptr);
    const auto res = jsoncons::json::parse(out_raw);
    eidos_free_string(out_raw);

    REQUIRE(res.contains("records"));
    REQUIRE(res["records"].size() == 2);

    eidos_free_model(model);
}

TEST_CASE("eidos_distill_html canonicalizes CSS classes when enabled", "[css][pipeline]") {
    const std::string html = make_train_html_hashed_v1();
    eidos_distill_config_t dcfg = eidos_default_distill_config();
    dcfg.enable_css_canonicalization = true;

    char *distilled_raw = eidos_distill_html(html.data(), html.size(), &dcfg);
    REQUIRE(distilled_raw != nullptr);
    const std::string distilled(distilled_raw);
    eidos_free_string(distilled_raw);

    CHECK(distilled.find("eidos-css:") != std::string::npos);
}

TEST_CASE("CSS pipeline integration handles adversarial null/empty CSS buffers safely", "[css][pipeline][adversarial]") {
    const std::string html = make_train_html_hashed_v1();
    const char *docs[] = {html.c_str()};
    const size_t lens[] = {html.size()};

    eidos_config_t cfg = eidos_default_config();
    cfg.enable_css_canonicalization = true;
    cfg.css_buffers = nullptr;
    cfg.css_lens = nullptr;
    cfg.css_buffers_count = 2; // Mismatched count with nullptr must not crash

    eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(model != nullptr);

    eidos_extract_options_t opts = eidos_default_extract_options();
    opts.css_buffers = nullptr;
    opts.css_lens = nullptr;
    opts.css_buffers_count = 2;
    char *out = eidos_extract_html_with_options(model, html.data(), html.size(), &opts);
    REQUIRE(out != nullptr);
    eidos_free_string(out);

    eidos_free_model(model);
}

TEST_CASE("CSS pipeline handles !important cascade, @supports/@layer, and malformed rules", "[css][pipeline][edge]") {
    const std::string css = R"(
        .card { color: red !important; padding: 8px; }
        .card { color: blue; padding: 16px; }
        @supports (display: grid) {
            .grid-box { display: grid; gap: 12px; }
        }
        @layer components {
            .btn-prim { background: #0055ff; border-radius: 4px; }
        }
        .broken { color: ; : 10px;
    )";
    const std::string html = R"(<html><body><div class="card grid-box btn-prim">Hi</div></body></html>)";
    const char *csss[] = {css.c_str()};
    const size_t clens[] = {css.size()};
    const char *htmls[] = {html.c_str()};
    const size_t hlens[] = {html.size()};

    eidos_css_config_t cfg = eidos_css_default_config();
    eidos_css_store_t *store = eidos_css_analyze(csss, clens, 1, htmls, hlens, 1, nullptr, &cfg);
    REQUIRE(store != nullptr);

    char *json_str = eidos_css_export_json(store);
    REQUIRE(json_str != nullptr);
    const std::string js(json_str);
    eidos_css_free_string(json_str);
    REQUIRE(js.find("card") != std::string::npos);
    REQUIRE(js.find("red") != std::string::npos);
    eidos_css_store_free(store);
}

#endif
