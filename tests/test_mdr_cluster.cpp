#include <catch2/catch_test_macros.hpp>

#include "fingerprint.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"
#include "mdr_cluster.hpp"
#include <Document.h>

#include <algorithm>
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

std::vector<uint32_t> naive_suffix_array(const std::vector<uint32_t> &s) {
    std::vector<uint32_t> sa(s.size());
    for (uint32_t i = 0; i < sa.size(); ++i) sa[i] = i;
    std::sort(sa.begin(), sa.end(), [&](uint32_t a, uint32_t b) {
        return std::lexicographical_compare(s.begin() + a, s.end(), s.begin() + b, s.end());
    });
    return sa;
}

std::vector<uint32_t> naive_lcp(const std::vector<uint32_t> &s, const std::vector<uint32_t> &sa) {
    std::vector<uint32_t> lcp(s.size(), 0);
    for (size_t r = 1; r < sa.size(); ++r) {
        uint32_t k = 0;
        while (sa[r] + k < s.size() && sa[r - 1] + k < s.size() && s[sa[r] + k] == s[sa[r - 1] + k]) ++k;
        lcp[r] = k;
    }
    return lcp;
}

} // namespace

TEST_CASE("Suffix array and LCP scale to large periodic sequences", "[mdr][hardening]") {
    std::vector<uint32_t> s(500);
    for (size_t i = 0; i < s.size(); ++i) s[i] = static_cast<uint32_t>(i % 7);

    const auto sa = eidos::build_suffix_array(s);
    REQUIRE(sa == naive_suffix_array(s));
    const auto lcp = eidos::build_lcp_array(s, sa);
    REQUIRE(lcp == naive_lcp(s, sa));
}

TEST_CASE("DBSCAN handles single point, min_pts=1 and saturated eps", "[mdr][hardening]") {
    // Single point with min_pts=2 → noise
    REQUIRE(eidos::dbscan_simhash_clusters(std::vector<uint64_t>{0x1234ULL}, 5, 2) == std::vector<int32_t>{-1});

    // Single point with min_pts=1 → its own cluster
    REQUIRE(eidos::dbscan_simhash_clusters(std::vector<uint64_t>{0x1234ULL}, 5, 1) == std::vector<int32_t>{0});

    // All-identical points with eps=0 → one cluster
    const std::vector<uint64_t> same(10, 0xABCDULL);
    auto r = eidos::dbscan_simhash_clusters(same, 0, 2);
    for (int32_t l : r) REQUIRE(l == 0);

    // eps=64 saturates 64-bit space → everything in one cluster
    const std::vector<uint64_t> spread{0ULL, ~0ULL, 0x5555555555555555ULL, 0xAAAAAAAAAAAAAAAAULL};
    auto r2 = eidos::dbscan_simhash_clusters(spread, 64, 2);
    for (int32_t l : r2) REQUIRE(l == 0);
}

TEST_CASE("Discovery returns nullopt on DOM with one element and no repeats", "[mdr][hardening]") {
    eidos::StringInterner interner;
    const auto doms = parse_all({"<body><p>only one</p></body>"}, interner);
    REQUIRE_FALSE(eidos::discover_records(doms, interner, eidos::MdrConfig{}).has_value());
}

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

// ===== Hardening additions =====

namespace {

std::string card_list(int n, const char *cls = "card") {
    std::string h;
    for (int i = 0; i < n; ++i) {
        h += std::string("<div class=\"") + cls + "\"><h2>Item " + std::to_string(i) + "</h2><p>Body " +
             std::to_string(i) + "</p><a href=\"/p/" + std::to_string(i) + "\">more</a></div>";
    }
    return h;
}

} // namespace

TEST_CASE("Suffix array and LCP match brute force on adversarial sequences", "[mdr][hardening]") {
    std::vector<std::vector<uint32_t>> cases = {
        {},
        {7},
        {5, 5},
        std::vector<uint32_t>(64, 3),                                   // all-equal (worst case for doubling)
        {UINT32_MAX, 0, UINT32_MAX, 0, UINT32_MAX},                     // extreme symbol values
        {1, 2, 3, 1, 2, 3, 1, 2},                                       // periodic with partial tail
        {3, 2, 1, 0, 1, 2, 3},
    };
    uint64_t state = 0x1234abcdULL;
    for (int t = 0; t < 40; ++t) {
        std::vector<uint32_t> v(1 + (t * 7) % 50);
        for (auto &x : v) {
            state = state * 6364136223846793005ULL + 1442695040888963407ULL;
            x = static_cast<uint32_t>((state >> 33) % 4); // tiny alphabet => many repeats
        }
        cases.push_back(std::move(v));
    }
    for (const auto &seq : cases) {
        const auto sa = eidos::build_suffix_array(seq);
        REQUIRE(sa == naive_suffix_array(seq));
        const auto lcp = eidos::build_lcp_array(seq, sa);
        REQUIRE(lcp == naive_lcp(seq, sa));
    }
    // Mismatched SA length must not read out of bounds: LCP is all zeros.
    const std::vector<uint32_t> seq{1, 1, 1};
    const std::vector<uint32_t> bad_sa{0};
    REQUIRE(eidos::build_lcp_array(seq, bad_sa) == std::vector<uint32_t>(3, 0));
}

