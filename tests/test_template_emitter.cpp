#include <catch2/catch_test_macros.hpp>

#include "eidos.h"
#include "jinja2_test_helper.hpp"
#include <jsoncons/json.hpp>

#include <string>

TEST_CASE("Template emitter synthesizes Jinja2 and Mustache with round-trip DOM fidelity", "[template]") {
    const std::string train_html =
        "<section class=\"products\">"
        "  <article class=\"card\">"
        "    <img class=\"thumb\" src=\"/img/1.png\" alt=\"Keyboard\">"
        "    <h2 class=\"title\">Keyboard</h2>"
        "    <ul class=\"tags\"><li>Mechanical</li><li>RGB</li></ul>"
        "    <span class=\"price\">$99.00</span>"
        "    <a class=\"buy\" href=\"/p/1\">Add to Cart</a>"
        "  </article>"
        "  <article class=\"card featured\">"
        "    <img class=\"thumb\" src=\"/img/2.png\" alt=\"Mouse\">"
        "    <h2 class=\"title\">Mouse</h2>"
        "    <span class=\"badge\">Sale</span>"
        "    <ul class=\"tags\"><li>Wireless</li></ul>"
        "    <span class=\"price\">$49.00</span>"
        "    <a class=\"buy\" href=\"/p/2\">Add to Cart</a>"
        "  </article>"
        "</section>";

    const char *docs[] = {train_html.data()};
    const size_t lens[] = {train_html.size()};
    const eidos_config_t cfg = eidos_default_config();

    eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(model != nullptr);

    char *j2_c = eidos_emit_template(model, EIDOS_TEMPLATE_JINJA2);
    char *ms_c = eidos_emit_template(model, EIDOS_TEMPLATE_MUSTACHE);
    REQUIRE(j2_c != nullptr);
    REQUIRE(ms_c != nullptr);

    const std::string jinja2(j2_c);
    const std::string mustache(ms_c);
    eidos_free_string(j2_c);
    eidos_free_string(ms_c);

    // Structural Jinja2 syntax checks
    REQUIRE(jinja2.find("{% for item in records %}") != std::string::npos);
    REQUIRE(jinja2.find("{% endfor %}") != std::string::npos);
    REQUIRE(jinja2.find("{% if item.badge %}") != std::string::npos);
    REQUIRE(jinja2.find("{% for sub in item.tags %}") != std::string::npos);
    REQUIRE(jinja2.find("Add to Cart") != std::string::npos);
    REQUIRE(jinja2.find("</img>") == std::string::npos);

    // Structural Mustache syntax checks
    REQUIRE(mustache.find("{{#records}}") != std::string::npos);
    REQUIRE(mustache.find("{{/records}}") != std::string::npos);
    REQUIRE(mustache.find("{{#badge}}") != std::string::npos);
    REQUIRE(mustache.find("{{#tags}}") != std::string::npos);
    REQUIRE(mustache.find("</img>") == std::string::npos);

    // Round-trip fidelity: extract -> render Jinja2 -> re-extract -> exact JSON match
    char *orig_json_c = eidos_extract_html_json(model, train_html.data(), train_html.size());
    REQUIRE(orig_json_c != nullptr);
    const std::string orig_json(orig_json_c);
    eidos_free_string(orig_json_c);

    const jsoncons::json orig_parsed = jsoncons::json::parse(orig_json);
    const std::string rendered = eidos_test::render_jinja2(jinja2, orig_parsed);

    char *rt_json_c = eidos_extract_html_json(model, rendered.data(), rendered.size());
    REQUIRE(rt_json_c != nullptr);
    const jsoncons::json rt_parsed = jsoncons::json::parse(rt_json_c);
    eidos_free_string(rt_json_c);

    REQUIRE(rt_parsed == orig_parsed);
    eidos_free_model(model);
}

TEST_CASE("Template emitter supports multi-element dl records and doc-root fallback", "[template]") {
    const std::string dl_html =
        "<dl class=\"specs\">"
        "  <dt>Weight</dt><dd>850g</dd>"
        "  <dt>Layout</dt><dd>75%</dd>"
        "</dl>";
    const char *dl_docs[] = {dl_html.data()};
    const size_t dl_lens[] = {dl_html.size()};
    eidos_model_t *dl_model = eidos_fit_html(dl_docs, dl_lens, 1, nullptr);
    REQUIRE(dl_model != nullptr);

    char *j2_c = eidos_emit_template(dl_model, EIDOS_TEMPLATE_JINJA2);
    REQUIRE(j2_c != nullptr);
    const std::string j2(j2_c);
    eidos_free_string(j2_c);

    char *orig_c = eidos_extract_html_json(dl_model, dl_html.data(), dl_html.size());
    REQUIRE(orig_c != nullptr);
    const auto orig = jsoncons::json::parse(orig_c);
    eidos_free_string(orig_c);

    const std::string rendered = eidos_test::render_jinja2(j2, orig);
    char *rt_c = eidos_extract_html_json(dl_model, rendered.data(), rendered.size());
    REQUIRE(rt_c != nullptr);
    const auto rt = jsoncons::json::parse(rt_c);
    eidos_free_string(rt_c);
    REQUIRE(rt == orig);

    eidos_free_model(dl_model);
}
