#ifdef EIDOS_HAS_CSS_SIGNATURES

#include "eidos.h"
#include "eidos_css.h"
#include "eidos_css.hpp"

#include <catch2/catch_test_macros.hpp>
#include <jsoncons/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>

namespace {

std::string load_css_fixture(const std::string &filename) {
    const std::filesystem::path p =
        std::filesystem::path(EIDOS_FIXTURES_DIR) / "realworld" / "css" / filename;
    std::ifstream ifs(p, std::ios::binary);
    REQUIRE(ifs.is_open());
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return ss.str();
}

std::vector<std::string> flatten_values(const jsoncons::json &rec) {
    std::vector<std::string> vals;
    if (rec.is_string()) {
        vals.push_back(rec.as<std::string>());
        return vals;
    }
    if (rec.is_array()) {
        for (const auto &el : rec.array_range()) {
            for (auto &v : flatten_values(el)) {
                vals.push_back(std::move(v));
            }
        }
        return vals;
    }
    if (!rec.is_object()) {
        return vals;
    }
    for (const auto &kv : rec.object_range()) {
        for (auto &v : flatten_values(kv.value())) {
            vals.push_back(std::move(v));
        }
    }
    return vals;
}

double compute_f1(const jsoncons::json &records,
                  const std::vector<std::vector<std::string>> &expected_records) {
    size_t tp = 0;
    size_t fp = 0;
    size_t fn = 0;
    const size_t n = std::max(records.size(), expected_records.size());
    for (size_t i = 0; i < n; ++i) {
        std::map<std::string, size_t> pred_cnt;
        std::map<std::string, size_t> gold_cnt;
        if (i < records.size()) {
            for (const auto &v : flatten_values(records[i])) {
                pred_cnt[v] += 1;
            }
        }
        if (i < expected_records.size()) {
            for (const auto &v : expected_records[i]) {
                gold_cnt[v] += 1;
            }
        }
        for (const auto &[val, g] : gold_cnt) {
            const size_t p = pred_cnt[val];
            const size_t m = std::min(p, g);
            tp += m;
            fn += (g - m);
        }
        for (const auto &[val, p] : pred_cnt) {
            const size_t g = gold_cnt[val];
            if (p > g) {
                fp += (p - g);
            }
        }
    }
    if (tp == 0) {
        return 0.0;
    }
    return (2.0 * static_cast<double>(tp)) / static_cast<double>(2 * tp + fp + fn);
}

jsoncons::json fit_roundtrip_and_extract(
    const std::string &train_css,
    const std::string &train_html,
    const std::string &test_css,
    const std::string &test_html,
    std::string *out_xsel2 = nullptr) {
    const char *docs[] = {train_html.c_str()};
    const size_t lens[] = {train_html.size()};
    const char *train_css_bufs[] = {train_css.c_str()};
    const size_t train_css_lens[] = {train_css.size()};

    eidos_config_t cfg = eidos_default_config();
    cfg.enable_css_canonicalization = true;
    cfg.css_buffers = train_css_bufs;
    cfg.css_lens = train_css_lens;
    cfg.css_buffers_count = 1;

    eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(model != nullptr);

    char *rules_raw = eidos_save_rules_json(model);
    REQUIRE(rules_raw != nullptr);
    const std::string rules_json(rules_raw);
    eidos_free_string(rules_raw);
    eidos_free_model(model);

    eidos_model_t *reloaded = eidos_load_rules_json(rules_json.data(), rules_json.size());
    REQUIRE(reloaded != nullptr);

    if (out_xsel2 != nullptr) {
        char *xsel2_raw = eidos_export_xsel2_spec(reloaded);
        REQUIRE(xsel2_raw != nullptr);
        *out_xsel2 = xsel2_raw;
        eidos_free_string(xsel2_raw);
    }

    const char *test_css_bufs[] = {test_css.c_str()};
    const size_t test_css_lens[] = {test_css.size()};
    eidos_extract_options_t opts = eidos_default_extract_options();
    opts.css_buffers = test_css_bufs;
    opts.css_lens = test_css_lens;
    opts.css_buffers_count = 1;

    char *out_raw = eidos_extract_html_with_options(reloaded, test_html.data(), test_html.size(), &opts);
    REQUIRE(out_raw != nullptr);
    auto parsed = jsoncons::json::parse(out_raw);
    eidos_free_string(out_raw);
    eidos_free_model(reloaded);
    return parsed;
}

} // namespace

