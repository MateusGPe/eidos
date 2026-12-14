#include <catch2/catch_test_macros.hpp>

#include "eidos.h"
#include "model.hpp"
#include <jsoncons/json.hpp>

#include <cstring>
#include <string>
#include <vector>

namespace {

std::string make_article_page_html(
    const std::string &title,
    const std::string &views,
    const std::string &author,
    const std::string &id_prefix,
    int num_related = 5) {
    std::string html =
        "<html><body class=\"is-guest\">\n"
        "  <div class=\"wrapper\">\n"
        "    <h1 class=\"page-title\">" + title + "</h1>\n"
        "    <span class=\"view-count\">" + views + "</span>\n"
        "    <a class=\"author-link\" href=\"/u/" + author + "\">" + author + "</a>\n"
        "    <ul id=\"relatedItems\" class=\"item-list\">\n";
    for (int i = 0; i < num_related; ++i) {
        html +=
            "      <li class=\"item-card\">\n"
            "        <a class=\"thumb\" href=\"/item/" + id_prefix + std::to_string(i) + "\">"
            "Related " + id_prefix + " #" + std::to_string(i) + "</a>\n"
            "        <span class=\"metric\">" + std::to_string(10 + i) + ":00</span>\n"
            "      </li>\n";
    }
    html +=
        "    </ul>\n"
        "  </div>\n"
        "</body></html>\n";
    return html;
}

} // namespace

TEST_CASE("P0: EIDOS_FIT_MODE_PAGE induces page-level metadata even when repeating lists exist", "[p0_mode]") {
    const std::string p1 = make_article_page_html("Alpha Article", "12,345 views", "alice", "a");
    const std::string p2 = make_article_page_html("Beta Article", "67,890 views", "bob", "b");
    const std::string p3 = make_article_page_html("Gamma Article", "99,001 views", "carol", "c");

    const char *docs[] = {p1.data(), p2.data()};
    const size_t lens[] = {p1.size(), p2.size()};
    eidos_config_t cfg = eidos_default_config();
    cfg.fit_mode = EIDOS_FIT_MODE_PAGE;

    eidos_model_t *model = eidos_fit_html(docs, lens, 2, &cfg);
    REQUIRE(model != nullptr);
    REQUIRE(model->compiled->is_doc_root_fallback);

    char *out_c = eidos_extract_html_json(model, p3.data(), p3.size());
    REQUIRE(out_c != nullptr);
    const auto res = jsoncons::json::parse(out_c);
    eidos_free_string(out_c);

    REQUIRE(res["records"].size() == 1);
    const std::string dumped = res["records"][0].to_string();
    REQUIRE(dumped.find("Gamma Article") != std::string::npos);
    REQUIRE(dumped.find("99,001") != std::string::npos);
    REQUIRE(dumped.find("carol") != std::string::npos);

    eidos_free_model(model);
}

TEST_CASE("P0: EIDOS_FIT_MODE_LIST never falls back to doc root when no repeating list exists", "[p0_mode]") {
    const std::string d1 = "<html><body><h1>Alpha</h1><p>First detail</p></body></html>";
    const std::string d2 = "<html><body><h1>Beta</h1><p>Second detail</p></body></html>";

    const char *docs[] = {d1.data(), d2.data()};
    const size_t lens[] = {d1.size(), d2.size()};
    eidos_config_t cfg = eidos_default_config();
    cfg.fit_mode = EIDOS_FIT_MODE_LIST;

    eidos_model_t *model = eidos_fit_html(docs, lens, 2, &cfg);
    REQUIRE(model == nullptr);
}

TEST_CASE("P0: EIDOS_FIT_MODE_AUTO with non-repeating seed falls back to page-level alignment", "[p0_mode]") {
    const std::string p1 = make_article_page_html("Alpha Article", "12,345 views", "alice", "a");
    const std::string p2 = make_article_page_html("Beta Article", "67,890 views", "bob", "b");
    const std::string p3 = make_article_page_html("Gamma Article", "99,001 views", "carol", "c");

    const char *docs[] = {p1.data(), p2.data()};
    const size_t lens[] = {p1.size(), p2.size()};
    const char *seeds[] = {"Alpha Article"};
    eidos_config_t cfg = eidos_default_config();
    cfg.fit_mode = EIDOS_FIT_MODE_AUTO;
    cfg.wanted_seeds = seeds;
    cfg.wanted_seeds_count = 1;

    eidos_model_t *model = eidos_fit_html(docs, lens, 2, &cfg);
    REQUIRE(model != nullptr);
    REQUIRE(model->compiled->is_doc_root_fallback);

    char *out_c = eidos_extract_html_json(model, p3.data(), p3.size());
    REQUIRE(out_c != nullptr);
    const auto res = jsoncons::json::parse(out_c);
    eidos_free_string(out_c);

    REQUIRE(res["records"].size() == 1);
    REQUIRE(res["records"][0].to_string().find("Gamma Article") != std::string::npos);

    eidos_free_model(model);
}

