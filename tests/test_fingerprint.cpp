#include <catch2/catch_test_macros.hpp>

#include "fingerprint.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"
#include <Document.h>

#include <string>
#include <vector>

namespace {

std::vector<uint32_t> find_elements_by_tag_class(const eidos::FlatDom &dom,
                                                 const eidos::StringInterner &interner,
                                                 std::string_view tag,
                                                 std::string_view cls = {}) {
    std::vector<uint32_t> indices;
    const uint32_t tag_id = interner.find(tag);
    const uint32_t cls_id = cls.empty() ? 0 : interner.find(cls);
    for (uint32_t i = 0; i < dom.nodes.size(); ++i) {
        const auto &n = dom.nodes[i];
        if (n.kind != eidos::FlatNodeKind::ELEMENT || n.tag_id != tag_id) {
            continue;
        }
        if (cls.empty()) {
            indices.push_back(i);
            continue;
        }
        for (uint16_t c = 0; c < n.class_span_len; ++c) {
            if (dom.class_token_ids[n.class_span_offset + c] == cls_id) {
                indices.push_back(i);
                break;
            }
        }
    }
    return indices;
}

bool fp_ingest(const std::string &html, eidos::StringInterner &interner, eidos::FlatDom &dom) {
    Document doc;
    REQUIRE(doc.parseMemory(html));
    return eidos::ingest_document(doc, interner, dom);
}

uint32_t fp_find(const eidos::FlatDom &dom, const eidos::StringInterner &interner, std::string_view tag,
                 size_t nth = 0) {
    for (uint32_t i = 0; i < dom.nodes.size(); ++i) {
        if (dom.nodes[i].kind == eidos::FlatNodeKind::ELEMENT &&
            interner.resolve(dom.nodes[i].tag_id) == tag && nth-- == 0) {
            return i;
        }
    }
    return eidos::EIDOS_NO_NODE;
}

} // namespace
TEST_CASE("is_hashed_class handles boundary lengths and pathological inputs", "[fingerprint][hardening]") {
    // Buffer-boundary lengths — implementations typically use a stack buffer ~128 bytes.
    for (size_t len : {64u, 127u, 128u, 129u, 255u, 256u, 257u, 1024u, 4096u}) {
        std::string h = "css-";
        while (h.size() < len) h += "a1b2c3d4";
        h.resize(len);
        (void)eidos::is_hashed_class(h);   // must not crash or read past buffer
    }

    // Zero-entropy strings are never hashes regardless of length or character class.
    REQUIRE_FALSE(eidos::is_hashed_class("aaaaaaaaaa"));
    REQUIRE_FALSE(eidos::is_hashed_class("00000000"));
    REQUIRE_FALSE(eidos::is_hashed_class("ffffff"));
    REQUIRE_FALSE(eidos::is_hashed_class("hover:aaaaaaaaaa"));
    REQUIRE_FALSE(eidos::is_hashed_class(std::string(500, 'q')));

    // Pure punctuation — no letters or digits.
    REQUIRE_FALSE(eidos::is_hashed_class("----"));
    REQUIRE_FALSE(eidos::is_hashed_class("...."));
    REQUIRE_FALSE(eidos::is_hashed_class("::::"));

    // Multiple bracket pairs — must not overrun the matching-bracket scan.
    (void)eidos::is_hashed_class("w-[120px] h-[200px]");
    (void)eidos::is_hashed_class("a[b][c][d]");
    (void)eidos::is_hashed_class("a[b[c[d]]]");
}

TEST_CASE("Merkle hash handles wide and deep trees deterministically", "[fingerprint][hardening]") {
    std::string wide = "<div>";
    for (int i = 0; i < 100; ++i) wide += "<span>x</span>";
    wide += "</div>";

    std::string deep;
    for (int i = 0; i < 100; ++i) deep += "<div>";
    deep += "leaf";
    for (int i = 0; i < 100; ++i) deep += "</div>";

    eidos::StringInterner interner;
    eidos::FlatDom w, d;
    Document wd, dd;
    REQUIRE(wd.parseMemory(wide));
    REQUIRE(dd.parseMemory(deep));
    REQUIRE(eidos::ingest_document(wd, interner, w));
    REQUIRE(eidos::ingest_document(dd, interner, d));
    eidos::compute_merkle_hashes(w);
    eidos::compute_merkle_hashes(d);

    for (const auto &n : w.nodes) REQUIRE(n.merkle_hash != 0);
    for (const auto &n : d.nodes) REQUIRE(n.merkle_hash != 0);
    REQUIRE(w.nodes[0].merkle_hash != d.nodes[0].merkle_hash);
}

