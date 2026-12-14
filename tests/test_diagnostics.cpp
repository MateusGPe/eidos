#include <catch2/catch_test_macros.hpp>

#include "eidos.h"
#include <jsoncons/json.hpp>

#include <string>

namespace {

std::string make_cards_train_html() {
    return
        "<html><body><main id=\"catalog\"><section class=\"products\">"
        "  <article class=\"card\">"
        "    <h2 class=\"title\">Keyboard</h2>"
        "    <span class=\"price\">$99.00</span>"
        "    <a class=\"buy\" href=\"/p/1\">Buy</a>"
        "  </article>"
        "  <article class=\"card\">"
        "    <h2 class=\"title\">Mouse</h2>"
        "    <span class=\"price\">$49.00</span>"
        "    <a class=\"buy\" href=\"/p/2\">Buy</a>"
        "  </article>"
        "  <article class=\"card\">"
        "    <h2 class=\"title\">Monitor</h2>"
        "    <span class=\"price\">$299.00</span>"
        "    <a class=\"buy\" href=\"/p/3\">Buy</a>"
        "  </article>"
        "</section></main></body></html>";
}

eidos_model_t *fit_required_cards_model() {
    const std::string html = make_cards_train_html();
    const char *docs[] = {html.data()};
    const size_t lens[] = {html.size()};
    const eidos_config_t cfg = eidos_default_config();
    eidos_model_t *orig = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(orig != nullptr);

    const std::string map = R"({"required":["title","price"]})";
    eidos_model_t *bound = eidos_bind_slots(orig, map.data(), map.size());
    eidos_free_model(orig);
    REQUIRE(bound != nullptr);
    return bound;
}

} // namespace

TEST_CASE("extract_html_with_diag reports healthy telemetry on matching layout", "[diagnostics]") {
    eidos_model_t *model = fit_required_cards_model();
    const std::string html = make_cards_train_html();

    char *out_c = eidos_extract_html_with_diag(model, html.data(), html.size(), nullptr);
    REQUIRE(out_c != nullptr);
    const auto res = jsoncons::json::parse(out_c);
    eidos_free_string(out_c);

    REQUIRE(res["records"].size() == 3);
    const auto &diag = res["diagnostics"];
    REQUIRE(diag["healthy"].as<bool>());
    REQUIRE(diag["failed_gates"].empty());
    REQUIRE(diag["container"]["found"].as<bool>());
    REQUIRE(diag["container"]["matched_via_anchor"].as<bool>());
    REQUIRE(diag["container"]["broken_anchor_step"].as<int>() == -1);
    REQUIRE(diag["cardinality"]["extracted_records"].as<int>() == 3);
    REQUIRE(diag["cardinality"]["delta"].as<int>() == 0);
    REQUIRE(diag["structural_drift"]["avg_simhash_hamming"].as<double>() <= 2.0);

    bool checked_price = false;
    for (const auto &s : diag["slots"].array_range()) {
        if (s["name"].as<std::string>() == "price") {
            REQUIRE(s["required"].as<bool>());
            REQUIRE(s["expected_type"].as<std::string>() == "CURRENCY");
            REQUIRE(s["fill_rate"].as<double>() == 1.0);
            REQUIRE(s["type_conformance"].as<double>() == 1.0);
            checked_price = true;
        }
    }
    REQUIRE(checked_price);

    // Tree API produces identical result
    lq_document_t *doc = eidos_doc_parse_html(html.data(), html.size());
    REQUIRE(doc != nullptr);
    char *tree_c = eidos_extract_tree_with_diag(model, doc, nullptr);
    REQUIRE(tree_c != nullptr);
    const auto tree_res = jsoncons::json::parse(tree_c);
    eidos_free_string(tree_c);
    eidos_doc_free(doc);
    REQUIRE(tree_res["diagnostics"]["healthy"].as<bool>());
    REQUIRE(tree_res["records"].size() == 3);

    eidos_free_model(model);
}