TEST_CASE("P0: EIDOS_FIT_MODE_HYBRID induces both page-level metadata and repeating list regions", "[p0_mode]") {
    const std::string p1 = make_article_page_html("Alpha Article", "12,345 views", "alice", "a");
    const std::string p2 = make_article_page_html("Beta Article", "67,890 views", "bob", "b");
    const std::string p3 = make_article_page_html("Gamma Article", "99,001 views", "carol", "c");

    const char *docs[] = {p1.data(), p2.data()};
    const size_t lens[] = {p1.size(), p2.size()};
    eidos_config_t cfg = eidos_default_config();
    cfg.fit_mode = EIDOS_FIT_MODE_HYBRID;

    eidos_model_t *model = eidos_fit_html(docs, lens, 2, &cfg);
    REQUIRE(model != nullptr);
    REQUIRE(model->compiled->is_doc_root_fallback);
    REQUIRE_FALSE(model->compiled->regions.empty());

    char *out_c = eidos_extract_html_json(model, p3.data(), p3.size());
    REQUIRE(out_c != nullptr);
    const auto res = jsoncons::json::parse(out_c);
    eidos_free_string(out_c);

    REQUIRE(res["records"].size() == 1);
    REQUIRE(res["records"][0].to_string().find("Gamma Article") != std::string::npos);
    REQUIRE(res.contains("regions"));
    REQUIRE(res["regions"].is_array());
    REQUIRE(res["regions"].size() >= 1);
    REQUIRE(res["regions"][0]["records"].size() == 5);

    eidos_free_model(model);
}

TEST_CASE("P0: Multi-container top_k_regions emits and round-trips secondary regions", "[p0_regions]") {
    const std::string html =
        "<html><body>\n"
        "  <ul id=\"primaryList\">\n"
        "    <li class=\"item-card\"><a href=\"/item/1\">Item One</a><span class=\"metric\">1:10</span></li>\n"
        "    <li class=\"item-card\"><a href=\"/item/2\">Item Two</a><span class=\"metric\">2:20</span></li>\n"
        "    <li class=\"item-card\"><a href=\"/item/3\">Item Three</a><span class=\"metric\">3:30</span></li>\n"
        "    <li class=\"item-card\"><a href=\"/item/4\">Item Four</a><span class=\"metric\">4:40</span></li>\n"
        "  </ul>\n"
        "  <div id=\"commentsFeed\">\n"
        "    <div class=\"cmt\"><span class=\"author\">Alice</span><p class=\"body\">Nice post!</p></div>\n"
        "    <div class=\"cmt\"><span class=\"author\">Bob</span><p class=\"body\">Great job!</p></div>\n"
        "    <div class=\"cmt\"><span class=\"author\">Carol</span><p class=\"body\">Loved it!</p></div>\n"
        "  </div>\n"
        "  <ul id=\"savedCollections\">\n"
        "    <li class=\"col-item\"><a href=\"/col/1\">Favorites</a></li>\n"
        "    <li class=\"col-item\"><a href=\"/col/2\">Bookmarks</a></li>\n"
        "  </ul>\n"
        "</body></html>\n";

    const char *docs[] = {html.data()};
    const size_t lens[] = {html.size()};
    eidos_config_t cfg = eidos_default_config();
    cfg.top_k_regions = 3;

    eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(model != nullptr);
    REQUIRE(model->compiled->regions.size() == 2);

    char *rules_c = eidos_save_rules_json(model);
    REQUIRE(rules_c != nullptr);
    eidos_model_t *reloaded = eidos_load_rules_json(rules_c, std::strlen(rules_c));
    eidos_free_string(rules_c);
    REQUIRE(reloaded != nullptr);
    REQUIRE(reloaded->compiled->regions.size() == 2);

    char *out_c = eidos_extract_html_json(reloaded, html.data(), html.size());
    REQUIRE(out_c != nullptr);
    const auto res = jsoncons::json::parse(out_c);
    eidos_free_string(out_c);

    REQUIRE(res["records"].size() >= 2);
    REQUIRE(res.contains("regions"));
    REQUIRE(res["regions"].size() == 2);

    eidos_free_model(reloaded);
    eidos_free_model(model);
}

