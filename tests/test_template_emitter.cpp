#include <catch2/catch_test_macros.hpp>

#include "eidos.h"
#include "jinja2_test_helper.hpp"
#include "model.hpp"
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

// ===== Hardening additions =====

TEST_CASE("Template emitter wraps tbody/thead/tfoot in table and escapes static HTML attributes", "[template][hardening]") {
    const std::string html =
        "<html><body><table><tbody>"
        "  <tr class=\"row\" data-kind=\"a&b\"><td class=\"sym\">AAPL</td><td class=\"val\">$10</td></tr>"
        "  <tr class=\"row\" data-kind=\"a&b\"><td class=\"sym\">GOOG</td><td class=\"val\">$20</td></tr>"
        "  <tr class=\"row\" data-kind=\"a&b\"><td class=\"sym\">MSFT</td><td class=\"val\">$30</td></tr>"
        "</tbody></table></body></html>";

    const char *docs[] = {html.data()};
    const size_t lens[] = {html.size()};
    eidos_model_t *model = eidos_fit_html(docs, lens, 1, nullptr);
    REQUIRE(model != nullptr);
    REQUIRE(model->compiled->container.tag_name == "tbody");

    for (auto dialect : {EIDOS_TEMPLATE_JINJA2, EIDOS_TEMPLATE_MUSTACHE}) {
        char *tpl_c = eidos_emit_template(model, dialect);
        REQUIRE(tpl_c != nullptr);
        const std::string tpl(tpl_c);
        eidos_free_string(tpl_c);

        REQUIRE(tpl.find("<table>\n") == 0);
        REQUIRE(tpl.find("</table>\n") != std::string::npos);
        REQUIRE(tpl.find("<tbody") != std::string::npos);
        REQUIRE(tpl.find("</tbody>") != std::string::npos);
    }

    char *j2_c = eidos_emit_template(model, EIDOS_TEMPLATE_JINJA2);
    REQUIRE(j2_c != nullptr);
    const std::string j2(j2_c);
    eidos_free_string(j2_c);

    char *orig_c = eidos_extract_html_json(model, html.data(), html.size());
    REQUIRE(orig_c != nullptr);
    const auto orig = jsoncons::json::parse(orig_c);
    eidos_free_string(orig_c);

    const std::string rendered = eidos_test::render_jinja2(j2, orig);
    char *rt_c = eidos_extract_html_json(model, rendered.data(), rendered.size());
    REQUIRE(rt_c != nullptr);
    const auto rt = jsoncons::json::parse(rt_c);
    eidos_free_string(rt_c);
    REQUIRE(rt == orig);

    eidos_free_model(model);
}

TEST_CASE("Template emitter handles doc-root fallback detail pages with Jinja2 round-trip", "[template][hardening]") {
    const std::string p1 =
        "<html><body><h1 class=\"title\">Item One</h1><span class=\"price\">$12.00</span>"
        "<p class=\"desc\">First description</p></body></html>";
    const std::string p2 =
        "<html><body><h1 class=\"title\">Item Two</h1><span class=\"price\">$24.00</span>"
        "<p class=\"desc\">Second description</p></body></html>";

    const char *docs[] = {p1.data(), p2.data()};
    const size_t lens[] = {p1.size(), p2.size()};
    eidos_model_t *model = eidos_fit_html(docs, lens, 2, nullptr);
    REQUIRE(model != nullptr);
    REQUIRE(model->compiled->is_doc_root_fallback);

    char *j2_c = eidos_emit_template(model, EIDOS_TEMPLATE_JINJA2);
    char *ms_c = eidos_emit_template(model, EIDOS_TEMPLATE_MUSTACHE);
    REQUIRE(j2_c != nullptr);
    REQUIRE(ms_c != nullptr);
    const std::string j2(j2_c);
    const std::string ms(ms_c);
    eidos_free_string(j2_c);
    eidos_free_string(ms_c);

    REQUIRE(j2.find("{% for item in records %}") == 0);
    REQUIRE(j2.find("{% endfor %}") != std::string::npos);
    REQUIRE(ms.find("{{#records}}") == 0);
    REQUIRE(ms.find("{{/records}}") != std::string::npos);

    char *orig_c = eidos_extract_html_json(model, p1.data(), p1.size());
    REQUIRE(orig_c != nullptr);
    const auto orig = jsoncons::json::parse(orig_c);
    eidos_free_string(orig_c);

    const std::string rendered = eidos_test::render_jinja2(j2, orig);
    char *rt_c = eidos_extract_html_json(model, rendered.data(), rendered.size());
    REQUIRE(rt_c != nullptr);
    const auto rt = jsoncons::json::parse(rt_c);
    eidos_free_string(rt_c);
    REQUIRE(rt == orig);

    eidos_free_model(model);
}

