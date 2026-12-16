#include <catch2/catch_test_macros.hpp>

#include "ahocorasick.hpp"
#include "classifier.hpp"
#include "common/cetd_scorer.hpp"
#include "distiller.hpp"
#include "eidos.h"
#include "flat_dom.hpp"
#include <Document.h>
#include "induction/exalg_trinity.hpp"
#include "induction/hungarian_matcher.hpp"
#include "interner.hpp"
#include "mdr_cluster.hpp"

#if defined(LXQ_BACKEND_LEXBOR) || defined(EIDOS_HAS_CSS_SIGNATURES)
#include "eidos_css.h"
#endif

#include <jsoncons/json.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <memory>
#include <numeric>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace {

int64_t brute_force_hungarian(
    const std::vector<int64_t> &cost,
    uint32_t rows,
    uint32_t cols,
    int64_t reject_cost) {
    // Only for small matrices (rows <= 6, cols <= 6).
    std::vector<int32_t> col_perm(cols);
    std::iota(col_perm.begin(), col_perm.end(), 0);

    int64_t best = static_cast<int64_t>(rows) * reject_cost;
    // Try matching k = 0..min(rows, cols) pairs by iterating subsets of rows and permutations of cols
    // Simpler: pad to N = max(rows, cols) with reject_cost and test all N! permutations.
    const uint32_t n = std::max(rows, cols);
    std::vector<uint32_t> perm(n);
    std::iota(perm.begin(), perm.end(), 0);
    do {
        int64_t total = 0;
        for (uint32_t r = 0; r < rows; ++r) {
            const uint32_t c = perm[r];
            if (c < cols) {
                total += std::min(cost[static_cast<size_t>(r) * cols + c], reject_cost);
            } else {
                total += reject_cost;
            }
        }
        if (total < best) {
            best = total;
        }
    } while (std::next_permutation(perm.begin(), perm.end()));
    return best;
}

} // namespace

TEST_CASE("Flood/Property: SA-IS matches doubling suffix array and Kasai LCP invariants", "[flood][sais][suffix_array]") {
    std::mt19937_64 rng(0xE1D05A15ULL);

    // 1. Differential fuzzing across 300 random/adversarial sequences
    for (int iter = 0; iter < 300; ++iter) {
        const size_t len = (iter < 30) ? static_cast<size_t>(iter) : (1 + (rng() % 200));
        const uint32_t alphabet = (iter % 4 == 0) ? 2u : ((iter % 4 == 1) ? 5u : 1000000u);
        std::vector<uint32_t> seq(len);
        for (size_t i = 0; i < len; ++i) {
            seq[i] = static_cast<uint32_t>(rng() % alphabet);
        }

        const auto sa_doubling = eidos::build_suffix_array(seq);
        const auto sa_sais = eidos::build_suffix_array_sais(seq);
        REQUIRE(sa_sais == sa_doubling);
        REQUIRE(sa_sais.size() == len);

        if (len > 0) {
            std::vector<uint8_t> seen(len, 0);
            for (uint32_t p : sa_sais) {
                REQUIRE(p < len);
                REQUIRE(seen[p] == 0);
                seen[p] = 1;
            }
            const auto lcp = eidos::build_lcp_array(seq, sa_sais);
            REQUIRE(lcp.size() == len);
            CHECK(lcp[0] == 0);
            for (size_t i = 1; i < len; ++i) {
                const uint32_t a = sa_sais[i - 1];
                const uint32_t b = sa_sais[i];
                // Verify strict lexicographical ordering
                const bool lex_ok = std::lexicographical_compare(
                    seq.begin() + a, seq.end(),
                    seq.begin() + b, seq.end());
                REQUIRE(lex_ok);
                // Verify exact LCP value
                uint32_t expected_lcp = 0;
                while (a + expected_lcp < len && b + expected_lcp < len &&
                       seq[a + expected_lcp] == seq[b + expected_lcp]) {
                    ++expected_lcp;
                }
                REQUIRE(lcp[i] == expected_lcp);
            }
        }
    }

    // 2. Scale flood: 20,000-element sequence
    std::vector<uint32_t> big(20000);
    for (size_t i = 0; i < big.size(); ++i) {
        big[i] = static_cast<uint32_t>(rng() % 64);
    }
    const auto sa_big_sais = eidos::build_suffix_array_sais(big);
    const auto sa_big_doubling = eidos::build_suffix_array(big);
    REQUIRE(sa_big_sais == sa_big_doubling);
}