TEST_CASE("P0: Region stability prefers 100% doc_coverage over high-count single-doc container", "[p0_regions]") {
    auto make_doc = [](const std::string &prefix, int num_comments) {
        std::string s = "<html><body>\n<ul id=\"primaryList\">\n";
        for (int i = 0; i < 4; ++i) {
            s += "  <li class=\"item-card\"><a href=\"/item/" + prefix + std::to_string(i) +
                 "\">Item " + prefix + std::to_string(i) + "</a><span class=\"metric\">1:0" +
                 std::to_string(i) + "</span></li>\n";
        }
        s += "</ul>\n";
        if (num_comments > 0) {
            s += "<div id=\"commentsFeed\">\n";
            for (int i = 0; i < num_comments; ++i) {
                s += "  <div class=\"cmt\"><span class=\"author\">User" + std::to_string(i) +
                     "</span><p class=\"body\">Comment number " + std::to_string(i) + "</p></div>\n";
            }
            s += "</div>\n";
        }
        s += "</body></html>\n";
        return s;
    };

    const std::string d1 = make_doc("a", 25);
    const std::string d2 = make_doc("b", 0);

    const char *docs[] = {d1.data(), d2.data()};
    const size_t lens[] = {d1.size(), d2.size()};
    eidos_config_t cfg = eidos_default_config();

    eidos_model_t *model = eidos_fit_html(docs, lens, 2, &cfg);
    REQUIRE(model != nullptr);
    REQUIRE(model->compiled->container.tag_name == "ul");
    REQUIRE(model->compiled->baseline.train_record_count_min == 4);
    REQUIRE(model->compiled->baseline.train_record_count_max == 4);

    eidos_free_model(model);
}

TEST_CASE("P1: Ancestor anchor_path intersects classes across docs and ignores transient body/state classes", "[p1_anchor]") {
    auto make_doc = [](const std::string &body_cls, const std::string &wrap_cls, const std::string &p) {
        return
            "<html><body class=\"" + body_cls + "\">\n"
            "  <div class=\"" + wrap_cls + "\">\n"
            "    <ul id=\"primaryList\">\n"
            "      <li class=\"item-card\"><a href=\"/item/" + p + "1\">" + p + " One</a></li>\n"
            "      <li class=\"item-card\"><a href=\"/item/" + p + "2\">" + p + " Two</a></li>\n"
            "      <li class=\"item-card\"><a href=\"/item/" + p + "3\">" + p + " Three</a></li>\n"
            "    </ul>\n"
            "  </div>\n"
            "</body></html>\n";
    };

    const std::string d1 = make_doc("is-guest overlayModal", "wrapper stateA", "A");
    const std::string d2 = make_doc("is-guest", "wrapper stateB", "B");
    const std::string d3 = make_doc("is-member modalOpen", "wrapper stateC", "C");

    const char *docs[] = {d1.data(), d2.data()};
    const size_t lens[] = {d1.size(), d2.size()};
    eidos_config_t cfg = eidos_default_config();

    eidos_model_t *model = eidos_fit_html(docs, lens, 2, &cfg);
    REQUIRE(model != nullptr);

    const auto &apath = model->compiled->container.anchor_path;
    REQUIRE(apath.size() >= 3);

    // body step must not require transient state classes like overlayModal or is-guest
    const auto &body_step = apath.front();
    REQUIRE(body_step.tag_name == "body");
    for (const auto &c : body_step.required_classes) {
        REQUIRE(c != "overlayModal");
        REQUIRE(c != "is-guest");
    }

    // div step must intersect to ["wrapper"] only (no stateA)
    const auto &div_step = apath[1];
    REQUIRE(div_step.tag_name == "div");
    REQUIRE(div_step.required_classes == std::vector<std::string>{"wrapper"});

    // Extraction on d3 (with is-member + stateC) must still match via anchor!
    char *diag_c = eidos_extract_html_with_diag(model, d3.data(), d3.size(), nullptr);
    REQUIRE(diag_c != nullptr);
    const auto res = jsoncons::json::parse(diag_c);
    eidos_free_string(diag_c);

    REQUIRE(res["records"].size() == 3);
    REQUIRE(res["diagnostics"]["container"]["found"].as<bool>());
    REQUIRE(res["diagnostics"]["container"]["matched_via_anchor"].as<bool>());

    eidos_free_model(model);
}