TEST_CASE("extract_html_with_diag detects broken anchor, missing container, fill-rate, type drift, and cardinality drop", "[diagnostics]") {
    eidos_model_t *model = fit_required_cards_model();

    // 1. Wrapper changed -> anchor chain breaks at <main> step, fallback recovers container
    const std::string wrapper_changed =
        "<html><body><div class=\"new-shell\"><section class=\"products\">"
        "  <article class=\"card\"><h2 class=\"title\">A</h2><span class=\"price\">$10.00</span></article>"
        "  <article class=\"card\"><h2 class=\"title\">B</h2><span class=\"price\">$20.00</span></article>"
        "  <article class=\"card\"><h2 class=\"title\">C</h2><span class=\"price\">$30.00</span></article>"
        "</section></div></body></html>";
    {
        char *c = eidos_extract_html_with_diag(model, wrapper_changed.data(), wrapper_changed.size(), nullptr);
        REQUIRE(c != nullptr);
        const auto res = jsoncons::json::parse(c);
        eidos_free_string(c);
        REQUIRE(res["diagnostics"]["container"]["found"].as<bool>());
        REQUIRE_FALSE(res["diagnostics"]["container"]["matched_via_anchor"].as<bool>());
        REQUIRE(res["diagnostics"]["container"]["broken_anchor_step"].as<int>() >= 0);
    }

    // 2. Container completely missing (CAPTCHA / 404 page)
    const std::string missing_page = "<html><body><h1>404 Not Found</h1></body></html>";
    {
        char *c = eidos_extract_html_with_diag(model, missing_page.data(), missing_page.size(), nullptr);
        REQUIRE(c != nullptr);
        const auto res = jsoncons::json::parse(c);
        eidos_free_string(c);
        REQUIRE(res["records"].empty());
        REQUIRE_FALSE(res["diagnostics"]["healthy"].as<bool>());
        REQUIRE_FALSE(res["diagnostics"]["container"]["found"].as<bool>());
        bool has_gate = false;
        for (const auto &g : res["diagnostics"]["failed_gates"].array_range()) {
            if (g.as<std::string>() == "container_not_found") has_gate = true;
        }
        REQUIRE(has_gate);
    }

    // 3. Required slot fill-rate drop (price missing in 2 of 3 cards)
    const std::string missing_price =
        "<html><body><main id=\"catalog\"><section class=\"products\">"
        "  <article class=\"card\"><h2 class=\"title\">A</h2><span class=\"price\">$10.00</span></article>"
        "  <article class=\"card\"><h2 class=\"title\">B</h2></article>"
        "  <article class=\"card\"><h2 class=\"title\">C</h2></article>"
        "</section></main></body></html>";
    {
        char *c = eidos_extract_html_with_diag(model, missing_price.data(), missing_price.size(), nullptr);
        REQUIRE(c != nullptr);
        const auto res = jsoncons::json::parse(c);
        eidos_free_string(c);
        REQUIRE_FALSE(res["diagnostics"]["healthy"].as<bool>());
        bool has_fill_gate = false;
        for (const auto &g : res["diagnostics"]["failed_gates"].array_range()) {
            if (g.as<std::string>() == "required_slot_fill_rate:price") has_fill_gate = true;
        }
        REQUIRE(has_fill_gate);
    }

    // 4. Type drift (price now contains non-currency text)
    const std::string type_drift =
        "<html><body><main id=\"catalog\"><section class=\"products\">"
        "  <article class=\"card\"><h2 class=\"title\">A</h2><span class=\"price\">Contact us</span></article>"
        "  <article class=\"card\"><h2 class=\"title\">B</h2><span class=\"price\">Call for quote</span></article>"
        "  <article class=\"card\"><h2 class=\"title\">C</h2><span class=\"price\">Out of stock</span></article>"
        "</section></main></body></html>";
    {
        char *c = eidos_extract_html_with_diag(model, type_drift.data(), type_drift.size(), nullptr);
        REQUIRE(c != nullptr);
        const auto res = jsoncons::json::parse(c);
        eidos_free_string(c);
        REQUIRE_FALSE(res["diagnostics"]["healthy"].as<bool>());
        bool has_type_gate = false;
        for (const auto &g : res["diagnostics"]["failed_gates"].array_range()) {
            if (g.as<std::string>() == "slot_type_drift:price") has_type_gate = true;
        }
        REQUIRE(has_type_gate);
    }

    // 5. Cardinality drop gate
    const std::string single_card =
        "<html><body><main id=\"catalog\"><section class=\"products\">"
        "  <article class=\"card\"><h2 class=\"title\">A</h2><span class=\"price\">$10.00</span></article>"
        "</section></main></body></html>";
    {
        eidos_diag_config_t dcfg = eidos_default_diag_config();
        dcfg.max_cardinality_drop_ratio = 0.50f;
        char *c = eidos_extract_html_with_diag(model, single_card.data(), single_card.size(), &dcfg);
        REQUIRE(c != nullptr);
        const auto res = jsoncons::json::parse(c);
        eidos_free_string(c);
        REQUIRE_FALSE(res["diagnostics"]["healthy"].as<bool>());
        bool has_card_gate = false;
        for (const auto &g : res["diagnostics"]["failed_gates"].array_range()) {
            if (g.as<std::string>() == "cardinality_drop") has_card_gate = true;
        }
        REQUIRE(has_card_gate);
    }

    // 5b. Structural SimHash drift gate
    const std::string mutated_cards =
        "<html><body><main id=\"catalog\"><section class=\"products\">"
        "  <article class=\"card\"><h2 class=\"title\">A</h2><span class=\"badge\">X</span><span class=\"price\">$10.00</span><em>1</em><i>2</i><small>promo</small><u>info</u></article>"
        "  <article class=\"card\"><h2 class=\"title\">B</h2><span class=\"badge\">Y</span><span class=\"price\">$20.00</span><em>3</em><i>4</i><small>promo</small><u>info</u></article>"
        "</section></main></body></html>";
    {
        eidos_diag_config_t dcfg = eidos_default_diag_config();
        dcfg.max_simhash_hamming = 1;
        char *c = eidos_extract_html_with_diag(model, mutated_cards.data(), mutated_cards.size(), &dcfg);
        REQUIRE(c != nullptr);
        const auto res = jsoncons::json::parse(c);
        eidos_free_string(c);
        REQUIRE(res["diagnostics"]["structural_drift"]["avg_simhash_hamming"].as<double>() > 1.0);
        REQUIRE_FALSE(res["diagnostics"]["healthy"].as<bool>());
        bool has_sh_gate = false;
        for (const auto &g : res["diagnostics"]["failed_gates"].array_range()) {
            if (g.as<std::string>() == "structural_simhash_drift") has_sh_gate = true;
        }
        REQUIRE(has_sh_gate);
    }

    // 6. Blank HTML returns valid unhealthy diagnostics JSON
    {
        char *c = eidos_extract_html_with_diag(model, "   ", 3, nullptr);
        REQUIRE(c != nullptr);
        const auto res = jsoncons::json::parse(c);
        eidos_free_string(c);
        REQUIRE(res["records"].empty());
        REQUIRE_FALSE(res["diagnostics"]["healthy"].as<bool>());
    }

    eidos_free_model(model);
}