TEST_CASE("Flood/Property: Hungarian matcher matches brute-force optimal cost and handles extremes", "[flood][hungarian]") {
    std::mt19937_64 rng(0x48554E47ULL);

    // 1. Differential fuzzing on small rectangular matrices (up to 6x6)
    for (int iter = 0; iter < 250; ++iter) {
        const uint32_t rows = 1 + static_cast<uint32_t>(rng() % 6);
        const uint32_t cols = 1 + static_cast<uint32_t>(rng() % 6);
        const int64_t reject_cost = static_cast<int64_t>((rng() % 40) + 10);
        std::vector<int64_t> cost(static_cast<size_t>(rows) * cols);
        for (auto &v : cost) {
            v = static_cast<int64_t>(rng() % 80) - 20; // includes negative costs
        }

        const auto assign = eidos::solve_hungarian_assignment(cost, rows, cols, reject_cost);
        REQUIRE(assign.size() == rows);

        std::vector<uint8_t> used_col(cols, 0);
        int64_t actual_cost = 0;
        for (uint32_t r = 0; r < rows; ++r) {
            if (assign[r] < 0) {
                actual_cost += reject_cost;
            } else {
                const uint32_t c = static_cast<uint32_t>(assign[r]);
                REQUIRE(c < cols);
                REQUIRE(used_col[c] == 0);
                used_col[c] = 1;
                REQUIRE(cost[static_cast<size_t>(r) * cols + c] < reject_cost);
                actual_cost += cost[static_cast<size_t>(r) * cols + c];
            }
        }
        const int64_t optimal = brute_force_hungarian(cost, rows, cols, reject_cost);
        REQUIRE(actual_cost == optimal);
    }

    // 2. Extreme int64_t cost values (must not signed-overflow)
    {
        const int64_t big = std::numeric_limits<int64_t>::max() / 2;
        const std::vector<int64_t> extreme_cost = {
            -big, big,
            big, -big
        };
        const auto assign = eidos::solve_hungarian_assignment(extreme_cost, 2, 2, big);
        REQUIRE(assign == std::vector<int32_t>{0, 1});
    }

    // 3. Scale flood: 120x120 matrix
    {
        const uint32_t n = 120;
        std::vector<int64_t> cost(static_cast<size_t>(n) * n);
        for (auto &v : cost) {
            v = static_cast<int64_t>(rng() % 10000);
        }
        const auto assign = eidos::solve_hungarian_assignment(cost, n, n, 9000);
        REQUIRE(assign.size() == n);
        std::vector<uint8_t> used_col(n, 0);
        for (uint32_t r = 0; r < n; ++r) {
            if (assign[r] >= 0) {
                REQUIRE(assign[r] < static_cast<int32_t>(n));
                REQUIRE(used_col[static_cast<size_t>(assign[r])] == 0);
                used_col[static_cast<size_t>(assign[r])] = 1;
            }
        }
    }
}

TEST_CASE("Flood/Property: HDBSCAN skewed-chain dendrogram and determinism stress", "[flood][hdbscan]") {
    // 1. Skewed-chain dendrogram of 1,500 points (previously risked stack overflow via recursion)
    std::vector<uint64_t> chain;
    chain.reserve(1500);
    for (size_t i = 0; i < 1500; ++i) {
        // Mix of dense clusters and progressively spaced points
        if (i < 500) {
            chain.push_back(i % 4);
        } else if (i < 1000) {
            chain.push_back(0xFFFFFFFF00000000ULL | (i % 4));
        } else {
            chain.push_back(0x1111111111111111ULL * (i % 16) + i);
        }
    }

    const auto labels1 = eidos::hdbscan_simhash_clusters(chain, 5);
    const auto labels2 = eidos::hdbscan_simhash_clusters(chain, 5);
    REQUIRE(labels1.size() == chain.size());
    REQUIRE(labels1 == labels2);

    // 2. Boundary cases: all identical, min_cluster_size > N, min_cluster_size == 0
    const std::vector<uint64_t> identical(100, 0xCAFEBABEDEADBEEFULL);
    const auto id_labels = eidos::hdbscan_simhash_clusters(identical, 10);
    REQUIRE(id_labels.size() == 100);
    for (int32_t l : id_labels) {
        CHECK(l == id_labels[0]);
    }
    CHECK(eidos::hdbscan_simhash_clusters(identical, 101) == std::vector<int32_t>(100, -1));
    CHECK(eidos::hdbscan_simhash_clusters(identical, 0) == std::vector<int32_t>(100, -1));
}