TEST_CASE("P1: Analytics/plumbing attributes are filtered by default and slot_naming skips tracking classes", "[p1_attrs]") {
    const std::string html =
        "<html><body><ul id=\"primaryList\">\n"
        "  <li class=\"item-card\">\n"
        "    <a class=\"gtm_click_item trigger-tip img\" href=\"/item/1\" "
        "       data-gtm-event=\"ev1\" data-token=\"tok1\" data-entity-id=\"e1\" "
        "       data-related-url=\"/r/1\" id=\"item_1\">First Item</a>\n"
        "  </li>\n"
        "  <li class=\"item-card\">\n"
        "    <a class=\"gtm_click_item trigger-tip img\" href=\"/item/2\" "
        "       data-gtm-event=\"ev2\" data-token=\"tok2\" data-entity-id=\"e2\" "
        "       data-related-url=\"/r/2\" id=\"item_2\">Second Item</a>\n"
        "  </li>\n"
        "  <li class=\"item-card\">\n"
        "    <a class=\"gtm_click_item trigger-tip img\" href=\"/item/3\" "
        "       data-gtm-event=\"ev3\" data-token=\"tok3\" data-entity-id=\"e3\" "
        "       data-related-url=\"/r/3\" id=\"item_3\">Third Item</a>\n"
        "  </li>\n"
        "</ul></body></html>\n";

    const char *docs[] = {html.data()};
    const size_t lens[] = {html.size()};

    // 1. Default policy: filter analytics/plumbing attrs & avoid tracking class names
    {
        eidos_config_t cfg = eidos_default_config();
        eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
        REQUIRE(model != nullptr);

        std::vector<std::string> names;
        for (const auto &s : model->compiled->slots) {
            names.push_back(s.name);
            REQUIRE(s.name.find("gtm") == std::string::npos);
            REQUIRE(s.name.find("trigger") == std::string::npos);
            REQUIRE(s.name.find("data_token") == std::string::npos);
            REQUIRE(s.name.find("data_entity") == std::string::npos);
            REQUIRE(s.name.find("data_related_url") == std::string::npos);
            REQUIRE(s.name != "img_href");
        }
        REQUIRE(std::find(names.begin(), names.end(), "link_href") != names.end());
        REQUIRE(std::find(names.begin(), names.end(), "link") != names.end());
        eidos_free_model(model);
    }

    // 2. keep_all_attrs = true retains all varying attributes
    {
        eidos_config_t cfg = eidos_default_config();
        cfg.keep_all_attrs = true;
        eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
        REQUIRE(model != nullptr);
        REQUIRE(model->compiled->slots.size() >= 6);
        eidos_free_model(model);
    }

    // 3. labeled_seed overrides filter for targeted attribute
    {
        const char *tok_vals[] = {"tok1", "tok2"};
        eidos_labeled_seed_t lseed{};
        lseed.slot_name = "item_token";
        lseed.values = tok_vals;
        lseed.values_count = 2;

        eidos_config_t cfg = eidos_default_config();
        cfg.labeled_seeds = &lseed;
        cfg.labeled_seeds_count = 1;
        eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
        REQUIRE(model != nullptr);

        bool found_token = false;
        for (const auto &s : model->compiled->slots) {
            if (s.name == "item_token") found_token = true;
        }
        REQUIRE(found_token);
        eidos_free_model(model);
    }
}

