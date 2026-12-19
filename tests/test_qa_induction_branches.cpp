#include <Document.h>
#include <catch2/catch_test_macros.hpp>

#include "classifier.hpp"
#include "flat_dom.hpp"
#include "induction/exalg_trinity.hpp"
#include "induction/slot_naming.hpp"
#include "interner.hpp"
#include "mdr_cluster.hpp"

#include <string>
#include <vector>

using namespace eidos;

TEST_CASE("QA sais: n=0, n=1, n=2 ascending and descending, and repeated LMS patterns",
          "[qa][induction][sais]") {
    CHECK(build_suffix_array_sais({}).empty());

    const uint32_t one[] = {7};
    CHECK(build_suffix_array_sais(one) == std::vector<uint32_t>{0});

    const uint32_t two_asc[] = {2, 5};
    CHECK(build_suffix_array_sais(two_asc) == std::vector<uint32_t>{0, 1});

    const uint32_t two_desc[] = {5, 2};
    CHECK(build_suffix_array_sais(two_desc) == std::vector<uint32_t>{1, 0});

    // Repeated LMS prefix/length mismatch pattern
    const uint32_t rep[] = {3, 1, 4, 1, 5, 1, 4, 1, 3, 2, 1, 4, 1, 2, 1, 4, 1};
    auto sa = build_suffix_array_sais(rep);
    auto ref = build_suffix_array(rep);
    CHECK(sa == ref);
}

TEST_CASE("QA exalg_trinity: <2 docs early return and single-doc passthrough",
          "[qa][induction][exalg]") {
    StringInterner interner;
    CHECK(induction::exalg_trinity_prune_chrome({}, interner).empty());

    Document doc;
    REQUIRE(doc.parseMemory("<html><body><div>One</div></body></html>"));
    FlatDom dom;
    REQUIRE(ingest_document(doc, interner, dom));
    auto res = induction::exalg_trinity_prune_chrome({dom}, interner);
    REQUIRE(res.size() == 1);
    CHECK(res[0].nodes.size() == dom.nodes.size());
}

TEST_CASE("QA hdbscan_cluster: n=0, n=1 min_cluster_size=1, n<min_cluster_size, asymmetric dendrogram",
          "[qa][induction][hdbscan]") {
    CHECK(hdbscan_simhash_clusters({}, 2).empty());

    const uint64_t single[] = {0x1234ULL};
    CHECK(hdbscan_simhash_clusters(single, 1) == std::vector<int32_t>{0});
    CHECK(hdbscan_simhash_clusters(single, 2) == std::vector<int32_t>{-1});

    // Asymmetric chain where right child forms big cluster while left is small singleton
    std::vector<uint64_t> asym = {
        0xFFFFFFFFFFFFFFFFULL,
        0x0000000000000000ULL,
        0x0000000000000001ULL,
        0x0000000000000003ULL,
        0x0000000000000007ULL,
        0x000000000000000FULL,
        0x0000FFFF00000000ULL,
        0x0000FFFF00000001ULL,
        0x0000FFFF00000003ULL,
        0x0000FFFF00000007ULL,
    };
    auto labels = hdbscan_simhash_clusters(asym, 3);
    REQUIRE(labels.size() == asym.size());
    CHECK(labels[0] == -1);
}

TEST_CASE("QA slot_type_inference: zero entropy, TEXT fallback, affix clearing, and non-matching strip",
          "[qa][induction][types]") {
    // Single distinct value -> 0.0 entropy
    std::vector<std::string> same = {"constant", "constant", "constant"};
    CHECK(compute_normalized_entropy(same) == 0.0f);

    // Mixed types -> TEXT fallback
    std::vector<std::string> mixed = {"hello world", "foo bar baz", "lorem ipsum"};
    CHECK(infer_slot_type(mixed, "") == SlotType::TEXT);

    // Prefix & suffix mismatch clears affixes
    std::vector<std::string> diff = {"alpha one omega", "alpha two omega", "beta three gamma"};
    auto [pref, suff] = compute_token_lcs_affixes(diff);
    CHECK(pref.empty());
    CHECK(suff.empty());

    // Prefix matches, suffix mismatches -> only prefix kept
    std::vector<std::string> pref_only = {"Price: $10", "Price: $20", "Price: $30 extra"};
    auto [p2, s2] = compute_token_lcs_affixes(pref_only);
    CHECK(p2 == "Price: ");
    CHECK(s2.empty());

    // Strip text affixes when suffix does not match
    std::string txt = "Price: 42";
    strip_text_affixes(txt, "Price: ", " USD");
    CHECK(txt == "42");
    // Suffix shorter than or equal to text
    std::string txt2 = "42 USD";
    strip_text_affixes(txt2, "", " USD");
    CHECK(txt2 == "42");
    std::string txt3 = " USD";
    strip_text_affixes(txt3, "", " USD");
    CHECK(txt3 == " USD");
    // Distinct whitespace-only values have max raw entropy (1.0f) and empty affixes
    std::vector<std::string> ws_vals = {"   ", "\t\n", ""};
    CHECK(compute_normalized_entropy(ws_vals) == 1.0f);
    auto [pw, sw] = compute_token_lcs_affixes(ws_vals);
    CHECK(pw.empty());
    CHECK(sw.empty());
    // Values where second value is shorter than first suffix
    std::vector<std::string> short_s = {"long prefix token ending", "a"};
    auto [ps, ss] = compute_token_lcs_affixes(short_s);
    CHECK(ps.empty());
    CHECK(ss.empty());
    // Mixed values whose tokens cannot agree on a suffix
    std::vector<std::string> no_suff = {"foo alpha", "bar alpha", "baz beta"};
    auto [pns, sns] = compute_token_lcs_affixes(no_suff);
    CHECK(pns.empty());
    CHECK(sns.empty());
}