TEST_CASE("Real-data Styled-Components rotation with @media, pseudo-states, and value drift", "[css][realworld]") {
    const std::string v1_css = load_css_fixture("styled_ecommerce_v1.css");
    const std::string v1_html = load_css_fixture("styled_ecommerce_v1.html");
    const std::string v2_css = load_css_fixture("styled_ecommerce_v2.css");
    const std::string v2_html = load_css_fixture("styled_ecommerce_v2.html");

    std::string xsel2;
    const auto res = fit_roundtrip_and_extract(v1_css, v1_html, v2_css, v2_html, &xsel2);
    REQUIRE(res.contains("records"));
    REQUIRE(res["records"].size() == 2);

    const std::vector<std::vector<std::string>> expected = {
        {"Ergonomic Split Mouse", "$89.50", "In Stock"},
        {"NVMe Thunderbolt Enclosure", "$149.00", "Best Seller"},
    };
    CHECK(compute_f1(res["records"], expected) == 1.0);
    CHECK(xsel2.find("eidos-css:") == std::string::npos);

    // Verify @media and :hover scoping in store
    const auto store = eidos::css::analyze_css_and_html({v1_css}, {v1_html});
    bool saw_media_grid = false;
    bool saw_hover_card = false;
    for (const auto &sig : store.signatures) {
        if (sig.class_name == "sc-grid-a1b2c3") {
            for (const auto &d : sig.declarations) {
                if (d.property == "@media|grid-template-columns") saw_media_grid = true;
            }
        }
        if (sig.class_name == "sc-card-d4e5f6") {
            for (const auto &d : sig.declarations) {
                if (d.property == ":hover|background-color") saw_hover_card = true;
            }
        }
    }
    CHECK(saw_media_grid);
    CHECK(saw_hover_card);
}

TEST_CASE("Real-data CSS Modules with @layer/@supports, semantic preservation, and colliding group_id disambiguation", "[css][realworld]") {
    const std::string v1_css = load_css_fixture("css_modules_jobs_v1.css");
    const std::string v1_html = load_css_fixture("css_modules_jobs_v1.html");
    const std::string v2_css = load_css_fixture("css_modules_jobs_v2.css");
    const std::string v2_html = load_css_fixture("css_modules_jobs_v2.html");

    const auto res = fit_roundtrip_and_extract(v1_css, v1_html, v2_css, v2_html);
    REQUIRE(res.contains("records"));
    REQUIRE(res["records"].size() == 2);

    const std::vector<std::vector<std::string>> expected = {
        {"Distributed Storage Lead", "QuorumIO", "$225,000", "Remote"},
        {"Runtime Performance Engineer", "AetherVM", "$205,000", "Hybrid"},
    };
    CHECK(compute_f1(res["records"], expected) == 1.0);

    // Verify semantic classes are NOT matched and Promo_box vs JobCard_box get distinct group_ids
    const auto s1 = eidos::css::analyze_css_and_html({v1_css}, {v1_html});
    const auto s2 = eidos::css::analyze_css_and_html({v2_css}, {v2_html});
    const auto matched = eidos::css::match_classes_to_groups(s2, s1);

    CHECK(matched.count("site-header") == 0);
    CHECK(matched.count("badge") == 0);
    CHECK(matched.count("job-meta") == 0);

    REQUIRE(matched.count("Promo_box__c1d2e") == 1);
    REQUIRE(matched.count("JobCard_box__f3g4h") == 1);
    CHECK(matched.at("Promo_box__c1d2e") != matched.at("JobCard_box__f3g4h"));
}

TEST_CASE("Real-data minified atomic feed with inline styles and eidos_distill_html", "[css][realworld]") {
    const std::string v1_css = load_css_fixture("minified_atomic_feed_v1.css");
    const std::string v1_html = load_css_fixture("minified_atomic_feed_v1.html");
    const std::string v2_css = load_css_fixture("minified_atomic_feed_v2.css");
    const std::string v2_html = load_css_fixture("minified_atomic_feed_v2.html");

    const auto res = fit_roundtrip_and_extract(v1_css, v1_html, v2_css, v2_html);
    REQUIRE(res.contains("records"));
    REQUIRE(res["records"].size() == 2);

    const std::vector<std::vector<std::string>> expected = {
        {"Lexbor CSS AST", "Subject-only selector attribution with @media scoping.", "Compiler", "Verified"},
        {"ASan Clean Pipeline", "Every C11 ABI boundary verified with zero leaks.", "Quality", "Verified"},
    };
    CHECK(compute_f1(res["records"], expected) == 1.0);

    const char *css_bufs[] = {v1_css.c_str()};
    const size_t css_lens[] = {v1_css.size()};
    eidos_distill_config_t dcfg = eidos_default_distill_config();
    dcfg.enable_css_canonicalization = true;
    dcfg.css_buffers = css_bufs;
    dcfg.css_lens = css_lens;
    dcfg.css_buffers_count = 1;

    char *distilled_raw = eidos_distill_html(v1_html.data(), v1_html.size(), &dcfg);
    REQUIRE(distilled_raw != nullptr);
    const std::string distilled(distilled_raw);
    eidos_free_string(distilled_raw);
    CHECK(distilled.find("eidos-css:grp_") != std::string::npos);
}