TEST_CASE("P2: Cross-layout fit emits cluster models for uncovered layouts and extracts from them", "[p2_cluster_diag]") {
    auto make_desktop = [](const std::string &p) {
        std::string s = "<html><body><div class=\"desktop-shell\"><ul id=\"primaryList\">\n";
        for (int i = 0; i < 4; ++i) {
            s += "  <li class=\"dcard\"><a href=\"/d/" + p + std::to_string(i) + "\">Desktop " +
                 p + std::to_string(i) + "</a><span class=\"metric\">1:0" + std::to_string(i) + "</span></li>\n";
        }
        s += "</ul></div></body></html>\n";
        return s;
    };
    auto make_mobile = [](const std::string &p) {
        std::string s = "<html><body><div id=\"mobileShell\"><ul id=\"mobileFeed\">\n";
        for (int i = 0; i < 4; ++i) {
            s += "  <li class=\"mcard\"><a href=\"/m/" + p + std::to_string(i) + "\">Mobile " +
                 p + std::to_string(i) + "</a><span class=\"views\">" + std::to_string(100 + i) + "</span></li>\n";
        }
        s += "</ul></div></body></html>\n";
        return s;
    };

    const std::string d1 = make_desktop("A");
    const std::string d2 = make_desktop("B");
    const std::string m1 = make_mobile("C");
    const std::string m_test = make_mobile("D");

    const char *docs[] = {m1.data(), d1.data(), d2.data()};
    const size_t lens[] = {m1.size(), d1.size(), d2.size()};
    eidos_config_t cfg = eidos_default_config();

    eidos_model_t *model = eidos_fit_html(docs, lens, 3, &cfg);
    REQUIRE(model != nullptr);
    REQUIRE_FALSE(model->compiled->regions.empty());

    char *out_c = eidos_extract_html_json(model, m_test.data(), m_test.size());
    REQUIRE(out_c != nullptr);
    const auto res = jsoncons::json::parse(out_c);
    eidos_free_string(out_c);

    REQUIRE(res["records"].size() == 4);
    REQUIRE(res["records"].to_string().find("Mobile D0") != std::string::npos);

    eidos_free_model(model);
}

TEST_CASE("P2: Outlier diagnostics flags max_simhash_hamming > 2 * threshold as unhealthy", "[p2_cluster_diag]") {
    const std::string train_html =
        "<html><body><ul id=\"list\">\n"
        "  <li class=\"card\"><a href=\"/1\">Item 1</a><span class=\"p\">$10</span></li>\n"
        "  <li class=\"card\"><a href=\"/2\">Item 2</a><span class=\"p\">$20</span></li>\n"
        "  <li class=\"card\"><a href=\"/3\">Item 3</a><span class=\"p\">$30</span></li>\n"
        "  <li class=\"card\"><a href=\"/4\">Item 4</a><span class=\"p\">$40</span></li>\n"
        "  <li class=\"card\"><a href=\"/5\">Item 5</a><span class=\"p\">$50</span></li>\n"
        "  <li class=\"card\"><a href=\"/6\">Item 6</a><span class=\"p\">$60</span></li>\n"
        "</ul></body></html>\n";

    // Test page has 6 normal cards + 1 wildly different outlier card (simhash > 2*threshold)
    const std::string test_html =
        "<html><body><ul id=\"list\">\n"
        "  <li class=\"card\"><a href=\"/1\">Item 1</a><span class=\"p\">$10</span></li>\n"
        "  <li class=\"card\"><a href=\"/2\">Item 2</a><span class=\"p\">$20</span></li>\n"
        "  <li class=\"card\"><a href=\"/3\">Item 3</a><span class=\"p\">$30</span></li>\n"
        "  <li class=\"card\"><a href=\"/4\">Item 4</a><span class=\"p\">$40</span></li>\n"
        "  <li class=\"card\"><a href=\"/5\">Item 5</a><span class=\"p\">$50</span></li>\n"
        "  <li class=\"card\"><a href=\"/6\">Item 6</a><span class=\"p\">$60</span></li>\n"
        "  <li class=\"card\"><a href=\"/ad\">Promo</a>"
        "    <div class=\"ad-wrap\"><section><table><tr><td><img src=\"/x.png\" alt=\"a\"/><button data-x=\"1\" data-y=\"2\">Click</button></td></tr></table></section></div>"
        "    <aside><footer><small>Sponsored content block with extra structure</small></footer></aside>"
        "  </li>\n"
        "</ul></body></html>\n";

    const char *docs[] = {train_html.data()};
    const size_t lens[] = {train_html.size()};
    eidos_config_t cfg = eidos_default_config();
    cfg.simhash_max_hamming = 8;

    eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(model != nullptr);

    char *diag_c = eidos_extract_html_with_diag(model, test_html.data(), test_html.size(), nullptr);
    REQUIRE(diag_c != nullptr);
    const auto res = jsoncons::json::parse(diag_c);
    eidos_free_string(diag_c);

    const auto &diag = res["diagnostics"];
    REQUIRE(diag["structural_drift"]["max_simhash_hamming"].as<int>() > 16);
    REQUIRE_FALSE(diag["healthy"].as<bool>());

    bool has_outlier_gate = false;
    for (const auto &g : diag["failed_gates"].array_range()) {
        if (g.as<std::string>() == "outlier_simhash_drift") {
            has_outlier_gate = true;
        }
    }
    REQUIRE(has_outlier_gate);

    eidos_free_model(model);
}

