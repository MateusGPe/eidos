#include <catch2/catch_test_macros.hpp>

#include "eidos.h"
#include "jinja2_test_helper.hpp"
#include <jsoncons/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::string load_fixture(const std::string &filename) {
    const std::filesystem::path p = std::filesystem::path(EIDOS_FIXTURES_DIR) / filename;
    std::ifstream ifs(p, std::ios::binary);
    REQUIRE(ifs.is_open());
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return ss.str();
}

std::vector<std::string> flatten_record_values(const jsoncons::json &rec) {
    std::vector<std::string> vals;
    if (!rec.is_object()) {
        return vals;
    }
    for (const auto &kv : rec.object_range()) {
        if (kv.value().is_string()) {
            vals.push_back(kv.value().as<std::string>());
        } else if (kv.value().is_array()) {
            for (const auto &el : kv.value().array_range()) {
                if (el.is_string()) {
                    vals.push_back(el.as<std::string>());
                }
            }
        }
    }
    return vals;
}

double compute_record_set_f1(const jsoncons::json &records,
                               const std::vector<std::vector<std::string>> &expected_records) {
    size_t tp = 0;
    size_t fp = 0;
    size_t fn = 0;

    const size_t n = std::max(records.size(), expected_records.size());
    for (size_t i = 0; i < n; ++i) {
        std::map<std::string, size_t> pred_cnt;
        std::map<std::string, size_t> gold_cnt;

        if (i < records.size()) {
            for (const auto &v : flatten_record_values(records[i])) {
                pred_cnt[v] += 1;
            }
        }
        if (i < expected_records.size()) {
            for (const auto &v : expected_records[i]) {
                gold_cnt[v] += 1;
            }
        }

        for (const auto &[k, pc] : pred_cnt) {
            const size_t gc = gold_cnt.count(k) ? gold_cnt[k] : 0;
            const size_t matched = std::min(pc, gc);
            tp += matched;
            if (pc > gc) fp += (pc - gc);
        }
        for (const auto &[k, gc] : gold_cnt) {
            const size_t pc = pred_cnt.count(k) ? pred_cnt[k] : 0;
            if (gc > pc) fn += (gc - pc);
        }
    }

    if (tp == 0) return 0.0;
    const double prec = static_cast<double>(tp) / static_cast<double>(tp + fp);
    const double rec = static_cast<double>(tp) / static_cast<double>(tp + fn);
    return (2.0 * prec * rec) / (prec + rec);
}

struct FixtureCase {
    std::string name;
    std::vector<std::string> train_files;
    std::string test_file;
    std::vector<std::vector<std::string>> expected_values;
};

} // namespace