TEST_CASE("Large 400-rule CSS stress test is deterministic across shuffled rule order", "[css][realworld][determinism]") {
    std::vector<std::string> rules;
    std::string html = "<html><body><main><ul>";
    for (int i = 0; i < 400; ++i) {
        const std::string cls = "sc-r" + std::to_string(1000 + i) + "x";
        std::string r = "." + cls + " { display: flex; padding: " + std::to_string((i % 5) * 4) +
                        "px; color: #" + std::to_string(100 + (i % 9) * 111).substr(0, 3) +
                        "; margin: 0px; }";
        if (i % 4 == 0) {
            r += " @media (min-width: 768px) { ." + cls + " { gap: 12px; } }";
        }
        if (i % 5 == 0) {
            r += " ." + cls + ":hover { opacity: 0.9; }";
        }
        rules.push_back(std::move(r));
        if (i < 40) {
            html += "<li class=\"" + cls + "\"><span>Item " + std::to_string(i) + "</span></li>";
        }
    }
    // Malformed fragment that must not crash or corrupt parsing
    rules.push_back(".broken-rule { color: ; ??? : 123; }");
    html += "</ul></main></body></html>";

    std::string css_forward;
    for (const auto &r : rules) {
        css_forward += r + "\n";
    }
    std::string css_reverse;
    for (auto it = rules.rbegin(); it != rules.rend(); ++it) {
        css_reverse += *it + "\n";
    }

    const auto s1 = eidos::css::analyze_css_and_html({css_forward}, {html});
    const auto s2 = eidos::css::analyze_css_and_html({css_reverse}, {html});
    CHECK(eidos::css::export_signatures_json(s1) == eidos::css::export_signatures_json(s2));
    CHECK(s1.signatures.size() >= 400);
}

TEST_CASE("Optional local test_samples real HTML CSS smoke test", "[css][realworld][local]") {
    namespace fs = std::filesystem;
    const fs::path samples_dir = fs::path(EIDOS_FIXTURES_DIR).parent_path().parent_path() / "test_samples";
    if (!fs::exists(samples_dir) || !fs::is_directory(samples_dir)) {
        SUCCEED("test_samples/ not present; skipping local smoke test");
        return;
    }

    std::vector<fs::path> html_files;
    for (const auto &entry : fs::directory_iterator(samples_dir)) {
        if (entry.is_regular_file() && entry.path().extension() == ".html") {
            html_files.push_back(entry.path());
        }
    }
    std::sort(html_files.begin(), html_files.end());
    if (html_files.empty()) {
        SUCCEED("No .html files in test_samples/; skipping");
        return;
    }

    const size_t limit = std::min<size_t>(3, html_files.size());
    std::vector<std::string> docs;
    std::vector<std::string_view> doc_views;
    for (size_t i = 0; i < limit; ++i) {
        std::ifstream ifs(html_files[i], std::ios::binary);
        REQUIRE(ifs.is_open());
        std::ostringstream ss;
        ss << ifs.rdbuf();
        docs.push_back(ss.str());
    }
    for (const auto &d : docs) {
        doc_views.emplace_back(d);
    }

    const auto store_a = eidos::css::analyze_css_and_html({}, doc_views);
    const auto store_b = eidos::css::analyze_css_and_html({}, doc_views);
    const std::string json_a = eidos::css::export_signatures_json(store_a);
    const std::string json_b = eidos::css::export_signatures_json(store_b);
    CHECK(json_a == json_b);

    eidos::css::CssSignatureStore reimported;
    std::string err;
    REQUIRE(eidos::css::import_signatures_json(json_a, reimported, &err));
    CHECK(reimported.signatures.size() == store_a.signatures.size());

    eidos_distill_config_t dcfg = eidos_default_distill_config();
    dcfg.enable_css_canonicalization = true;
    char *distilled = eidos_distill_html(docs[0].data(), docs[0].size(), &dcfg);
    REQUIRE(distilled != nullptr);
    eidos_free_string(distilled);
}

#endif // EIDOS_HAS_CSS_SIGNATURES
