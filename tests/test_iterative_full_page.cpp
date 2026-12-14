#include <catch2/catch_test_macros.hpp>

#include "eidos.h"

#include <jsoncons/json.hpp>

#include <cstring>
#include <string>
#include <vector>

namespace {

std::string take_cstr(char *p) {
    if (!p) return {};
    std::string s(p);
    eidos_free_string(p);
    return s;
}

} // namespace

TEST_CASE("Iterative full-page option defaults to false", "[iterative_full_page]") {
    const eidos_config_t cfg = eidos_default_config();
    REQUIRE(cfg.enable_iterative_full_page == false);
}

TEST_CASE("Iterative full-page preserves head metadata, multiple regions, and emits full template", "[iterative_full_page]") {
    const std::string doc1 = R"HTML(<!doctype html>
<html>
<head>
  <title>Catalog Page One - Widgets</title>
  <meta name="description" content="Best widgets on page one">
</head>
<body>
  <header>
    <nav>
      <ul class="nav-links">
        <li><a href="/home">Home</a></li>
        <li><a href="/deals">Deals</a></li>
        <li><a href="/about">About</a></li>
      </ul>
    </nav>
  </header>
  <main>
    <h1>Featured Widgets</h1>
    <ul class="products">
      <li class="product-card"><span class="name">Alpha Widget</span><span class="price">$10.00</span></li>
      <li class="product-card"><span class="name">Beta Widget</span><span class="price">$20.00</span></li>
      <li class="product-card"><span class="name">Gamma Widget</span><span class="price">$30.00</span></li>
    </ul>
  </main>
  <footer><p>Copyright 2026</p></footer>
</body>
</html>)HTML";

    const std::string doc2 = R"HTML(<!doctype html>
<html>
<head>
  <title>Catalog Page Two - Gadgets</title>
  <meta name="description" content="Best gadgets on page two">
</head>
<body>
  <header>
    <nav>
      <ul class="nav-links">
        <li><a href="/home2">Home 2</a></li>
        <li><a href="/deals2">Deals 2</a></li>
        <li><a href="/contact">Contact</a></li>
      </ul>
    </nav>
  </header>
  <main>
    <h1>Featured Gadgets</h1>
    <ul class="products">
      <li class="product-card"><span class="name">Delta Gadget</span><span class="price">$40.00</span></li>
      <li class="product-card"><span class="name">Epsilon Gadget</span><span class="price">$50.00</span></li>
      <li class="product-card"><span class="name">Zeta Gadget</span><span class="price">$60.00</span></li>
    </ul>
  </main>
  <footer><p>Copyright 2026</p></footer>
</body>
</html>)HTML";

    const char *htmls[2] = {doc1.c_str(), doc2.c_str()};
    const size_t lens[2] = {doc1.size(), doc2.size()};

    eidos_config_t cfg = eidos_default_config();
    cfg.enable_iterative_full_page = true;

    eidos_model_t *model = eidos_fit_html(htmls, lens, 2, &cfg);
    REQUIRE(model != nullptr);

    // 1. Extraction includes page-level <title>/<meta> slots AND repeating regions
    const std::string extracted_str = take_cstr(eidos_extract_html_json(model, doc1.c_str(), doc1.size()));
    REQUIRE(!extracted_str.empty());
    const auto extracted = jsoncons::json::parse(extracted_str);
    REQUIRE(extracted.contains("records"));
    REQUIRE(extracted["records"].size() == 1);

    const std::string rec_dump = extracted["records"][0].to_string();
    REQUIRE(rec_dump.find("Catalog Page One - Widgets") != std::string::npos);
    REQUIRE(rec_dump.find("Best widgets on page one") != std::string::npos);

    REQUIRE(extracted.contains("regions"));
    REQUIRE(extracted["regions"].size() >= 2);
    const std::string regions_dump = extracted["regions"].to_string();
    REQUIRE(regions_dump.find("Alpha Widget") != std::string::npos);
    REQUIRE(regions_dump.find("Home") != std::string::npos);

    // 2. Template emission renders full page skeleton with spliced region loops
    const std::string jinja_tpl = take_cstr(eidos_emit_template(model, EIDOS_TEMPLATE_JINJA2));
    REQUIRE(jinja_tpl.find("<head") != std::string::npos);
    REQUIRE(jinja_tpl.find("<title") != std::string::npos);
    REQUIRE(jinja_tpl.find("<meta") != std::string::npos);
    REQUIRE(jinja_tpl.find("<body") != std::string::npos);
    REQUIRE(jinja_tpl.find("{% for item in regions.") != std::string::npos);

    const std::string mustache_tpl = take_cstr(eidos_emit_template(model, EIDOS_TEMPLATE_MUSTACHE));
    REQUIRE(mustache_tpl.find("<head") != std::string::npos);
    REQUIRE(mustache_tpl.find("{{#regions.") != std::string::npos);

    // 3. Rules JSON round-trip preserves full-page template & region_ref
    const std::string rules_json = take_cstr(eidos_save_rules_json(model));
    REQUIRE(!rules_json.empty());
    eidos_model_t *reloaded = eidos_load_rules_json(rules_json.c_str(), rules_json.size());
    REQUIRE(reloaded != nullptr);

    const std::string jinja_reloaded = take_cstr(eidos_emit_template(reloaded, EIDOS_TEMPLATE_JINJA2));
    REQUIRE(jinja_reloaded == jinja_tpl);

    const std::string extracted_reloaded = take_cstr(eidos_extract_html_json(reloaded, doc2.c_str(), doc2.size()));
    REQUIRE(extracted_reloaded.find("Catalog Page Two - Gadgets") != std::string::npos);
    REQUIRE(extracted_reloaded.find("Delta Gadget") != std::string::npos);

    eidos_free_model(reloaded);
    eidos_free_model(model);
}

TEST_CASE("Iterative full-page handles single document and empty head gracefully", "[iterative_full_page]") {
    const std::string doc = R"HTML(<html><head></head><body>
      <ul class="items">
        <li>One</li><li>Two</li><li>Three</li>
      </ul>
    </body></html>)HTML";

    const char *htmls[1] = {doc.c_str()};
    const size_t lens[1] = {doc.size()};

    eidos_config_t cfg = eidos_default_config();
    cfg.enable_iterative_full_page = true;

    eidos_model_t *model = eidos_fit_html(htmls, lens, 1, &cfg);
    REQUIRE(model != nullptr);

    const std::string extracted = take_cstr(eidos_extract_html_json(model, doc.c_str(), doc.size()));
    REQUIRE(!extracted.empty());
    REQUIRE(extracted.find("One") != std::string::npos);

    const std::string tpl = take_cstr(eidos_emit_template(model, EIDOS_TEMPLATE_JINJA2));
    REQUIRE(tpl.find("<body") != std::string::npos);

    eidos_free_model(model);
}