TEST_CASE("AuditFix 1: Diagnostics emits regions array and gates on primary region", "[p_audit_fixes]") {
    const std::string html =
        "<html><body>\n"
        "  <ul id=\"primary\">\n"
        "    <li class=\"card\"><a href=\"/1\"><img src=\"/1.jpg\" alt=\"A\"/><span>Title 1</span></a></li>\n"
        "    <li class=\"card\"><a href=\"/2\"><img src=\"/2.jpg\" alt=\"B\"/><span>Title 2</span></a></li>\n"
        "    <li class=\"card\"><a href=\"/3\"><img src=\"/3.jpg\" alt=\"C\"/><span>Title 3</span></a></li>\n"
        "    <li class=\"card\"><a href=\"/4\"><img src=\"/4.jpg\" alt=\"D\"/><span>Title 4</span></a></li>\n"
        "  </ul>\n"
        "  <ul id=\"secondary\">\n"
        "    <li><a href=\"/t1\">Tag 1</a></li>\n"
        "    <li><a href=\"/t2\">Tag 2</a></li>\n"
        "    <li><a href=\"/t3\">Tag 3</a></li>\n"
        "  </ul>\n"
        "</body></html>\n";

    const char *docs[] = {html.data()};
    const size_t lens[] = {html.size()};
    eidos_config_t cfg = eidos_default_config();
    cfg.top_k_regions = 2;

    eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(model != nullptr);
    REQUIRE_FALSE(model->compiled->regions.empty());

    char *diag_c = eidos_extract_html_with_diag(model, html.data(), html.size(), nullptr);
    REQUIRE(diag_c != nullptr);
    const auto res = jsoncons::json::parse(diag_c);
    eidos_free_string(diag_c);

    INFO(res["diagnostics"].to_string());
    REQUIRE(res["diagnostics"]["healthy"].as<bool>());
    REQUIRE(res.contains("regions"));
    REQUIRE(res["regions"].is_array());
    REQUIRE(res["regions"].size() >= 1);

    eidos_free_model(model);
}

TEST_CASE("AuditFix 2: Diagnostics falls back to cluster_1 when primary layout is absent", "[p_audit_fixes]") {
    auto make_desktop = [](const std::string &p) {
        return "<html><body><div class=\"desktop-wrap\"><ul id=\"dlist\">\n"
               "  <li><a href=\"/d1\"><img src=\"/d1.jpg\" alt=\"1\"/><span>D " + p + "0</span></a></li>\n"
               "  <li><a href=\"/d2\"><img src=\"/d2.jpg\" alt=\"2\"/><span>D " + p + "1</span></a></li>\n"
               "  <li><a href=\"/d3\"><img src=\"/d3.jpg\" alt=\"3\"/><span>D " + p + "2</span></a></li>\n"
               "  <li><a href=\"/d4\"><img src=\"/d4.jpg\" alt=\"4\"/><span>D " + p + "3</span></a></li>\n"
               "</ul></div></body></html>\n";
    };
    auto make_mobile = [](const std::string &p) {
        return "<html><body><main id=\"mwrap\"><section><ol id=\"mlist\">\n"
               "  <li><a href=\"/m1\">M " + p + "0</a><em>10</em></li>\n"
               "  <li><a href=\"/m2\">M " + p + "1</a><em>20</em></li>\n"
               "  <li><a href=\"/m3\">M " + p + "2</a><em>30</em></li>\n"
               "  <li><a href=\"/m4\">M " + p + "3</a><em>40</em></li>\n"
               "</ol></section></main></body></html>\n";
    };

    const std::string d1 = make_desktop("A");
    const std::string d2 = make_desktop("B");
    const std::string m1 = make_mobile("C");
    const std::string m_test = make_mobile("D");

    const char *docs[] = {m1.data(), d1.data(), d2.data()};
    const size_t lens[] = {m1.size(), d1.size(), d2.size()};
    eidos_config_t cfg = eidos_default_config();

    eidos_model_t *model = eidos_fit_html(docs, lens, 3, &cfg);
    REQUIRE(model != nullptr);

    char *diag_c = eidos_extract_html_with_diag(model, m_test.data(), m_test.size(), nullptr);
    REQUIRE(diag_c != nullptr);
    const auto res = jsoncons::json::parse(diag_c);
    eidos_free_string(diag_c);

    INFO(res["diagnostics"].to_string());
    REQUIRE(res["diagnostics"]["healthy"].as<bool>());
    REQUIRE(res["records"].size() == 4);

    eidos_free_model(model);
}

