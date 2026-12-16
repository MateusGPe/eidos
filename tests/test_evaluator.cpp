#include <catch2/catch_test_macros.hpp>

#include "eidos.h"
#include "eidos_lxq.hpp"
#include <Document.h>
#include <jsoncons/json.hpp>

#include <string>
#include <vector>

TEST_CASE("End-to-end fit and extract produces exact JSON across optional, dynamic class, nested list, and injected ad", "[evaluator]") {
    const std::string train_html =
        "<html><body>"
        "<section class=\"products\">"
        "  <article class=\"card css-1a2b3c4\">"
        "    <h2 class=\"title\">Keyboard</h2>"
        "    <ul class=\"tags\"><li>Mechanical</li><li>RGB</li></ul>"
        "    <span class=\"price\">$99.00</span>"
        "    <a class=\"buy\" href=\"/p/1\">Add to Cart</a>"
        "  </article>"
        "  <article class=\"card css-9z8y7x6 featured\">"
        "    <h2 class=\"title\">Mouse</h2>"
        "    <span class=\"badge\">Sale</span>"
        "    <ul class=\"tags\"><li>Wireless</li></ul>"
        "    <span class=\"price\">$49.00</span>"
        "    <a class=\"buy\" href=\"/p/2\">Add to Cart</a>"
        "  </article>"
        "  <div class=\"ad-banner\"><a href=\"/promo\">Buy Ads</a></div>"
        "  <article class=\"card css-4f5e6d7 sold-out\">"
        "    <h2 class=\"title\">Monitor</h2>"
        "    <ul class=\"tags\"><li>4K</li><li>IPS</li><li>USB-C</li></ul>"
        "    <span class=\"price\">$299.00</span>"
        "    <a class=\"buy\" href=\"/p/3\">Add to Cart</a>"
        "  </article>"
        "</section>"
        "</body></html>";

    const char *docs[] = {train_html.data()};
    const size_t lens[] = {train_html.size()};
    const eidos_config_t cfg = eidos_default_config();

    eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(model != nullptr);

    // Unseen test HTML with shifted wrapper depth and an injected ad
    const std::string test_html =
        "<html><body><div class=\"outer\"><div class=\"inner\">"
        "<section class=\"products\">"
        "  <div class=\"ad-banner\"><a href=\"/ad\">Promo</a></div>"
        "  <article class=\"card css-0000000 featured\">"
        "    <h2 class=\"title\">Dock</h2>"
        "    <span class=\"badge\">Sale</span>"
        "    <ul class=\"tags\"><li>Thunderbolt</li><li>PD</li></ul>"
        "    <span class=\"price\">$149.00</span>"
        "    <a class=\"buy\" href=\"/p/4\">Add to Cart</a>"
        "  </article>"
        "  <article class=\"card css-1111111\">"
        "    <h2 class=\"title\">Cable</h2>"
        "    <ul class=\"tags\"><li>Braided</li></ul>"
        "    <span class=\"price\">$15.00</span>"
        "    <a class=\"buy\" href=\"/p/5\">Add to Cart</a>"
        "  </article>"
        "</section>"
        "</div></div></body></html>";

    char *raw_json = eidos_extract_html_json(model, test_html.data(), test_html.size());
    REQUIRE(raw_json != nullptr);
    const jsoncons::json parsed = jsoncons::json::parse(raw_json);
    eidos_free_string(raw_json);

    REQUIRE(parsed.contains("records"));
    REQUIRE(parsed["records"].is_array());
    REQUIRE(parsed["records"].size() == 2);

    const auto &r0 = parsed["records"][0];
    REQUIRE(r0["title"].as<std::string>() == "Dock");
    REQUIRE(r0["badge"].as<std::string>() == "Sale");
    REQUIRE(r0["price"].as<std::string>() == "$149.00");
    REQUIRE(r0["buy_href"].as<std::string>() == "/p/4");
    REQUIRE(r0["card_classes"].as<std::string>() == "featured");
    REQUIRE(r0["tags"].is_array());
    REQUIRE(r0["tags"].size() == 2);
    REQUIRE(r0["tags"][0].as<std::string>() == "Thunderbolt");
    REQUIRE(r0["tags"][1].as<std::string>() == "PD");
    // Static boilerplate "Add to Cart" was pruned
    REQUIRE_FALSE(r0.contains("buy"));

    const auto &r1 = parsed["records"][1];
    REQUIRE(r1["title"].as<std::string>() == "Cable");
    REQUIRE_FALSE(r1.contains("badge"));
    REQUIRE_FALSE(r1.contains("card_classes"));
    REQUIRE(r1["price"].as<std::string>() == "$15.00");
    REQUIRE(r1["buy_href"].as<std::string>() == "/p/5");
    REQUIRE(r1["tags"].size() == 1);
    REQUIRE(r1["tags"][0].as<std::string>() == "Braided");

    // Empty / unmatched HTML returns empty records array
    char *unmatched = eidos_extract_html_json(model, "<div>nothing</div>", 18);
    REQUIRE(unmatched != nullptr);
    const auto ujson = jsoncons::json::parse(unmatched);
    eidos_free_string(unmatched);
    REQUIRE(ujson["records"].is_array());
    REQUIRE(ujson["records"].empty());

    eidos_free_model(model);
}