TEST_CASE("Template emitter handles dynamic-only classes, void elements, and static HTML escaping", "[template][hardening]") {
    const std::string html =
        "<section class=\"feed\">"
        "  <div class=\"hot\"><img src=\"/a.png\" alt=\"A\"><br><span class=\"lbl\">A &amp; B &lt;1&gt;</span><b>10</b></div>"
        "  <div class=\"cold\"><img src=\"/b.png\" alt=\"B\"><br><span class=\"lbl\">A &amp; B &lt;1&gt;</span><b>20</b></div>"
        "  <div><img src=\"/c.png\" alt=\"C\"><br><span class=\"lbl\">A &amp; B &lt;1&gt;</span><b>30</b></div>"
        "</section>";

    const char *docs[] = {html.data()};
    const size_t lens[] = {html.size()};
    eidos_model_t *model = eidos_fit_html(docs, lens, 1, nullptr);
    REQUIRE(model != nullptr);

    char *j2_c = eidos_emit_template(model, EIDOS_TEMPLATE_JINJA2);
    char *ms_c = eidos_emit_template(model, EIDOS_TEMPLATE_MUSTACHE);
    REQUIRE(j2_c != nullptr);
    REQUIRE(ms_c != nullptr);
    const std::string j2(j2_c);
    const std::string ms(ms_c);
    eidos_free_string(j2_c);
    eidos_free_string(ms_c);

    // Void tags must never get closing tags.
    REQUIRE(j2.find("</img>") == std::string::npos);
    REQUIRE(j2.find("</br>") == std::string::npos);
    REQUIRE(ms.find("</img>") == std::string::npos);
    REQUIRE(ms.find("</br>") == std::string::npos);

    // Static text with & and < must remain escaped in emitted templates.
    REQUIRE(j2.find("A &amp; B &lt;1&gt;") != std::string::npos);
    REQUIRE(ms.find("A &amp; B &lt;1&gt;") != std::string::npos);

    // Dynamic-only class attribute on <div> is emitted conditionally.
    REQUIRE(j2.find("{% if item.") != std::string::npos);
    REQUIRE(ms.find("class=\"{{.}}\"") != std::string::npos);

    eidos_free_model(model);
}

TEST_CASE("Template emitter handles repeating single-attribute elements and mixed text+children", "[template][hardening]") {
    const std::string html =
        "<section class=\"cards\">"
        "  <article class=\"card\">"
        "    <p class=\"summary\">Lead 1 <em class=\"tag\">New</em></p>"
        "    <div class=\"gallery\"><img src=\"/1a.png\"><img src=\"/1b.png\"></div>"
        "  </article>"
        "  <article class=\"card\">"
        "    <p class=\"summary\">Lead 2 <em class=\"tag\">Used</em></p>"
        "    <div class=\"gallery\"><img src=\"/2a.png\"><img src=\"/2b.png\"><img src=\"/2c.png\"></div>"
        "  </article>"
        "</section>";

    const char *docs[] = {html.data()};
    const size_t lens[] = {html.size()};
    eidos_model_t *model = eidos_fit_html(docs, lens, 1, nullptr);
    REQUIRE(model != nullptr);

    char *j2_c = eidos_emit_template(model, EIDOS_TEMPLATE_JINJA2);
    char *ms_c = eidos_emit_template(model, EIDOS_TEMPLATE_MUSTACHE);
    REQUIRE(j2_c != nullptr);
    REQUIRE(ms_c != nullptr);
    const std::string j2(j2_c);
    const std::string ms(ms_c);
    eidos_free_string(j2_c);
    eidos_free_string(ms_c);

    // Repeating single-attr <img src="..."> uses loop var in Jinja2 and {{ . }} in Mustache.
    REQUIRE(j2.find("src=\"{{ sub }}\"") != std::string::npos);
    REQUIRE(ms.find("src=\"{{ . }}\"") != std::string::npos);
    REQUIRE(j2.find("</img>") == std::string::npos);
    REQUIRE(ms.find("</img>") == std::string::npos);

    // Mixed content node <p> emits both its text slot and child <em>.
    REQUIRE(j2.find("<p class=\"summary\">") != std::string::npos);
    REQUIRE(j2.find("<em class=\"tag\">") != std::string::npos);

    eidos_free_model(model);
}