TEST_CASE("SimHash yields distant signatures for structurally disjoint content", "[fingerprint][hardening]") {
    eidos::StringInterner interner;
    eidos::FlatDom a, b;
    Document da, db;
    REQUIRE(da.parseMemory("<div class=\"a\"><b>xyz</b><i>123</i></div>"));
    REQUIRE(db.parseMemory("<section class=\"z\"><table><tr><td>abc</td></tr></table></section>"));
    REQUIRE(eidos::ingest_document(da, interner, a));
    REQUIRE(eidos::ingest_document(db, interner, b));
    eidos::compute_simhashes(a, interner, true);
    eidos::compute_simhashes(b, interner, true);

    const uint8_t dist = eidos::hamming_distance(a.nodes[0].simhash, b.nodes[0].simhash);
    REQUIRE(dist > 8);   // completely different trees should not collide
}

TEST_CASE("MinHash is stable for single-node subtrees across interner growth", "[fingerprint][hardening]") {
    eidos::StringInterner interner;
    eidos::FlatDom dom;
    REQUIRE(fp_ingest("<div><span>x</span></div>", interner, dom));

    const auto sig1 = eidos::compute_subtree_minhash(dom, fp_find(dom, interner, "span"), interner, true);
    // Grow the interner massively; the signature must stay bit-identical.
    for (int i = 0; i < 5000; ++i) (void)interner.intern("noise" + std::to_string(i));
    const auto sig2 = eidos::compute_subtree_minhash(dom, fp_find(dom, interner, "span"), interner, true);
    REQUIRE(sig1 == sig2);
}

TEST_CASE("is_hashed_class distinguishes CSS-in-JS and module hashes from semantic classes", "[fingerprint]") {
    REQUIRE(eidos::is_hashed_class("css-1a2b3c4"));
    REQUIRE(eidos::is_hashed_class("sc-bdVaJa"));
    REQUIRE(eidos::is_hashed_class("jsx-39201928"));
    REQUIRE(eidos::is_hashed_class("Card_root__a7B2c"));
    REQUIRE(eidos::is_hashed_class("_1x9a2bc"));
    REQUIRE(eidos::is_hashed_class("w-[120px]"));

    REQUIRE_FALSE(eidos::is_hashed_class("product-card"));
    REQUIRE_FALSE(eidos::is_hashed_class("btn-primary"));
    REQUIRE_FALSE(eidos::is_hashed_class("col-md-6"));
    REQUIRE_FALSE(eidos::is_hashed_class("h2"));
    REQUIRE_FALSE(eidos::is_hashed_class("price"));
    REQUIRE_FALSE(eidos::is_hashed_class("badge"));
    REQUIRE_FALSE(eidos::is_hashed_class("is-active"));
    REQUIRE_FALSE(eidos::is_hashed_class("text-lg"));
    REQUIRE_FALSE(eidos::is_hashed_class("p-4"));
    REQUIRE_FALSE(eidos::is_hashed_class("mt-2"));
}

TEST_CASE("Merkle hash groups structurally identical subtrees across varying text", "[fingerprint]") {
    const std::string html =
        "<div class=\"grid\">"
        "  <article class=\"card\"><h2>Alpha</h2><span class=\"price\">$10</span></article>"
        "  <article class=\"card\"><h2>Beta</h2><span class=\"price\">$25</span></article>"
        "  <article class=\"card\"><h2>Gamma</h2><span class=\"badge\">Sale</span><span class=\"price\">$30</span></article>"
        "</div>";

    Document doc;
    REQUIRE(doc.parseMemory(html));

    eidos::StringInterner interner;
    eidos::FlatDom dom;
    REQUIRE(eidos::ingest_document(doc, interner, dom));
    eidos::compute_merkle_hashes(dom);

    const auto cards = find_elements_by_tag_class(dom, interner, "article", "card");
    REQUIRE(cards.size() == 3);
    REQUIRE(dom.nodes[cards[0]].merkle_hash != 0);
    REQUIRE(dom.nodes[cards[0]].merkle_hash == dom.nodes[cards[1]].merkle_hash);
    REQUIRE(dom.nodes[cards[0]].merkle_hash != dom.nodes[cards[2]].merkle_hash);
}

