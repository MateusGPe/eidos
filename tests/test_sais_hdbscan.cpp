#include <catch2/catch_test_macros.hpp>

#include "eidos.h"
#include "mdr_cluster.hpp"

#include <jsoncons/json.hpp>

#include <cstdint>
#include <string>
#include <vector>

TEST_CASE("SA-IS: matches doubling suffix array across edge and random sequences", "[sais][suffix_array]") {
    const std::vector<std::vector<uint32_t>> cases = {
        {},
        {42},
        {7, 7, 7, 7, 7},
        {1, 2, 1, 2, 1, 2, 3, 1, 2},
        {1000, 5, 1000, 5, 200, 5, 1000, 1},
        {9, 8, 7, 6, 5, 4, 3, 2, 1, 0},
        {1, 3, 2, 3, 1, 3, 2, 3, 4, 1, 3, 2, 3, 1}
    };

    for (const auto &seq : cases) {
        const auto expected = eidos::build_suffix_array(seq);
        const auto actual = eidos::build_suffix_array_sais(seq);
        CHECK(actual == expected);
    }
}

TEST_CASE("HDBSCAN: clusters dense SimHash groups and marks outliers as noise", "[hdbscan][clustering]") {
    const std::vector<uint64_t> hashes = {
        0x0000000000000000ULL,
        0x0000000000000001ULL,
        0x0000000000000003ULL,
        0x0000000000000007ULL,
        0xFFFFFFFFFFFFFFFFULL,
        0xFFFFFFFFFFFFFFFEULL,
        0xFFFFFFFFFFFFFFFCULL,
        0xFFFFFFFFFFFFFFF8ULL,
        0x0F0F0F0F0F0F0F0FULL // isolated outlier
    };

    const auto labels = eidos::hdbscan_simhash_clusters(hashes, 3);
    REQUIRE(labels.size() == hashes.size());
    CHECK(labels[0] >= 0);
    CHECK(labels[0] == labels[1]);
    CHECK(labels[1] == labels[2]);
    CHECK(labels[2] == labels[3]);
    CHECK(labels[4] >= 0);
    CHECK(labels[4] == labels[5]);
    CHECK(labels[5] == labels[6]);
    CHECK(labels[6] == labels[7]);
    CHECK(labels[0] != labels[4]);
    CHECK(labels[8] == -1);
}

TEST_CASE("SA-IS + HDBSCAN: end-to-end MDR discovery with gated options", "[sais][hdbscan][mdr]") {
    const std::string html = R"HTML(
        <div class="products">
            <div class="item"><h3>Item 1</h3><span>$11</span></div>
            <div class="item"><h3>Item 2</h3><span>$22</span></div>
            <div class="item"><h3>Item 3</h3><span>$33</span></div>
            <div class="item"><h3>Item 4</h3><span>$44</span></div>
        </div>
    )HTML";

    eidos_config_t cfg = eidos_default_config();
    cfg.enable_sais_suffix_array = true;
    cfg.enable_hdbscan_clustering = true;

    const char *htmls[] = {html.c_str()};
    const size_t lens[] = {html.size()};
    eidos_model_t *model = eidos_fit_html(htmls, lens, 1, &cfg);
    REQUIRE(model != nullptr);

    char *out = eidos_extract_html_json(model, html.c_str(), html.size());
    REQUIRE(out != nullptr);
    const auto parsed = jsoncons::json::parse(out);
    eidos_free_string(out);
    REQUIRE(parsed["records"].size() == 4);

    eidos_free_model(model);
}