TEST_CASE("Flood/Property: AhoCorasick differential fuzz against naive search", "[flood][ahocorasick]") {
    std::mt19937_64 rng(0xAC0F100DULL);

    for (int iter = 0; iter < 50; ++iter) {
        AhoCorasick ac;
        const size_t num_pats = (iter % 3 == 0) ? 64 : ((iter % 3 == 1) ? 65 : 150);
        std::vector<std::string> patterns;
        patterns.reserve(num_pats);

        for (size_t p = 0; p < num_pats; ++p) {
            const size_t plen = 1 + (rng() % 8);
            std::string pat(plen, '\0');
            for (size_t j = 0; j < plen; ++j) {
                pat[j] = static_cast<char>('a' + (rng() % 6));
            }
            if (std::find(patterns.begin(), patterns.end(), pat) == patterns.end()) {
                ac.AddPattern(pat);
                patterns.push_back(std::move(pat));
            }
        }
        ac.Compile();

        std::string text(400, '\0');
        for (char &c : text) {
            c = static_cast<char>('a' + (rng() % 6));
        }

        AhoCorasick::MatchList matches;
        const bool any_ac = ac.Find(text, matches);

        size_t naive_count = 0;
        bool all_present_naive = true;
        for (const auto &pat : patterns) {
            size_t pos = text.find(pat, 0);
            if (pos == std::string::npos) {
                all_present_naive = false;
            }
            while (pos != std::string::npos) {
                ++naive_count;
                pos = text.find(pat, pos + 1);
            }
        }

        REQUIRE(any_ac == (naive_count > 0));
        REQUIRE(matches.size() == naive_count);
        REQUIRE(ac.HasAnyPattern(text) == (naive_count > 0));
        REQUIRE(ac.HasAllPatterns(text) == all_present_naive);
    }
}

TEST_CASE("Flood/Safety: Deeply nested DOM (1200 levels) through FlatDom, ExAlg Trinity, CETD, and Distiller", "[flood][dom][safety]") {
    std::string deep_html1 = "<html><body>";
    std::string deep_html2 = "<html><body>";
    for (int i = 0; i < 1200; ++i) {
        deep_html1 += "<div class=\"wrap\">";
        deep_html2 += "<div class=\"wrap\">";
    }
    deep_html1 += "<span class=\"leaf\">Leaf Alpha</span>";
    deep_html2 += "<span class=\"leaf\">Leaf Beta</span>";
    for (int i = 0; i < 1200; ++i) {
        deep_html1 += "</div>";
        deep_html2 += "</div>";
    }
    deep_html1 += "</body></html>";
    deep_html2 += "</body></html>";

    eidos::StringInterner interner;
    Document doc1;
    Document doc2;
    REQUIRE(doc1.parseMemory(deep_html1));
    REQUIRE(doc2.parseMemory(deep_html2));

    std::vector<eidos::FlatDom> doms(2);
    REQUIRE(eidos::ingest_document(doc1, interner, doms[0]));
    REQUIRE(eidos::ingest_document(doc2, interner, doms[1]));

    // Must not stack overflow in exalg_trinity_prune_chrome or CETD or Distiller
    auto pruned = eidos::induction::exalg_trinity_prune_chrome(doms, interner);
    REQUIRE(pruned.size() == 2);

    const auto mask = eidos::common::compute_cetd_boilerplate_mask(doms[0], interner);
    REQUIRE(mask.size() == doms[0].nodes.size());

    char *distilled = eidos_distill_html(deep_html1.c_str(), deep_html1.size(), nullptr);
    REQUIRE(distilled != nullptr);
    eidos_free_string(distilled);
}