// ===== Hardening additions =====

namespace {

std::string hd_page(int n_cards, int n_with_price) {
    std::string h = "<html><body><main id=\"catalog\"><section class=\"products\">";
    for (int i = 0; i < n_cards; ++i) {
        h += "<article class=\"card\"><h2 class=\"title\">T" + std::to_string(i) + "</h2>";
        if (i < n_with_price) {
            h += "<span class=\"price\">$" + std::to_string(10 + i) + ".00</span>";
        }
        h += "<a class=\"buy\" href=\"/p/" + std::to_string(i) + "\">Buy</a></article>";
    }
    h += "</section></main></body></html>";
    return h;
}

jsoncons::json hd_diag(const eidos_model_t *m, const std::string &html, const eidos_diag_config_t *cfg) {
    char *c = eidos_extract_html_with_diag(m, html.data(), html.size(), cfg);
    REQUIRE(c != nullptr);
    std::string s(c);
    eidos_free_string(c);
    return jsoncons::json::parse(s);
}

bool hd_has_gate(const jsoncons::json &res, const std::string &gate) {
    for (const auto &g : res["diagnostics"]["failed_gates"].array_range()) {
        if (g.as<std::string>() == gate) return true;
    }
    return false;
}

} // namespace

TEST_CASE("Diagnostics: min_record_count gate triggers exactly below the threshold", "[diagnostics][hardening]") {
    eidos_model_t *model = fit_required_cards_model();
    const std::string page = hd_page(3, 3);
    eidos_diag_config_t cfg = eidos_default_diag_config();

    cfg.min_record_count = 3; // exactly met
    auto ok = hd_diag(model, page, &cfg);
    REQUIRE(ok["records"].size() == 3);
    REQUIRE_FALSE(hd_has_gate(ok, "min_record_count"));
    REQUIRE(ok["diagnostics"]["healthy"].as<bool>());

    cfg.min_record_count = 4; // one short
    auto bad = hd_diag(model, page, &cfg);
    REQUIRE(hd_has_gate(bad, "min_record_count"));
    REQUIRE_FALSE(bad["diagnostics"]["healthy"].as<bool>());
    eidos_free_model(model);
}

