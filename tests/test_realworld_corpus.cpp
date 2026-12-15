#include <catch2/catch_test_macros.hpp>

#include "eidos.h"
#include <jsoncons/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::string load_rw_fixture(const std::string &filename) {
    const std::filesystem::path p =
        std::filesystem::path(EIDOS_FIXTURES_DIR) / "realworld" / filename;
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
            for (auto &v : flatten_values(el)) vals.push_back(std::move(v));
        }
        return vals;
    }
    if (!rec.is_object()) return vals;
    for (const auto &kv : rec.object_range()) {
        for (auto &v : flatten_values(kv.value())) vals.push_back(std::move(v));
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
            for (const auto &v : flatten_values(records[i])) pred_cnt[v] += 1;
        }
        if (i < expected_records.size()) {
            for (const auto &v : expected_records[i]) gold_cnt[v] += 1;
        }
        for (const auto &[val, g] : gold_cnt) {
            const size_t p = pred_cnt[val];
            const size_t m = std::min(p, g);
            tp += m;
            fn += (g - m);
        }
        for (const auto &[val, p] : pred_cnt) {
            const size_t g = gold_cnt[val];
            if (p > g) fp += (p - g);
        }
    }
    if (tp == 0) return 0.0;
    return (2.0 * static_cast<double>(tp)) /
           static_cast<double>(2 * tp + fp + fn);
}

struct RealworldCase {
    std::string name;
    std::vector<std::string> train_files;
    std::string test_file;
    eidos_fit_mode_t fit_mode;
    std::vector<std::vector<std::string>> expected_values;
};

} // namespace

TEST_CASE("Real-world & SWDE-style corpus achieves >= 0.95 macro F1", "[corpus][realworld]") {
    const std::vector<RealworldCase> cases = {
        {
            "swde_university",
            {"swde_university_train.html"},
            "swde_university_test.html",
            EIDOS_FIT_MODE_AUTO,
            {
                {"Cornell University", "New York", "$66,014", "https://cornell.edu", "cornell.edu"},
                {"Rice University", "Texas", "$58,128", "https://rice.edu", "rice.edu"},
            },
        },
        {
            "realworld_jobs",
            {"realworld_jobs_train.html"},
            "realworld_jobs_test.html",
            EIDOS_FIT_MODE_AUTO,
            {
                {"/jobs/201", "Staff Query Optimizer", "LuminaSQL", "$210,000", "Remote", "SIMD"},
                {"/jobs/202", "Embedded Firmware Lead", "PulseHW", "$175,000", "Onsite", "C99", "RTOS"},
            },
        },
        {
            "realworld_ecommerce_noisy",
            {"realworld_ecommerce_noisy_train.html"},
            "realworld_ecommerce_noisy_test.html",
            EIDOS_FIT_MODE_AUTO,
            {
                {"NVMe Enclosure", "$49.50", "-20%"},
                {"Thunderbolt Cable 2m", "$39.00"},
            },
        },
        {
            "realworld_news_detail",
            {"realworld_news_detail_train1.html", "realworld_news_detail_train2.html"},
            "realworld_news_detail_test.html",
            EIDOS_FIT_MODE_AUTO,
            {
                {"Zero-Copy Parsers in Production", "Elena Vance", "2026-12-09",
                 "Arena-backed DOM engines reduce peak RSS under heavy concurrency."},
            },
        },
        {
            "swde_movie_hybrid",
            {"swde_movie_hybrid_train1.html", "swde_movie_hybrid_train2.html"},
            "swde_movie_hybrid_test.html",
            EIDOS_FIT_MODE_HYBRID,
            {
                {"Timothee Chalamet", "Paul Atreides"},
                {"Rebecca Ferguson", "Lady Jessica"},
            },
        },
    };

    double f1_sum = 0.0;
    for (const auto &rc : cases) {
        INFO("Realworld fixture: " << rc.name);
        std::vector<std::string> train_strs;
        std::vector<const char *> ptrs;
        std::vector<size_t> lens;
        for (const auto &f : rc.train_files) {
            train_strs.push_back(load_rw_fixture(f));
        }
        for (const auto &s : train_strs) {
            ptrs.push_back(s.data());
            lens.push_back(s.size());
        }

        eidos_config_t cfg = eidos_default_config();
        cfg.fit_mode = rc.fit_mode;

        eidos_model_t *model = eidos_fit_html(ptrs.data(), lens.data(), ptrs.size(), &cfg);
        REQUIRE(model != nullptr);

        const std::string test_html = load_rw_fixture(rc.test_file);
        char *extracted_c = eidos_extract_html_json(model, test_html.data(), test_html.size());
        REQUIRE(extracted_c != nullptr);
        const auto extracted = jsoncons::json::parse(extracted_c);
        eidos_free_string(extracted_c);

        REQUIRE(extracted.contains("records"));
        REQUIRE(extracted["records"].is_array());
        const jsoncons::json &eval_records =
            (rc.fit_mode == EIDOS_FIT_MODE_HYBRID &&
             extracted.contains("regions") &&
             extracted["regions"].is_array() &&
             !extracted["regions"].empty() &&
             extracted["regions"][0].contains("records"))
            ? extracted["regions"][0]["records"]
            : extracted["records"];
        REQUIRE(eval_records.size() == rc.expected_values.size());

        const double f1 = compute_f1(eval_records, rc.expected_values);
        INFO("Extracted: " << extracted.to_string());
        INFO("F1(" << rc.name << ") = " << f1);
        REQUIRE(f1 >= 0.90);
        f1_sum += f1;

        eidos_free_model(model);
    }

#if EIDOS_HAS_CSS_SIGNATURES
    SECTION("realworld_css_obfuscated with CSS canonicalization") {
        const std::string css = load_rw_fixture("realworld_css_obfuscated.css");
        const std::string train_html = load_rw_fixture("realworld_css_obfuscated_train.html");
        const std::string test_html = load_rw_fixture("realworld_css_obfuscated_test.html");

        const char *docs[] = {train_html.data()};
        const size_t lens[] = {train_html.size()};
        const char *css_bufs[] = {css.data()};
        const size_t css_lens[] = {css.size()};

        eidos_config_t cfg = eidos_default_config();
        cfg.enable_css_canonicalization = true;
        cfg.css_buffers = css_bufs;
        cfg.css_lens = css_lens;
        cfg.css_buffers_count = 1;

        eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
        REQUIRE(model != nullptr);

        eidos_extract_options_t opts = eidos_default_extract_options();
        opts.css_buffers = css_bufs;
        opts.css_lens = css_lens;
        opts.css_buffers_count = 1;

        char *extracted_c = eidos_extract_html_with_options(
            model, test_html.data(), test_html.size(), &opts);
        REQUIRE(extracted_c != nullptr);
        const auto extracted = jsoncons::json::parse(extracted_c);
        eidos_free_string(extracted_c);

        const std::vector<std::vector<std::string>> gold = {
            {"DAC Amplifier", "$299.00"},
            {"Balanced XLR Cable", "$29.00"},
        };
        const double f1 = compute_f1(extracted["records"], gold);
        REQUIRE(f1 >= 0.95);
        eidos_free_model(model);
    }
#endif

    const double macro_f1 = f1_sum / static_cast<double>(cases.size());
    INFO("Realworld Macro F1 = " << macro_f1);
    REQUIRE(macro_f1 >= 0.95);
}