TEST_CASE("10-fixture corpus achieves >= 0.95 macro F1 and Jinja2 round-trip fidelity", "[corpus]") {
    const std::vector<FixtureCase> cases = {
        {
            "01_ecommerce_cards",
            {"01_ecommerce_cards_train.html"},
            "01_ecommerce_cards_test.html",
            {
                {"/img/dac.jpg", "Desktop DAC", "Desktop DAC", "$199.00", "/item/dac"},
                {"/img/stand.jpg", "Monitor Stand", "Monitor Stand", "$79.00", "/item/stand"},
            }
        },
        {
            "02_tailwind_utility",
            {"02_tailwind_utility_train.html"},
            "02_tailwind_utility_test.html",
            {
                {"ring-2", "Dedicated Mini", "16 vCPU, 32 GB RAM", "$96.00"},
                {"Dedicated Ultra", "32 vCPU, 64 GB RAM", "$180.00"},
            }
        },
        {
            "03_css_in_js_hashes",
            {"03_css_in_js_hashes_train.html"},
            "03_css_in_js_hashes_test.html",
            {
                {"Delta Gateway", "SKU-201", "$150.00"},
                {"Epsilon Hub", "SKU-202", "$64.00"},
            }
        },
        {
            "04_optional_badges",
            {"04_optional_badges_train.html"},
            "04_optional_badges_test.html",
            {
                {"Audio Interface", "Hot", "$249.00", "$189.00", "4.9"},
                {"XLR Cable", "$14.00"},
            }
        },
        {
            "05_injected_ads",
            {"05_injected_ads_train.html"},
            "05_injected_ads_test.html",
            {
                {"RTX 5070", "$549.00", "/gpu-5070"},
                {"850W PSU", "$129.00", "/psu-850"},
            }
        },
        {
            "06_dl_specs",
            {"06_dl_specs_train.html"},
            "06_dl_specs_test.html",
            {
                {"Display", "14-inch OLED 120Hz"},
                {"Battery", "72 Wh Li-Po"},
            }
        },
        {
            "07_alternating_table",
            {"07_alternating_table_train.html"},
            "07_alternating_table_test.html",
            {
                {"AAPL", "$228.10", "Consumer hardware"},
                {"GOOG", "$192.30", "Search and AI"},
            }
        },
        {
            "08_forum_threads",
            {"08_forum_threads_train.html"},
            "08_forum_threads_test.html",
            {
                {"pinned", "/t/10", "WASM DOM Benchmarks", "dave", "2026-12-12", "31"},
                {"/t/11", "SimHash Thresholds", "eve", "2026-12-13", "5"},
            }
        },
        {
            "09_nested_tag_lists",
            {"09_nested_tag_lists_train.html"},
            "09_nested_tag_lists_test.html",
            {
                {"Suffix Array LCP", "Strings", "LCP", "MDR"},
                {"WebAssembly Bridges", "WASM", "Emscripten"},
            }
        },
        {
            "10_detail_pages",
            {"10_detail_pages_train1.html", "10_detail_pages_train2.html"},
            "10_detail_pages_test.html",
            {
                {"Sony WH-1000XM5", "Sony", "$349.00", "Noise-canceling wireless headphones."},
            }
        }
    };

    double f1_sum = 0.0;
    const eidos_config_t cfg = eidos_default_config();

    for (const auto &fc : cases) {
        INFO("Fixture: " << fc.name);
        std::vector<std::string> train_strs;
        std::vector<const char *> ptrs;
        std::vector<size_t> lens;
        for (const auto &tf : fc.train_files) {
            train_strs.push_back(load_fixture(tf));
        }
        for (const auto &s : train_strs) {
            ptrs.push_back(s.data());
            lens.push_back(s.size());
        }

        eidos_model_t *model = eidos_fit_html(ptrs.data(), lens.data(), ptrs.size(), &cfg);
        REQUIRE(model != nullptr);

        const std::string test_html = load_fixture(fc.test_file);
        char *extracted_c = eidos_extract_html_json(model, test_html.data(), test_html.size());
        REQUIRE(extracted_c != nullptr);
        const auto extracted = jsoncons::json::parse(extracted_c);
        eidos_free_string(extracted_c);

        REQUIRE(extracted.contains("records"));
        REQUIRE(extracted["records"].is_array());
        REQUIRE(extracted["records"].size() == fc.expected_values.size());

        const double f1 = compute_record_set_f1(extracted["records"], fc.expected_values);
        INFO("Extracted: " << extracted.to_string());
        INFO("F1(" << fc.name << ") = " << f1);
        REQUIRE(f1 >= 0.90);
        f1_sum += f1;

        // Verify Jinja2 template round-trip fidelity on unseen test extraction
        char *j2_c = eidos_emit_template(model, EIDOS_TEMPLATE_JINJA2);
        REQUIRE(j2_c != nullptr);
        const std::string j2(j2_c);
        eidos_free_string(j2_c);

        const std::string rendered = eidos_test::render_jinja2(j2, extracted);
        char *rt_c = eidos_extract_html_json(model, rendered.data(), rendered.size());
        REQUIRE(rt_c != nullptr);
        const auto rt_json = jsoncons::json::parse(rt_c);
        eidos_free_string(rt_c);
        REQUIRE(rt_json == extracted);

        eidos_free_model(model);
    }

    const double macro_f1 = f1_sum / static_cast<double>(cases.size());
    INFO("Corpus Macro F1 = " << macro_f1);
    REQUIRE(macro_f1 >= 0.95);
}

TEST_CASE("wanted_seeds end-to-end disambiguates sidebar vs main catalog", "[corpus]") {
    const std::string html =
        "<html><body>"
        "<aside class=\"sidebar\"><ul>"
        "  <li><a href=\"/c/a\">Audio</a><span>12</span></li>"
        "  <li><a href=\"/c/b\">Video</a><span>8</span></li>"
        "  <li><a href=\"/c/c\">Cables</a><span>19</span></li>"
        "</ul></aside>"
        "<section class=\"catalog\">"
        "  <div class=\"item\"><h3>Studio Monitor</h3><span class=\"price\">$399</span></div>"
        "  <div class=\"item\"><h3>Audio Mixer</h3><span class=\"price\">$249</span></div>"
        "</section>"
        "</body></html>";

    const char *seed = "Audio Mixer";
    eidos_config_t cfg = eidos_default_config();
    cfg.wanted_seeds = &seed;
    cfg.wanted_seeds_count = 1;

    const char *docs[] = {html.data()};
    const size_t lens[] = {html.size()};
    eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(model != nullptr);

    char *out_c = eidos_extract_html_json(model, html.data(), html.size());
    REQUIRE(out_c != nullptr);
    const auto parsed = jsoncons::json::parse(out_c);
    eidos_free_string(out_c);

    REQUIRE(parsed["records"].size() == 2);
    REQUIRE(parsed["records"][0]["heading"].as<std::string>() == "Studio Monitor");
    REQUIRE(parsed["records"][1]["heading"].as<std::string>() == "Audio Mixer");

    eidos_free_model(model);
}