TEST_CASE("DBSCAN boundary semantics: eps, min_pts, chaining, border points and noise", "[mdr][hardening]") {
    REQUIRE(eidos::dbscan_simhash_clusters({}, 5, 2).empty());

    // eps == 0: only bit-identical hashes cluster.
    const std::vector<uint64_t> same{0xFFULL, 0xFFULL, 0xFFULL, 0xFEULL};
    auto l0 = eidos::dbscan_simhash_clusters(same, 0, 2);
    REQUIRE(l0 == std::vector<int32_t>({0, 0, 0, -1}));

    // min_pts larger than the population => everything is noise.
    auto noise = eidos::dbscan_simhash_clusters(same, 64, 5);
    REQUIRE(noise == std::vector<int32_t>(4, -1));

    // Density-reachable chain: a--b--c where d(a,c)=2 > eps=1 but both within 1 of b.
    const std::vector<uint64_t> chain{0b000ULL, 0b001ULL, 0b011ULL};
    auto lc = eidos::dbscan_simhash_clusters(chain, 1, 2);
    REQUIRE(lc == std::vector<int32_t>({0, 0, 0}));

    // Two separate dense groups get distinct, ordered ids; the loner is noise.
    const std::vector<uint64_t> two{0ULL, 1ULL, ~0ULL, ~0ULL - 1, 0x00F0F0F000F0F0F0ULL};
    auto l2 = eidos::dbscan_simhash_clusters(two, 1, 2);
    REQUIRE(l2 == std::vector<int32_t>({0, 0, 1, 1, -1}));

    // Border point (non-core) joins a cluster but does not extend it.
    // core: 0,1,3(0b11)... point 0b111 is within eps of 0b011 only (1 neighbour + self = 2 >= min_pts=2 => core).
    // Use min_pts=3: {0,1,3}: 1 has neighbours 0,1,3 => core; 0 has {0,1} => border; 3 has {1,3} => border.
    const std::vector<uint64_t> border{0b000ULL, 0b001ULL, 0b011ULL, 0b111111ULL};
    auto lb = eidos::dbscan_simhash_clusters(border, 1, 3);
    REQUIRE(lb == std::vector<int32_t>({0, 0, 0, -1}));

    // Result is a pure function of the input.
    REQUIRE(eidos::dbscan_simhash_clusters(two, 1, 2) == l2);
}

TEST_CASE("discover_records returns nullopt for empty, single flat and zero-budget inputs", "[mdr][hardening]") {
    eidos::StringInterner interner;
    const eidos::MdrConfig cfg;
    REQUIRE_FALSE(eidos::discover_records({}, interner, cfg).has_value());
    REQUIRE(eidos::discover_top_candidates({}, interner, cfg, 5).empty());

    const auto one = parse_all({"<body><h1>Title</h1><p>Only one paragraph</p></body>"}, interner);
    REQUIRE_FALSE(eidos::discover_records(one, interner, cfg).has_value());

    const auto cards = parse_all({"<body><div class=\"g\">" + card_list(4) + "</div></body>"}, interner);
    REQUIRE(eidos::discover_top_candidates(cards, interner, cfg, 0).empty());
    const auto top = eidos::discover_top_candidates(cards, interner, cfg, 1);
    REQUIRE(top.size() == 1);
    REQUIRE(top[0].stride == 1);
    REQUIRE(top[0].instances.size() == 4);
}

TEST_CASE("Records are discovered across documents with per-document container bookkeeping", "[mdr][hardening]") {
    eidos::StringInterner interner;
    const auto doms = parse_all({
        "<body><div class=\"g\">" + card_list(3) + "</div></body>",
        "<body><div class=\"g\">" + card_list(2) + "</div></body>"}, interner);
    const auto cand = eidos::discover_records(doms, interner, eidos::MdrConfig{});
    REQUIRE(cand.has_value());
    REQUIRE_FALSE(cand->is_doc_root_fallback);
    REQUIRE(cand->stride == 1);
    REQUIRE(cand->instances.size() == 5);
    REQUIRE(cand->container_node_per_doc.size() == 2);
    size_t per_doc[2] = {0, 0};
    for (const auto &inst : cand->instances) {
        REQUIRE(inst.doc_idx < 2);
        REQUIRE(inst.root_node_indices.size() == 1);
        REQUIRE(inst.container_idx == cand->container_node_per_doc[inst.doc_idx]);
        REQUIRE(doms[inst.doc_idx].nodes[inst.root_node_indices[0]].parent_idx == inst.container_idx);
        ++per_doc[inst.doc_idx];
    }
    REQUIRE(per_doc[0] == 3);
    REQUIRE(per_doc[1] == 2);
}