TEST_CASE("Evaluator handles multi-element dl records and pre-parsed Document trees", "[evaluator]") {
    const std::string dl_html =
        "<dl class=\"specs\">"
        "  <dt>Weight</dt><dd>850g</dd>"
        "  <dt>Layout</dt><dd>75%</dd>"
        "</dl>";

    Document doc;
    REQUIRE(doc.parseMemory(dl_html));
    eidos::LxqDocumentRef ref(doc);
    const lq_document_t *docs[] = {ref.get()};
    const eidos_config_t cfg = eidos_default_config();

    eidos_model_t *model = eidos_fit_trees(docs, 1, &cfg);
    REQUIRE(model != nullptr);

    char *out = eidos_extract_tree_json(model, ref.get());
    REQUIRE(out != nullptr);
    const auto parsed = jsoncons::json::parse(out);
    eidos_free_string(out);

    REQUIRE(parsed["records"].size() == 2);
    REQUIRE(parsed["records"][0]["term"].as<std::string>() == "Weight");
    REQUIRE(parsed["records"][0]["detail"].as<std::string>() == "850g");
    REQUIRE(parsed["records"][1]["term"].as<std::string>() == "Layout");
    REQUIRE(parsed["records"][1]["detail"].as<std::string>() == "75%");

    eidos_free_model(model);
}

TEST_CASE("Evaluator supports multi-page detail alignment fallback", "[evaluator]") {
    const std::string p1 = "<html><body><main><h1 class=\"name\">Keyboard</h1><span class=\"price\">$99</span></main></body></html>";
    const std::string p2 = "<html><body><main><h1 class=\"name\">Mouse</h1><span class=\"price\">$49</span></main></body></html>";
    const std::string p3 = "<html><body><main><h1 class=\"name\">Headset</h1><span class=\"price\">$79</span></main></body></html>";

    const char *docs[] = {p1.data(), p2.data()};
    const size_t lens[] = {p1.size(), p2.size()};
    const eidos_config_t cfg = eidos_default_config();

    eidos_model_t *model = eidos_fit_html(docs, lens, 2, &cfg);
    REQUIRE(model != nullptr);

    char *out = eidos_extract_html_json(model, p3.data(), p3.size());
    REQUIRE(out != nullptr);
    const auto parsed = jsoncons::json::parse(out);
    eidos_free_string(out);

    REQUIRE(parsed["records"].size() == 1);
    REQUIRE(parsed["records"][0]["name"].as<std::string>() == "Headset");
    REQUIRE(parsed["records"][0]["price"].as<std::string>() == "$79");

    eidos_free_model(model);
}