TEST_CASE("Flood/Scale: 2,500-sibling catalog fits and extracts deterministically", "[flood][scale]") {
    std::string html = "<html><body><ul class=\"catalog\">";
    for (int i = 0; i < 2500; ++i) {
        html += "<li class=\"card\"><h3 class=\"title\">Item " + std::to_string(i) +
                "</h3><span class=\"price\">$" + std::to_string(10 + (i % 100)) + ".99</span></li>";
    }
    html += "</ul></body></html>";

    eidos_config_t cfg = eidos_default_config();
    const char *htmls[] = {html.c_str()};
    const size_t lens[] = {html.size()};
    eidos_model_t *m = eidos_fit_html(htmls, lens, 1, &cfg);
    REQUIRE(m != nullptr);

    char *out1 = eidos_extract_html_json(m, html.c_str(), html.size());
    char *out2 = eidos_extract_html_json(m, html.c_str(), html.size());
    REQUIRE(out1 != nullptr);
    REQUIRE(out2 != nullptr);
    REQUIRE(std::string(out1) == std::string(out2));

    const auto parsed = jsoncons::json::parse(out1);
    REQUIRE(parsed["records"].size() == 2500);

    eidos_free_string(out1);
    eidos_free_string(out2);
    eidos_free_model(m);
}

#if defined(LXQ_BACKEND_LEXBOR) || defined(EIDOS_HAS_CSS_SIGNATURES)
TEST_CASE("Flood/Safety: Deeply nested CSS @media rules (200 levels) hit depth guard cleanly", "[flood][css][safety]") {
    std::string css;
    for (int i = 0; i < 200; ++i) {
        css += "@media screen { ";
    }
    css += ".deep-target { color: red; font-size: 14px; }";
    for (int i = 0; i < 200; ++i) {
        css += " }";
    }
    css += "\n.shallow-target { color: blue; display: flex; }";

    const std::string html = R"(<html><body><div class="shallow-target">Hi</div></body></html>)";
    const char *htmls[] = {html.c_str()};
    const size_t hlens[] = {html.size()};
    const char *csss[] = {css.c_str()};
    const size_t clens[] = {css.size()};

    eidos_css_config_t cfg = eidos_css_default_config();
    eidos_css_store_t *store = eidos_css_analyze(csss, clens, 1, htmls, hlens, 1, nullptr, &cfg);
    REQUIRE(store != nullptr);

    char *json_out = eidos_css_export_json(store);
    REQUIRE(json_out != nullptr);
    const auto parsed = jsoncons::json::parse(json_out);
    REQUIRE(parsed.contains("signatures"));
    eidos_css_free_string(json_out);
    eidos_css_store_free(store);
}
#endif

TEST_CASE("Flood/Determinism: compute_normalized_entropy is bit-identical across runs", "[flood][determinism]") {
    std::vector<std::string> vals;
    vals.reserve(1000);
    for (int i = 0; i < 1000; ++i) {
        vals.push_back("val_" + std::to_string(i % 37));
    }
    const float h1 = eidos::compute_normalized_entropy(vals);
    std::reverse(vals.begin(), vals.end());
    const float h2 = eidos::compute_normalized_entropy(vals);
    CHECK(h1 == h2);
}

TEST_CASE("Flood/Concurrency: 8 threads fit, extract, and distill concurrently with bit-identical results", "[flood][concurrency]") {
    std::string html = "<html><body><div class=\"grid\">";
    for (int i = 0; i < 40; ++i) {
        html += "<div class=\"card\"><span class=\"name\">Prod " + std::to_string(i) +
                "</span><span class=\"price\">$" + std::to_string(20 + i) + ".00</span></div>";
    }
    html += "</div></body></html>";

    constexpr int kThreads = 8;
    std::vector<std::string> extract_results(kThreads);
    std::vector<std::string> distill_results(kThreads);
    std::vector<std::thread> threads;
    threads.reserve(kThreads);

    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&, t]() {
            eidos_config_t cfg = eidos_default_config();
            const char *htmls[] = {html.c_str()};
            const size_t lens[] = {html.size()};
            eidos_model_t *m = eidos_fit_html(htmls, lens, 1, &cfg);
            if (m != nullptr) {
                char *ext = eidos_extract_html_json(m, html.c_str(), html.size());
                if (ext != nullptr) {
                    extract_results[t] = ext;
                    eidos_free_string(ext);
                }
                eidos_free_model(m);
            }
            char *dist = eidos_distill_html(html.c_str(), html.size(), nullptr);
            if (dist != nullptr) {
                distill_results[t] = dist;
                eidos_free_string(dist);
            }
        });
    }

    for (auto &th : threads) {
        th.join();
    }

    REQUIRE(!extract_results[0].empty());
    REQUIRE(!distill_results[0].empty());
    for (int t = 1; t < kThreads; ++t) {
        CHECK(extract_results[t] == extract_results[0]);
        CHECK(distill_results[t] == distill_results[0]);
    }
}