TEST_CASE("64-bit SimHash keeps similar cards within Hamming threshold and separates nav blocks", "[fingerprint]") {
    const std::string html =
        "<nav class=\"top-nav\">"
        "  <a href=\"/\">Home</a><a href=\"/a\">A</a><a href=\"/b\">B</a>"
        "</nav>"
        "<div class=\"grid\">"
        "  <article class=\"card css-1a2b3c4\"><h2>Keyboard</h2><p class=\"desc\">Tactile</p><span class=\"price\">$99</span></article>"
        "  <article class=\"card css-9z8y7x6 featured\"><h2>Mouse</h2><p class=\"desc\">Wireless</p><span class=\"badge\">New</span><span class=\"price\">$49</span></article>"
        "</div>";

    Document doc;
    REQUIRE(doc.parseMemory(html));

    eidos::StringInterner interner;
    eidos::FlatDom dom;
    REQUIRE(eidos::ingest_document(doc, interner, dom));
    eidos::compute_merkle_hashes(dom);
    eidos::compute_simhashes(dom, interner, true);

    const auto cards = find_elements_by_tag_class(dom, interner, "article", "card");
    const auto navs = find_elements_by_tag_class(dom, interner, "nav", "top-nav");
    REQUIRE(cards.size() == 2);
    REQUIRE(navs.size() == 1);

    const uint8_t card_dist = eidos::hamming_distance(dom.nodes[cards[0]].simhash, dom.nodes[cards[1]].simhash);
    const uint8_t nav_dist = eidos::hamming_distance(dom.nodes[cards[0]].simhash, dom.nodes[navs[0]].simhash);
    REQUIRE(card_dist <= 12);
    REQUIRE(nav_dist > card_dist);
    REQUIRE(nav_dist > 12);
}

// ===== Hardening additions =====

TEST_CASE("is_hashed_class boundary tokens and BEM / utility classes", "[fingerprint][hardening]") {
    // Empty and trivially semantic tokens.
    REQUIRE_FALSE(eidos::is_hashed_class(""));
    REQUIRE_FALSE(eidos::is_hashed_class("a"));
    REQUIRE_FALSE(eidos::is_hashed_class("btn-primary"));
    REQUIRE_FALSE(eidos::is_hashed_class("card__title"));
    REQUIRE_FALSE(eidos::is_hashed_class("card--active"));
    REQUIRE_FALSE(eidos::is_hashed_class("col-md-6"));
    REQUIRE_FALSE(eidos::is_hashed_class("product"));
    // Clear positives.
    REQUIRE(eidos::is_hashed_class("w-[120px]"));
    REQUIRE(eidos::is_hashed_class("bg-[#1a2b3c]"));
    REQUIRE(eidos::is_hashed_class("css-1x2y3z"));
    REQUIRE(eidos::is_hashed_class("Card_root__a7B2c"));
    REQUIRE(eidos::is_hashed_class("_1x9a2bc"));
    // Tailwind arbitrary syntax requires a matching bracket pair.
    REQUIRE_FALSE(eidos::is_hashed_class("w-[120px"));
    // Bytes >= 0x80 must not trigger UB in the ctype-style helpers and are not hashes.
    REQUIRE_FALSE(eidos::is_hashed_class("caf\xC3\xA9-menu"));
    REQUIRE_FALSE(eidos::is_hashed_class(std::string_view("\xFF\xFE\xFD\xFC\xFB\xFA", 6)));
    // Single hyphen-containing word with digit is a semantic utility class, not a hash.
    REQUIRE_FALSE(eidos::is_hashed_class("mt-2"));
    REQUIRE_FALSE(eidos::is_hashed_class("h-100"));
}