TEST_CASE("Diagnostics: required-slot fill-rate gate is inclusive at the threshold", "[diagnostics][hardening]") {
    eidos_model_t *model = fit_required_cards_model();
    eidos_diag_config_t cfg = eidos_default_diag_config(); // min fill 0.90

    const auto at_threshold = hd_diag(model, hd_page(10, 9), &cfg); // 9/10 == 0.90 -> passes
    REQUIRE(at_threshold["records"].size() == 10);
    REQUIRE_FALSE(hd_has_gate(at_threshold, "required_slot_fill_rate:price"));

    const auto below = hd_diag(model, hd_page(10, 8), &cfg);         // 0.80 -> fails
    REQUIRE(hd_has_gate(below, "required_slot_fill_rate:price"));
    for (const auto &s : below["diagnostics"]["slots"].array_range()) {
        if (s["name"].as<std::string>() == "price") {
            REQUIRE(s["populated_records"].as<int>() == 8);
            REQUIRE(s["fill_rate"].as<double>() == 0.8);
        }
    }
    eidos_free_model(model);
}

TEST_CASE("Diagnostics: cardinality-drop gate uses baseline minimum and strict boundary", "[diagnostics][hardening]") {
    eidos_model_t *model = fit_required_cards_model(); // trained on 3 records
    eidos_diag_config_t cfg = eidos_default_diag_config();
    cfg.max_cardinality_drop_ratio = 0.5f; // min expected = 1.5 records

    const auto two = hd_diag(model, hd_page(2, 2), &cfg);
    REQUIRE_FALSE(hd_has_gate(two, "cardinality_drop"));
    REQUIRE(two["diagnostics"]["cardinality"]["baseline_min"].as<int>() == 3);
    REQUIRE(two["diagnostics"]["cardinality"]["delta"].as<int>() == -1);

    const auto one = hd_diag(model, hd_page(1, 1), &cfg);
    // a single <article> in a list container is not a repeating record set; either 0 or 1 records are an
    // unambiguous drop below 1.5
    REQUIRE(hd_has_gate(one, "cardinality_drop"));

    // Disabled (0.0) => never flagged regardless of drop.
    cfg.max_cardinality_drop_ratio = 0.0f;
    REQUIRE_FALSE(hd_has_gate(hd_diag(model, hd_page(2, 2), &cfg), "cardinality_drop"));
    eidos_free_model(model);
}

TEST_CASE("Diagnostics: blank and unparsable inputs yield a complete unhealthy report", "[diagnostics][hardening]") {
    eidos_model_t *model = fit_required_cards_model();
    for (const std::string &input : {std::string("   \n\t "), std::string("<html><body><h1>CAPTCHA</h1></body></html>")}) {
        INFO("input: " << input);
        const auto res = hd_diag(model, input, nullptr);
        REQUIRE(res["records"].is_array());
        REQUIRE(res["records"].empty());
        const auto &d = res["diagnostics"];
        REQUIRE_FALSE(d["healthy"].as<bool>());
        REQUIRE_FALSE(d["failed_gates"].empty());
        REQUIRE_FALSE(d["container"]["found"].as<bool>());
        REQUIRE(d["cardinality"]["extracted_records"].as<int>() == 0);
        // Every model slot is still reported, with zero populated records.
        REQUIRE_FALSE(d["slots"].empty());
        for (const auto &s : d["slots"].array_range()) {
            REQUIRE(s["populated_records"].as<int>() == 0);
            REQUIRE(s["fill_rate"].as<double>() == 0.0);
        }
    }
    eidos_free_model(model);
}

TEST_CASE("Diagnostic records are identical to plain extraction records", "[diagnostics][hardening]") {
    eidos_model_t *model = fit_required_cards_model();
    const std::string page = hd_page(6, 6);
    char *plain_c = eidos_extract_html_json(model, page.data(), page.size());
    REQUIRE(plain_c != nullptr);
    const auto plain = jsoncons::json::parse(plain_c);
    eidos_free_string(plain_c);
    const auto diag = hd_diag(model, page, nullptr);
    REQUIRE(diag["records"] == plain["records"]);
    REQUIRE(diag["diagnostics"]["cardinality"]["extracted_records"].as<size_t>() == plain["records"].size());
    eidos_free_model(model);
}
