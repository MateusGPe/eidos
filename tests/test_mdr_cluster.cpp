#include <catch2/catch_test_macros.hpp>

#include "fingerprint.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"
#include "mdr_cluster.hpp"
#include <Document.h>

#include <string>
#include <vector>

namespace {

std::vector<eidos::FlatDom> parse_all(const std::vector<std::string> &htmls,
                                      eidos::StringInterner &interner,
                                      bool ignore_hashed = true) {
    std::vector<eidos::FlatDom> doms;
    for (const auto &h : htmls) {
        Document doc;
        REQUIRE(doc.parseMemory(h));
        eidos::FlatDom dom;
        REQUIRE(eidos::ingest_document(doc, interner, dom));
        eidos::compute_merkle_hashes(dom);
        eidos::compute_simhashes(dom, interner, ignore_hashed);
        doms.push_back(std::move(dom));
    }
    return doms;
}

} // namespace

TEST_CASE("Suffix Array and Kasai LCP produce exact arrays on known uint32_t streams", "[mdr]") {
    // Sequence: [1, 2, 1, 2, 3]
    // Suffixes sorted:
    // 0: [1, 2, 1, 2, 3]
    // 2: [1, 2, 3]         LCP=2
    // 1: [2, 1, 2, 3]      LCP=0
    // 3: [2, 3]            LCP=1
    // 4: [3]               LCP=0
    const std::vector<uint32_t> seq{1, 2, 1, 2, 3};
    const auto sa = eidos::build_suffix_array(seq);
    const auto lcp = eidos::build_lcp_array(seq, sa);
    REQUIRE(sa == std::vector<uint32_t>{0, 2, 1, 3, 4});
    REQUIRE(lcp == std::vector<uint32_t>{0, 2, 0, 1, 0});

    REQUIRE(eidos::build_suffix_array({}).empty());
    const std::vector<uint32_t> single{7};
    REQUIRE(eidos::build_suffix_array(single) == std::vector<uint32_t>{0});
    REQUIRE(eidos::build_lcp_array(single, std::vector<uint32_t>{0}) == std::vector<uint32_t>{0});
}

TEST_CASE("MDR detects repeating single-element product cards despite optional badges and injected ads", "[mdr]") {
    const std::string html =
        "<html><body>"
        "<section class=\"products\">"
        "  <article class=\"card\"><h2>Alpha</h2><span class=\"price\">$10</span></article>"
        "  <article class=\"card\"><h2>Beta</h2><span class=\"badge\">Sale</span><span class=\"price\">$20</span></article>"
        "  <div class=\"ad-banner\"><a href=\"/ad\">Sponsored</a></div>"
        "  <article class=\"card featured\"><h2>Gamma</h2><span class=\"price\">$30</span></article>"
        "</section>"
        "</body></html>";

    eidos::StringInterner interner;
    const auto doms = parse_all({html}, interner);

    eidos::MdrConfig cfg;
    const auto cand = eidos::discover_records(doms, interner, cfg);
    REQUIRE(cand.has_value());
    REQUIRE_FALSE(cand->is_doc_root_fallback);
    REQUIRE(cand->stride == 1);
    REQUIRE(cand->instances.size() == 3);
    for (const auto &inst : cand->instances) {
        REQUIRE(inst.root_node_indices.size() == 1);
        const auto tag = interner.resolve(doms[0].nodes[inst.root_node_indices[0]].tag_id);
        REQUIRE(tag == "article");
    }
}

TEST_CASE("MDR detects multi-element stride-2 dt+dd and alternating tr records", "[mdr]") {
    const std::string dl_html =
        "<dl class=\"specs\">"
        "  <dt>Weight</dt><dd>850g</dd>"
        "  <dt>Switch</dt><dd>Tactile</dd>"
        "  <dt>Layout</dt><dd>75%</dd>"
        "</dl>";

    eidos::StringInterner interner1;
    const auto doms1 = parse_all({dl_html}, interner1);
    const auto cand1 = eidos::discover_records(doms1, interner1, eidos::MdrConfig{});
    REQUIRE(cand1.has_value());
    REQUIRE(cand1->stride == 2);
    REQUIRE(cand1->instances.size() == 3);
    REQUIRE(interner1.resolve(doms1[0].nodes[cand1->instances[0].root_node_indices[0]].tag_id) == "dt");
    REQUIRE(interner1.resolve(doms1[0].nodes[cand1->instances[0].root_node_indices[1]].tag_id) == "dd");

    const std::string tbl_html =
        "<table><tbody>"
        "  <tr class=\"summary\"><td>Row 1</td><td>$10</td></tr>"
        "  <tr class=\"detail\"><td colspan=\"2\">Details 1</td></tr>"
        "  <tr class=\"summary\"><td>Row 2</td><td>$20</td></tr>"
        "  <tr class=\"detail\"><td colspan=\"2\">Details 2</td></tr>"
        "</tbody></table>";

    eidos::StringInterner interner2;
    const auto doms2 = parse_all({tbl_html}, interner2);
    const auto cand2 = eidos::discover_records(doms2, interner2, eidos::MdrConfig{});
    REQUIRE(cand2.has_value());
    REQUIRE(cand2->stride == 2);
    REQUIRE(cand2->instances.size() == 2);
}