TEST_CASE("is_hashed_class detects modern bundlers and statistical hashes while sparing semantic classes", "[fingerprint][hardening]") {
    // Modern CSS-in-JS / bundler signatures
    REQUIRE(eidos::is_hashed_class("svelte-1a2b3c"));
    REQUIRE(eidos::is_hashed_class("astro-XYZ123"));
    REQUIRE(eidos::is_hashed_class("data-v-7ba5bd90"));
    REQUIRE(eidos::is_hashed_class("jss1234"));
    REQUIRE(eidos::is_hashed_class("makeStyles-a1b2c3"));
    REQUIRE(eidos::is_hashed_class("Button-sc-1q142cx-0"));
    REQUIRE(eidos::is_hashed_class("Button___2xK9z"));
    REQUIRE(eidos::is_hashed_class("x1lliihq"));
    REQUIRE(eidos::is_hashed_class("f1ofq0jl"));
    REQUIRE(eidos::is_hashed_class("sxrb1g9"));

    // Statistical & normalized-entropy hashes (including 7-char and consonant-starved tokens)
    REQUIRE(eidos::is_hashed_class("xKp9Lm2"));
    REQUIRE(eidos::is_hashed_class("a8f92c1b"));
    REQUIRE(eidos::is_hashed_class("xzqwkjpt"));

    // Semantic, camelCase, snake_case, and Tailwind variant classes must NOT be flagged
    REQUIRE_FALSE(eidos::is_hashed_class("hover:flex"));
    REQUIRE_FALSE(eidos::is_hashed_class("sm:text-lg"));
    REQUIRE_FALSE(eidos::is_hashed_class("dark:bg-slate-800"));
    REQUIRE_FALSE(eidos::is_hashed_class("product-card-header"));
    REQUIRE_FALSE(eidos::is_hashed_class("btn-primary-lg"));
    REQUIRE_FALSE(eidos::is_hashed_class("navBarItem"));
    REQUIRE_FALSE(eidos::is_hashed_class("productCardHeader"));
    REQUIRE_FALSE(eidos::is_hashed_class("user_id_map"));
}

TEST_CASE("Merkle hash is order-sensitive, deterministic, never zero and ignores text content", "[fingerprint][hardening]") {
    eidos::StringInterner interner;
    eidos::FlatDom dom;
    REQUIRE(fp_ingest("<body><div><b>1</b><i>2</i></div><div><i>9</i><b>8</b></div>"
                      "<div><b>x</b><i>y</i></div><div><b>1</b><i>2</i><i>3</i></div></body>", interner, dom));
    eidos::compute_merkle_hashes(dom);
    for (const auto &n : dom.nodes) {
        REQUIRE(n.merkle_hash != 0);
    }
    const uint64_t h0 = dom.nodes[fp_find(dom, interner, "div", 0)].merkle_hash;
    const uint64_t h1 = dom.nodes[fp_find(dom, interner, "div", 1)].merkle_hash;
    const uint64_t h2 = dom.nodes[fp_find(dom, interner, "div", 2)].merkle_hash;
    const uint64_t h3 = dom.nodes[fp_find(dom, interner, "div", 3)].merkle_hash;
    REQUIRE(h0 == h2); // same structure, different text
    REQUIRE(h0 != h1); // sibling order matters
    REQUIRE(h0 != h3); // child count matters

    // Idempotent.
    eidos::FlatDom copy = dom;
    eidos::compute_merkle_hashes(copy);
    for (size_t i = 0; i < dom.nodes.size(); ++i) {
        REQUIRE(copy.nodes[i].merkle_hash == dom.nodes[i].merkle_hash);
    }
    // Empty DOM is a no-op.
    eidos::FlatDom empty;
    eidos::compute_merkle_hashes(empty);
    REQUIRE(empty.nodes.empty());
}