TEST_CASE("Navigation chrome lists lose to a richer content list; empty-string seeds never boost", "[mdr][hardening]") {
    eidos::StringInterner interner;
    std::string nav = "<nav><ul>";
    for (int i = 0; i < 8; ++i) nav += "<li><a href=\"/s" + std::to_string(i) + "\">Section " + std::to_string(i) + "</a></li>";
    nav += "</ul></nav>";
    const std::string html = "<body>" + nav + "<main><div class=\"results\">" + card_list(3) + "</div></main></body>";
    const auto doms = parse_all({html}, interner);

    eidos::MdrConfig cfg;
    const auto plain = eidos::discover_records(doms, interner, cfg);
    REQUIRE(plain.has_value());
    REQUIRE(plain->instances.size() == 3);
    REQUIRE(doms[0].nodes[plain->instances[0].container_idx].parent_idx != eidos::EIDOS_NO_NODE);
    REQUIRE(interner.resolve(doms[0].nodes[plain->instances[0].root_node_indices[0]].tag_id) == "div");

    cfg.wanted_seeds = {""};
    const auto empty_seed = eidos::discover_records(doms, interner, cfg);
    REQUIRE(empty_seed.has_value());
    REQUIRE(empty_seed->instances.size() == 3);
    REQUIRE(empty_seed->score == plain->score); // an empty seed matches nothing, so no +1000 boost

    // A real seed that lives only in the nav list must pull the nav list to the top.
    cfg.wanted_seeds = {"Section 3"};
    const auto seeded = eidos::discover_records(doms, interner, cfg);
    REQUIRE(seeded.has_value());
    REQUIRE(seeded->instances.size() == 8);
}

TEST_CASE("Detail-page fallback requires every document to be usable and points at <body>", "[mdr][hardening]") {
    eidos::StringInterner interner;
    const auto doms = parse_all({"<html><body><h1>A</h1><p>one</p></body></html>",
                                 "<html><body><h1>B</h1><p>two</p></body></html>",
                                 "<html><body><h1>C</h1><p>three</p></body></html>"}, interner);
    const auto cand = eidos::discover_records(doms, interner, eidos::MdrConfig{});
    REQUIRE(cand.has_value());
    REQUIRE(cand->is_doc_root_fallback);
    REQUIRE(cand->instances.size() == 3);
    for (size_t d = 0; d < 3; ++d) {
        const uint32_t root = cand->container_node_per_doc[d];
        REQUIRE(interner.resolve(doms[d].nodes[root].tag_id) == "body");
        REQUIRE(cand->instances[d].doc_idx == d);
        REQUIRE(cand->instances[d].root_node_indices == std::vector<uint32_t>({root}));
    }
    // A single detail page is not enough evidence for an induced template.
    const std::vector<eidos::FlatDom> single{doms[0]};
    REQUIRE_FALSE(eidos::discover_records(single, interner, eidos::MdrConfig{}).has_value());
}

TEST_CASE("MinHash LSH and sibling grouping are strictly deterministic across runs", "[mdr][determinism]") {
    std::string html = "<body><section class=\"feed\">";
    for (int i = 0; i < 6; ++i) {
        if (i % 2 == 0) {
            html += "<div class=\"card\"><div class=\"wrap\"><h3>Item " + std::to_string(i) +
                    "</h3><p>Desc " + std::to_string(i) + "</p><span>$" + std::to_string(10 + i) +
                    "</span></div></div>";
        } else {
            html += "<div class=\"card\"><h3>Item " + std::to_string(i) +
                    "</h3><p>Desc " + std::to_string(i) + "</p><span>$" + std::to_string(10 + i) +
                    "</span></div>";
        }
    }
    html += "</section></body>";

    eidos::StringInterner i1, i2;
    const auto d1 = parse_all({html}, i1);
    const auto d2 = parse_all({html}, i2);
    eidos::MdrConfig cfg;
    cfg.enable_minhash_lsh = true;
    const auto c1 = eidos::discover_records(d1, i1, cfg);
    const auto c2 = eidos::discover_records(d2, i2, cfg);
    REQUIRE(c1.has_value());
    REQUIRE(c2.has_value());
    REQUIRE(c1->instances.size() == c2->instances.size());
    for (size_t k = 0; k < c1->instances.size(); ++k) {
        REQUIRE(c1->instances[k].root_node_indices == c2->instances[k].root_node_indices);
    }
}