TEST_CASE("Landmark anchoring with Aho-Corasick survives shifted hierarchy and duplicate text", "[evaluator]") {
    const std::string train_html = R"(
      <html><body>
        <nav><ul><li>Home</li></ul></nav>
        <div>
          <div>
            <section>
              <h2>Featured Products</h2>
              <ul>
                <li><span>Alpha</span><b>$10</b></li>
                <li><span>Beta</span><b>$20</b></li>
              </ul>
            </section>
          </div>
        </div>
      </body></html>
    )";

    const std::string test_html = R"(
      <html><body>
        <div class="cookie-banner">Accept cookies</div>
        <nav><ul><li>Home</li><li>About</li></ul></nav>
        <p>Check out Featured Products below!</p>
        <main>
          <section>
            <h2>Featured Products</h2>
            <ul>
              <li><span>Gamma</span><b>$30</b></li>
              <li><span>Delta</span><b>$40</b></li>
            </ul>
          </section>
        </main>
      </body></html>
    )";

    const char *train_docs[] = {train_html.data()};
    const size_t train_lens[] = {train_html.size()};

    eidos_config_t on_cfg = eidos_default_config();
    on_cfg.enable_landmark_anchoring = true;
    eidos_model_t *model_on = eidos_fit_html(train_docs, train_lens, 1, &on_cfg);
    REQUIRE(model_on != nullptr);

    char *out_on = eidos_extract_html_json(model_on, test_html.data(), test_html.size());
    REQUIRE(out_on != nullptr);
    const std::string raw_on(out_on);
    const auto json_on = jsoncons::json::parse(raw_on);
    eidos_free_string(out_on);
    REQUIRE(json_on["records"].size() == 2);
    INFO("Extracted JSON: " << raw_on);
    REQUIRE(raw_on.find("Gamma") != std::string::npos);
    REQUIRE(raw_on.find("$30") != std::string::npos);

    eidos_free_model(model_on);
}

// ===== Hardening additions =====

namespace {

std::string hv_cards_page(const std::vector<std::pair<std::string, std::string>> &items,
                          const char *tag = "article", const char *wrapper_open = "<section class=\"products\">",
                          const char *wrapper_close = "</section>") {
    std::string h = std::string("<html><body>") + wrapper_open;
    for (const auto &[title, price] : items) {
        h += std::string("<") + tag + " class=\"card\"><h2 class=\"title\">" + title +
             "</h2><span class=\"price\">" + price + "</span></" + tag + ">";
    }
    h += std::string(wrapper_close) + "</body></html>";
    return h;
}

eidos_model_t *hv_fit_cards() {
    const std::string train = hv_cards_page({{"Keyboard", "$99.00"}, {"Mouse", "$49.00"}, {"Monitor", "$299.00"}});
    const char *docs[] = {train.data()};
    const size_t lens[] = {train.size()};
    eidos_model_t *m = eidos_fit_html(docs, lens, 1, nullptr);
    REQUIRE(m != nullptr);
    return m;
}

jsoncons::json hv_extract(const eidos_model_t *m, const std::string &html) {
    char *raw = eidos_extract_html_json(m, html.data(), html.size());
    REQUIRE(raw != nullptr);
    std::string s(raw);
    eidos_free_string(raw);
    return jsoncons::json::parse(s); // throws (-> test failure) if the output is not valid JSON
}

} // namespace

TEST_CASE("Extracted JSON escapes quotes, backslashes, markup and preserves UTF-8 exactly", "[evaluator][hardening]") {
    eidos_model_t *m = hv_fit_cards();
    const std::string t1 = "He said \"hi\"";
    const std::string t2 = "back\\slash and /slash";
    const std::string t3 = "Caf\xC3\xA9 \xE2\x98\x95 \xE6\x97\xA5\xE6\x9C\xAC \xF0\x9F\x98\x80";
    const std::string t4 = "A & B <x> 'q'";
    const std::string t5 = "line\xE2\x80\xA8sep"; // U+2028 LINE SEPARATOR
    const std::string page = hv_cards_page({
        {"He said &quot;hi&quot;", "$1.00"},
        {"back\\slash and /slash", "$2.00"},
        {t3, "$3.00"},
        {"A &amp; B &lt;x&gt; &#39;q&#39;", "$4.00"},
        {t5, "$5.00"}});
    const auto j = hv_extract(m, page);
    REQUIRE(j["records"].size() == 5);
    REQUIRE(j["records"][0]["title"].as<std::string>() == t1);
    REQUIRE(j["records"][1]["title"].as<std::string>() == t2);
    REQUIRE(j["records"][2]["title"].as<std::string>() == t3);
    REQUIRE(j["records"][3]["title"].as<std::string>() == t4);
    REQUIRE(j["records"][4]["title"].as<std::string>() == t5);
    eidos_free_model(m);
}