TEST_CASE("SimHash is deterministic, ignores hashed classes only when asked, and is stable under text changes", "[fingerprint][hardening]") {
    eidos::StringInterner interner;
    eidos::FlatDom a, b, c;
    REQUIRE(fp_ingest("<div class=\"card css-9x8y7z\"><h2>T1</h2><p>aaa</p></div>", interner, a));
    REQUIRE(fp_ingest("<div class=\"card css-1a2b3c\"><h2>OTHER</h2><p>bbb</p></div>", interner, b));
    REQUIRE(fp_ingest("<div class=\"card css-1a2b3c\"><h2>OTHER</h2><p>bbb</p></div>", interner, c));

    eidos::compute_simhashes(a, interner, true);
    eidos::compute_simhashes(b, interner, true);
    const uint32_t da = fp_find(a, interner, "div");
    const uint32_t db = fp_find(b, interner, "div");
    // Only the hashed class and text differ -> identical signature when hashed classes are ignored.
    REQUIRE(a.nodes[da].simhash == b.nodes[db].simhash);

    eidos::compute_simhashes(c, interner, true);
    REQUIRE(c.nodes[fp_find(c, interner, "div")].simhash == b.nodes[db].simhash); // deterministic

    // With hashed classes counted, the two pages must be allowed to differ, and the ignoring
    // variant must differ from the counting variant for a node that carries a hashed token.
    eidos::compute_simhashes(a, interner, false);
    eidos::compute_simhashes(b, interner, false);
    const uint64_t a_counting = a.nodes[da].simhash;
    REQUIRE(a_counting != b.nodes[db].simhash);
    eidos::compute_simhashes(a, interner, true);
    REQUIRE(a.nodes[da].simhash != a_counting);

    // Empty DOM is a no-op.
    eidos::FlatDom empty;
    eidos::compute_simhashes(empty, interner, true);
    REQUIRE(empty.nodes.empty());
}

TEST_CASE("MinHash: identical subtrees give Jaccard 1, disjoint give ~0, invalid root yields sentinel", "[fingerprint][hardening]") {
    eidos::StringInterner interner;
    eidos::FlatDom d1, d2;
    REQUIRE(fp_ingest("<ul><li><b>a</b><i>b</i></li><li><b>c</b><i>d</i></li></ul>", interner, d1));
    REQUIRE(fp_ingest("<section><table><tr><td>x</td><th>y</th></tr></table><form><input></form></section>", interner, d2));

    const auto s1 = eidos::compute_subtree_minhash(d1, fp_find(d1, interner, "ul"), interner, true);
    const auto s1b = eidos::compute_subtree_minhash(d1, fp_find(d1, interner, "ul"), interner, true);
    const auto s2 = eidos::compute_subtree_minhash(d2, fp_find(d2, interner, "section"), interner, true);
    REQUIRE(s1 == s1b);
    REQUIRE(eidos::minhash_jaccard(s1, s1b) == 1.0);
    REQUIRE(eidos::minhash_jaccard(s1, s2) == eidos::minhash_jaccard(s2, s1)); // symmetric
    REQUIRE(eidos::minhash_jaccard(s1, s2) < 0.2);

    // Out-of-range root -> all-ones sentinel signature (no read past the node array).
    const auto bad = eidos::compute_subtree_minhash(d1, eidos::EIDOS_NO_NODE, interner, true);
    for (uint32_t lane : bad) {
        REQUIRE(lane == UINT32_MAX);
    }
    const auto bad2 = eidos::compute_subtree_minhash(d1, static_cast<uint32_t>(d1.nodes.size()), interner, true);
    REQUIRE(bad2 == bad);

    // Jaccard stays within [0,1] and is exact in lane fractions.
    eidos::MinHashSig x{}, y{};
    for (size_t i = 0; i < x.size(); ++i) { x[i] = static_cast<uint32_t>(i); y[i] = static_cast<uint32_t>(i); }
    REQUIRE(eidos::minhash_jaccard(x, y) == 1.0);
    for (size_t i = 0; i < 8; ++i) { y[i] ^= 0xFFFFu; }
    REQUIRE(eidos::minhash_jaccard(x, y) == 0.75);
}

TEST_CASE("MinHash: signature is invariant to prior unrelated tags in StringInterner", "[fingerprint]") {
    const std::string card_html =
        "<article class=\"card\"><h2>Alpha</h2><span class=\"price\">$10</span></article>";

    eidos::StringInterner i1;
    eidos::FlatDom d1;
    REQUIRE(fp_ingest("<html><body>" + card_html + "</body></html>", i1, d1));
    const auto s1 = eidos::compute_subtree_minhash(d1, fp_find(d1, i1, "article"), i1, true);

    eidos::StringInterner i2;
    eidos::FlatDom d2;
    REQUIRE(fp_ingest("<html><head><title>X</title><meta name=\"a\"></head><body>" + card_html + "</body></html>", i2, d2));
    const auto s2 = eidos::compute_subtree_minhash(d2, fp_find(d2, i2, "article"), i2, true);

    REQUIRE(s1 == s2);
}