TEST_CASE("AuditFix 3: Page mode excludes boilerplate and narrows to seed subtree", "[p_audit_fixes]") {
    auto make_detail = [](const std::string &title, const std::string &views, const std::string &ver, bool alt_modal) {
        std::string head = "<head>";
        for (int i = 0; i < 6; ++i) {
            head += "<link rel=\"stylesheet\" href=\"/css/" + std::to_string(i) + ".css?v=" + ver + "\"/>";
        }
        head += "</head>";
        const std::string modal_media = alt_modal
            ? "<img src=\"\" alt=\"Pay\"/>"
            : "<img src=\"/pay_" + ver + ".png\" alt=\"Pay\"/>";
        return "<html>" + head + "<body>"
               "<header><a href=\"/h" + ver + "\">Home " + ver + "</a></header>"
               "<nav><a href=\"/c1?v=" + ver + "\">Cat 1</a><a href=\"/c2?v=" + ver + "\">Cat 2</a></nav>"
               "<div class=\"modalWrap displayNone\" aria-modal=\"true\">" + modal_media + "<p>Upgrade " + ver + "</p></div>"
               "<main id=\"detail\"><h1>" + title + "</h1><span class=\"views\">" + views + "</span></main>"
               "<footer><p>Copyright " + ver + "</p></footer>"
               "</body></html>\n";
    };

    const std::string p1 = make_detail("First Video Title", "1200", "1", false);
    const std::string p2 = make_detail("Second Video Title", "3400", "2", false);
    const std::string p3 = make_detail("Third Video Title", "5600", "3", true);

    const char *docs[] = {p1.data(), p2.data()};
    const size_t lens[] = {p1.size(), p2.size()};
    const char *seeds[] = {"First Video Title"};
    eidos_config_t cfg = eidos_default_config();
    cfg.fit_mode = EIDOS_FIT_MODE_PAGE;
    cfg.wanted_seeds = seeds;
    cfg.wanted_seeds_count = 1;

    eidos_model_t *model = eidos_fit_html(docs, lens, 2, &cfg);
    REQUIRE(model != nullptr);
    REQUIRE(model->compiled->is_doc_root_fallback);
    REQUIRE(model->compiled->slots.size() <= 4);

    char *diag_c = eidos_extract_html_with_diag(model, p3.data(), p3.size(), nullptr);
    REQUIRE(diag_c != nullptr);
    const auto res = jsoncons::json::parse(diag_c);
    eidos_free_string(diag_c);

    INFO(res["diagnostics"].to_string());
    REQUIRE(res["diagnostics"]["healthy"].as<bool>());
    REQUIRE(res["records"].size() == 1);
    REQUIRE(res["records"][0].to_string().find("Third Video Title") != std::string::npos);

    eidos_free_model(model);
}