TEST_CASE("Large pages keep record order and count; the model carries no state between extractions", "[evaluator][hardening]") {
    eidos_model_t *m = hv_fit_cards();
    std::vector<std::pair<std::string, std::string>> items;
    for (int i = 0; i < 500; ++i) items.push_back({"Item " + std::to_string(i), "$" + std::to_string(i) + ".50"});
    const std::string big = hv_cards_page(items);
    const std::string small = hv_cards_page({{"Solo", "$1.00"}, {"Duo", "$2.00"}});

    const auto first = hv_extract(m, big);
    REQUIRE(first["records"].size() == 500);
    for (size_t i = 0; i < 500; ++i) {
        REQUIRE(first["records"][i]["title"].as<std::string>() == "Item " + std::to_string(i));
        REQUIRE(first["records"][i]["price"].as<std::string>() == "$" + std::to_string(i) + ".50");
    }
    const auto mid = hv_extract(m, small);
    REQUIRE(mid["records"].size() == 2);
    REQUIRE(mid["records"][1]["title"].as<std::string>() == "Duo");
    REQUIRE(hv_extract(m, big) == first);
    eidos_free_model(m);
}

TEST_CASE("Extraction is insensitive to tag-name case and recovers from a moved container", "[evaluator][hardening]") {
    eidos_model_t *m = hv_fit_cards();
    const auto upper = hv_extract(m,
        "<HTML><BODY><SECTION CLASS=\"products\">"
        "<ARTICLE CLASS=\"card\"><H2 CLASS=\"title\">Up1</H2><SPAN CLASS=\"price\">$1.00</SPAN></ARTICLE>"
        "<ARTICLE CLASS=\"card\"><H2 CLASS=\"title\">Up2</H2><SPAN CLASS=\"price\">$2.00</SPAN></ARTICLE>"
        "</SECTION></BODY></HTML>");
    REQUIRE(upper["records"].size() == 2);
    REQUIRE(upper["records"][0]["title"].as<std::string>() == "Up1");

    // Container relocated under two extra wrappers.
    const auto moved = hv_extract(m, hv_cards_page({{"M1", "$1.00"}, {"M2", "$2.00"}, {"M3", "$3.00"}},
                                                   "article", "<div class=\"a\"><div class=\"b\"><section class=\"products\">",
                                                   "</section></div></div>"));
    REQUIRE(moved["records"].size() == 3);
    REQUIRE(moved["records"][2]["price"].as<std::string>() == "$3.00");
    eidos_free_model(m);
}

TEST_CASE("Extraction on pages with no matching container or only a single lookalike yields well-formed output", "[evaluator][hardening]") {
    eidos_model_t *m = hv_fit_cards();
    for (const std::string &page : {std::string("<html><body></body></html>"),
                                    std::string("<p>plain text only</p>"),
                                    std::string("<html><body><section class=\"products\"></section></body></html>"),
                                    std::string("<html><body><div><div><div><div>deep</div></div></div></div></body></html>")}) {
        INFO(page);
        const auto j = hv_extract(m, page);
        REQUIRE(j.contains("records"));
        REQUIRE(j["records"].is_array());
        REQUIRE(j["records"].empty());
    }
    // Unterminated markup must not break JSON output either.
    const auto j = hv_extract(m, "<html><body><section class=\"products\"><article class=\"card\"><h2 class=\"title\">Half");
    REQUIRE(j["records"].is_array());
    eidos_free_model(m);
}

TEST_CASE("Extraction handles repeating attribute arrays and repeating nested object arrays", "[evaluator][repeating]") {
    const std::string html =
        "<html><body><section class=\"items\">"
        "<div class=\"item\">"
        "  <h2>Alpha</h2>"
        "  <a class=\"lnk\" href=\"/a1\">L1</a><a class=\"lnk\" href=\"/a2\">L2</a>"
        "  <ul class=\"specs\"><li><span>Weight</span><b>1kg</b></li><li><span>Color</span><b>Red</b></li></ul>"
        "</div>"
        "<div class=\"item\">"
        "  <h2>Beta</h2>"
        "  <a class=\"lnk\" href=\"/b1\">L1</a>"
        "  <ul class=\"specs\"><li><span>Weight</span><b>2kg</b></li></ul>"
        "</div>"
        "<div class=\"item\">"
        "  <h2>Gamma</h2>"
        "  <ul class=\"specs\"><li><span>Weight</span><b>3kg</b></li><li><span>Size</span><b>M</b></li></ul>"
        "</div>"
        "</section></body></html>";

    const char *docs[] = {html.data()};
    const size_t lens[] = {html.size()};
    eidos_model_t *m = eidos_fit_html(docs, lens, 1, nullptr);
    REQUIRE(m != nullptr);

    const auto out = hv_extract(m, html);
    REQUIRE(out["records"].size() == 3);
    REQUIRE(out["records"][0].is_object());
    REQUIRE(out["records"][2].is_object());
    eidos_free_model(m);
}