TEST_CASE("wanted_seeds disambiguates between nav lists and product grids", "[mdr]") {
    const std::string html =
        "<html><body>"
        "<nav class=\"top-nav\"><ul>"
        "  <li><a href=\"/home\">Home</a></li>"
        "  <li><a href=\"/shop\">Shop</a></li>"
        "  <li><a href=\"/blog\">Blog</a></li>"
        "  <li><a href=\"/faq\">FAQ</a></li>"
        "</ul></nav>"
        "<div class=\"catalog\">"
        "  <div class=\"item\"><h3>Keyboard</h3><span>$99</span></div>"
        "  <div class=\"item\"><h3>Mouse</h3><span>$49</span></div>"
        "</div>"
        "</body></html>";

    eidos::StringInterner interner;
    const auto doms = parse_all({html}, interner);

    // Without seeds: catalog wins over nav
    const auto default_cand = eidos::discover_records(doms, interner, eidos::MdrConfig{});
    REQUIRE(default_cand.has_value());
    REQUIRE(default_cand->instances.size() == 2);
    REQUIRE(interner.resolve(doms[0].nodes[default_cand->instances[0].container_idx].tag_id) == "div");

    // With explicit nav seed: nav list is selected
    eidos::MdrConfig nav_cfg;
    nav_cfg.wanted_seeds = {"Blog", "FAQ"};
    const auto nav_cand = eidos::discover_records(doms, interner, nav_cfg);
    REQUIRE(nav_cand.has_value());
    REQUIRE(nav_cand->instances.size() == 4);
    REQUIRE(interner.resolve(doms[0].nodes[nav_cand->instances[0].container_idx].tag_id) == "ul");
}

TEST_CASE("MDR falls back to multi-document root alignment on detail pages", "[mdr]") {
    const std::string p1 = "<html><body><main><h1>Keyboard</h1><span class=\"price\">$99</span></main></body></html>";
    const std::string p2 = "<html><body><main><h1>Mouse</h1><span class=\"price\">$49</span></main></body></html>";

    eidos::StringInterner interner;
    const auto doms = parse_all({p1, p2}, interner);
    const auto cand = eidos::discover_records(doms, interner, eidos::MdrConfig{});
    REQUIRE(cand.has_value());
    REQUIRE(cand->is_doc_root_fallback);
    REQUIRE(cand->stride == 1);
    REQUIRE(cand->instances.size() == 2);
}

TEST_CASE("DBSCAN clusters SimHashes by Hamming distance and discards noise outliers", "[mdr]") {
    // 4 close hashes (within 2 bits of 0xFFFF0000FFFF0000ULL) and 2 distant outliers
    const std::vector<uint64_t> hashes = {
        0xFFFF0000FFFF0000ULL,
        0xFFFF0000FFFF0001ULL,
        0x0F0F0F0F0F0F0F0FULL, // noise 1
        0xFFFF0000FFFF0003ULL,
        0x0000FFFF0000FFFFULL, // noise 2
        0xFFFF0000FFFF0002ULL,
    };

    const auto labels = eidos::dbscan_simhash_clusters(hashes, 4, 2);
    REQUIRE(labels.size() == hashes.size());
    REQUIRE(labels[0] >= 0);
    REQUIRE(labels[1] == labels[0]);
    REQUIRE(labels[3] == labels[0]);
    REQUIRE(labels[5] == labels[0]);
    REQUIRE(labels[2] == -1);
    REQUIRE(labels[4] == -1);
}

TEST_CASE("MinHash LSH clusters wrapped sibling subtrees sharing >= 60% shingles", "[mdr]") {
    const std::string html =
        "<section class=\"catalog\">"
        "  <article class=\"card\"><h3>Item 1</h3><span class=\"price\">$10</span><a href=\"/1\">Buy</a></article>"
        "  <article class=\"card\"><h3>Item 2</h3><span class=\"price\">$20</span><a href=\"/2\">Buy</a></article>"
        "  <div><article class=\"card\"><h3>Item 3</h3><span class=\"price\">$30</span><a href=\"/3\">Buy</a></article></div>"
        "  <aside class=\"promo\">Subscribe now</aside>"
        "</section>";

    eidos::StringInterner interner;
    const auto doms = parse_all({html}, interner);

    eidos::MdrConfig off_cfg;
    off_cfg.enable_minhash_lsh = false;
    const auto cand_off = eidos::discover_records(doms, interner, off_cfg);
    REQUIRE(cand_off.has_value());
    REQUIRE(cand_off->instances.size() == 2);

    eidos::MdrConfig on_cfg;
    on_cfg.enable_minhash_lsh = true;
    const auto cand_on = eidos::discover_records(doms, interner, on_cfg);
    REQUIRE(cand_on.has_value());
    REQUIRE(cand_on->instances.size() == 3);
}