TEST_CASE("AuditFix 4: Cross-layout fit clusters distinct layouts instead of shared chrome", "[p_audit_fixes]") {
    auto make_lang_chrome = []() -> std::string {
        return "<ul class=\"lang-picker\">"
               "<li><a href=\"/en\">English</a></li><li><a href=\"/es\">Spanish</a></li>"
               "<li><a href=\"/fr\">French</a></li><li><a href=\"/de\">German</a></li>"
               "<li><a href=\"/it\">Italian</a></li><li><a href=\"/pt\">Portuguese</a></li>"
               "</ul>";
    };
    const std::string desktop =
        "<html><body><div class=\"desktop-shell\"><aside class=\"sidebar\"><div class=\"box\">Menu</div></aside>"
        "<main class=\"content-grid\"><section class=\"player\"><div class=\"video\">V</div></section>"
        "<ul id=\"desktop-feed\">\n"
        "  <li><a href=\"/1\"><img src=\"/1.jpg\" alt=\"A\"/><span>Desk 1</span></a></li>\n"
        "  <li><a href=\"/2\"><img src=\"/2.jpg\" alt=\"B\"/><span>Desk 2</span></a></li>\n"
        "  <li><a href=\"/3\"><img src=\"/3.jpg\" alt=\"C\"/><span>Desk 3</span></a></li>\n"
        "  <li><a href=\"/4\"><img src=\"/4.jpg\" alt=\"D\"/><span>Desk 4</span></a></li>\n"
        "</ul></main><footer>" + make_lang_chrome() + "</footer></div></body></html>\n";

    const std::string mobile =
        "<html><body><div id=\"mobile-shell\"><header class=\"m-head\"><span>App</span></header>"
        "<div class=\"m-tabs\"><ol id=\"mobile-feed\">\n"
        "  <li><a href=\"/m1\"><img src=\"/m1.jpg\" alt=\"MA\"/><span>Mob 1</span></a><em>10s</em></li>\n"
        "  <li><a href=\"/m2\"><img src=\"/m2.jpg\" alt=\"MB\"/><span>Mob 2</span></a><em>20s</em></li>\n"
        "  <li><a href=\"/m3\"><img src=\"/m3.jpg\" alt=\"MC\"/><span>Mob 3</span></a><em>30s</em></li>\n"
        "  <li><a href=\"/m4\"><img src=\"/m4.jpg\" alt=\"MD\"/><span>Mob 4</span></a><em>40s</em></li>\n"
        "</ol></div>" + make_lang_chrome() + "</div></body></html>\n";

    const char *docs[] = {mobile.data(), desktop.data()};
    const size_t lens[] = {mobile.size(), desktop.size()};
    eidos_config_t cfg = eidos_default_config();

    eidos_model_t *model = eidos_fit_html(docs, lens, 2, &cfg);
    REQUIRE(model != nullptr);
    REQUIRE(model->compiled->region_name != "ul.lang-picker");
    REQUIRE_FALSE(model->compiled->regions.empty());

    eidos_free_model(model);
}

TEST_CASE("AuditFix 5: Single-page fit prefers rich media ul over shallow comment div", "[p_audit_fixes]") {
    std::string html = "<html><body><ul id=\"feed\">\n";
    for (int i = 0; i < 10; ++i) {
        html += "  <li class=\"card\"><a href=\"/v" + std::to_string(i) + "\">"
                "<img src=\"/t" + std::to_string(i) + ".jpg\" alt=\"Thumb " + std::to_string(i) + "\"/>"
                "<span class=\"title\">Item " + std::to_string(i) + "</span>"
                "</a><span class=\"views\">" + std::to_string(100 + i) + " views</span></li>\n";
    }
    html += "</ul><div id=\"comments\">\n";
    for (int i = 0; i < 65; ++i) {
        html += "  <div class=\"cmt\"><span class=\"user\">User" + std::to_string(i) + "</span>"
                "<span class=\"date\">2026-01-01</span>"
                "<p>Comment text " + std::to_string(i) + "</p></div>\n";
    }
    html += "</div></body></html>\n";

    const char *docs[] = {html.data()};
    const size_t lens[] = {html.size()};
    eidos_config_t cfg = eidos_default_config();

    eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(model != nullptr);
    REQUIRE(model->compiled->region_name == "ul#feed");

    eidos_free_model(model);
}

TEST_CASE("AuditFix 6: Slot naming filters mixed-case tooltipTrig and displayNone classes", "[p_audit_fixes]") {
    const std::string html =
        "<html><body><ul id=\"cards\">\n"
        "  <li><a class=\"tooltipTrig\" href=\"/a\">Alpha</a></li>\n"
        "  <li><a class=\"tooltipTrig\" href=\"/b\">Beta</a></li>\n"
        "  <li><a class=\"tooltipTrig\" href=\"/c\">Gamma</a></li>\n"
        "  <li><a class=\"tooltipTrig\" href=\"/d\">Delta</a></li>\n"
        "</ul></body></html>\n";

    const char *docs[] = {html.data()};
    const size_t lens[] = {html.size()};
    eidos_config_t cfg = eidos_default_config();

    eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(model != nullptr);
    for (const auto &slot : model->compiled->slots) {
        REQUIRE(slot.name.find("tooltiptrig") == std::string::npos);
    }

    eidos_free_model(model);
}
