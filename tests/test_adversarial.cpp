// Adversarial / hardening tests. Assertions encode the intended contract and
// deliberately do NOT accommodate known production quirks.
#include <catch2/catch_test_macros.hpp>

#include "eidos.h"
#include "ahocorasick.hpp"
#include "fingerprint.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"
#include <Document.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

struct Ingested {
    eidos::StringInterner interner;
    eidos::FlatDom dom;
    bool ok = false;
};

void ingest(Ingested &r, const std::string &html) {
    Document doc;
    REQUIRE(doc.parseMemory(html));
    r.ok = eidos::ingest_document(doc, r.interner, r.dom);
}

uint32_t find_tag(const Ingested &r, std::string_view tag, uint32_t nth = 0) {
    for (uint32_t i = 0; i < r.dom.nodes.size(); ++i) {
        const auto &n = r.dom.nodes[i];
        if (n.kind == eidos::FlatNodeKind::ELEMENT && r.interner.resolve(n.tag_id) == tag) {
            if (nth-- == 0) return i;
        }
    }
    return eidos::EIDOS_NO_NODE;
}

std::vector<std::string> attr_names(const Ingested &r, const eidos::FlatNode &n) {
    std::vector<std::string> out;
    for (uint16_t i = 0; i < n.attr_span_len; ++i)
        out.emplace_back(r.interner.resolve(r.dom.attrs[n.attr_span_offset + i].name_id));
    return out;
}

} // namespace

// ───────────────────────── AhoCorasick ─────────────────────────

TEST_CASE("AC: search before Compile throws logic_error", "[adv][ahocorasick]") {
    AhoCorasick ac;
    (void)ac.AddPattern("a");
    AhoCorasick::MatchList m;
    REQUIRE_THROWS_AS(ac.Find("a", m), std::logic_error);
    REQUIRE_THROWS_AS(ac.FindAny("a", m), std::logic_error);
    REQUIRE_THROWS_AS(ac.HasAnyPattern("a"), std::logic_error);
    REQUIRE_THROWS_AS(ac.HasAllPatterns("a"), std::logic_error);
}

TEST_CASE("AC: AddPattern after Compile throws; Clear re-enables and resets ids", "[adv][ahocorasick]") {
    AhoCorasick ac;
    REQUIRE(ac.AddPattern("x") == 0u);
    ac.Compile();
    REQUIRE_THROWS_AS(ac.AddPattern("y"), std::logic_error);
    ac.Clear();
    REQUIRE_FALSE(ac.IsCompiled());
    REQUIRE(ac.IsEmpty());
    REQUIRE(ac.AddPattern("y") == 0u);
    ac.Compile();
    AhoCorasick::MatchList m;
    REQUIRE_FALSE(ac.Find("x", m));
    REQUIRE(m.empty());
    REQUIRE(ac.Find("y", m));
    REQUIRE(m.size() == 1u);
}

TEST_CASE("AC: overlapping occurrences of the same pattern are all reported", "[adv][ahocorasick]") {
    AhoCorasick ac;
    REQUIRE(ac.AddPattern("aa") == 0u);
    ac.Compile();
    AhoCorasick::MatchList m;
    REQUIRE(ac.Find("aaaa", m));
    REQUIRE(m.size() == 3u);
    for (std::size_t i = 0; i < 3; ++i) {
        REQUIRE(m[i].start == i);
        REQUIRE(m[i].length == 2u);
        REQUIRE(m[i].pattern_id == 0u);
    }
}

TEST_CASE("AC: pattern that is a strict suffix chain is reported longest-first at the end position", "[adv][ahocorasick]") {
    AhoCorasick ac;
    (void)ac.AddPattern("abcd");
    (void)ac.AddPattern("bcd");
    (void)ac.AddPattern("cd");
    (void)ac.AddPattern("d");
    ac.Compile();
    AhoCorasick::MatchList m;
    REQUIRE(ac.Find("abcd", m));
    REQUIRE(m.size() == 4u);
    const std::size_t lens[] = {4, 3, 2, 1};
    for (std::size_t i = 0; i < 4; ++i) {
        REQUIRE(m[i].length == lens[i]);
        REQUIRE(m[i].start + m[i].length == 4u);
        REQUIRE(m[i].pattern_id == static_cast<uint32_t>(i));
    }
    AhoCorasick::MatchList any;
    REQUIRE(ac.FindAny("abcd", any));
    REQUIRE(any.size() == 1u);
    REQUIRE(any[0].length == 4u);
}

TEST_CASE("AC: binary-safe - embedded NUL and high bytes", "[adv][ahocorasick]") {
    AhoCorasick ac;
    const std::string p1("a\0b", 3);
    const std::string p2("\xFF\xFE", 2);
    REQUIRE(ac.AddPattern(p1) == 0u);
    REQUIRE(ac.AddPattern(p2) == 1u);
    ac.Compile();
    const std::string text("zz\xFF\xFE" "a\0b" "\x80", 9);
    AhoCorasick::MatchList m;
    REQUIRE(ac.Find(text, m));
    REQUIRE(m.size() == 2u);
    REQUIRE(m[0].start == 2u);
    REQUIRE(m[0].pattern_id == 1u);
    REQUIRE(m[1].start == 4u);
    REQUIRE(m[1].pattern_id == 0u);
}

TEST_CASE("AC: match is not found across a broken partial prefix", "[adv][ahocorasick]") {
    AhoCorasick ac;
    (void)ac.AddPattern("abcab");
    ac.Compile();
    AhoCorasick::MatchList m;
    REQUIRE_FALSE(ac.Find("abcaXb", m));
    REQUIRE(ac.Find("abcabcab", m));  // restart via failure link at index 3
    REQUIRE(m.size() == 2u);  // overlapping occurrences at 0 and 3
    REQUIRE(m[0].start == 0u);
    REQUIRE(m[1].start == 3u);
}

TEST_CASE("AC: HasAllPatterns boundaries at 63/64/65 patterns", "[adv][ahocorasick]") {
    for (uint32_t count : {63u, 64u, 65u, 130u}) {
        AhoCorasick ac;
        std::string text;
        for (uint32_t i = 0; i < count; ++i) {
            // Distinct, non-overlapping patterns: "<" + decimal + ">"
            const std::string p = "<" + std::to_string(i) + ">";
            REQUIRE(ac.AddPattern(p) == i);
            text += p;
        }
        ac.Compile();
        REQUIRE(ac.PatternCount() == count);
        INFO("count=" << count);
        REQUIRE(ac.HasAllPatterns(text));
        // Remove the very last pattern occurrence -> must fail.
        const std::string missing = "<" + std::to_string(count - 1) + ">";
        std::string shortened = text.substr(0, text.size() - missing.size());
        REQUIRE_FALSE(ac.HasAllPatterns(shortened));
        // Remove the first pattern occurrence (bit 0) -> must fail.
        REQUIRE_FALSE(ac.HasAllPatterns(text.substr(3)));
    }
}

TEST_CASE("AC: HasAll with duplicate patterns counts distinct ids only", "[adv][ahocorasick]") {
    AhoCorasick ac;
    REQUIRE(ac.AddPattern("a") == 0u);
    REQUIRE(ac.AddPattern("a") == 0u);
    REQUIRE(ac.AddPattern("b") == 1u);
    ac.Compile();
    REQUIRE(ac.PatternCount() == 2u);
    REQUIRE(ac.HasAllPatterns("ab"));
    REQUIRE_FALSE(ac.HasAllPatterns("aaaa"));
}

TEST_CASE("AC: empty text and empty pattern set semantics", "[adv][ahocorasick]") {
    AhoCorasick ac;
    (void)ac.AddPattern("a");
    ac.Compile();
    AhoCorasick::MatchList m;
    REQUIRE_FALSE(ac.Find("", m));
    REQUIRE_FALSE(ac.HasAnyPattern(""));
    REQUIRE_FALSE(ac.HasAllPatterns(""));

    AhoCorasick none;
    none.Compile();
    REQUIRE(none.HasAllPatterns("x"));  // vacuous truth
    REQUIRE_FALSE(none.Find("x", m));
    REQUIRE(m.empty());
}

TEST_CASE("AC: Find appends and never clears caller's list", "[adv][ahocorasick]") {
    AhoCorasick ac;
    (void)ac.AddPattern("a");
    ac.Compile();
    AhoCorasick::MatchList m;
    REQUIRE(ac.Find("a", m));
    REQUIRE(ac.Find("a", m));
    REQUIRE(m.size() == 2u);
}

TEST_CASE("AC: large pattern ending in every byte value compiles; alphabet size exact", "[adv][ahocorasick]") {
    AhoCorasick ac;
    std::string all;
    for (int c = 1; c < 256; ++c) all.push_back(static_cast<char>(c));
    REQUIRE(ac.AddPattern(all) == 0u);
    ac.Compile();
    REQUIRE(ac.AlphabetSize() == 256u);  // 255 distinct bytes + column 0
    AhoCorasick::MatchList m;
    REQUIRE(ac.Find(all, m));
    REQUIRE(m.size() == 1u);
    REQUIRE(m[0].length == 255u);
}

// ───────────────────────── StringInterner ─────────────────────────

TEST_CASE("Interner: ids stay stable and unique across many rehashes", "[adv][interner]") {
    eidos::StringInterner in;
    std::vector<uint32_t> ids;
    constexpr int N = 5000;
    for (int i = 0; i < N; ++i) ids.push_back(in.intern("tok" + std::to_string(i)));
    for (int i = 0; i < N; ++i) {
        REQUIRE(ids[i] == static_cast<uint32_t>(i + 1));
        REQUIRE(in.resolve(ids[i]) == "tok" + std::to_string(i));
        REQUIRE(in.intern("tok" + std::to_string(i)) == ids[i]);
        REQUIRE(in.find("tok" + std::to_string(i)) == ids[i]);
    }
    REQUIRE(in.size() == static_cast<size_t>(N + 1));
}

TEST_CASE("Interner: resolve of unknown ids is empty; find of unknown is 0", "[adv][interner]") {
    eidos::StringInterner in;
    (void)in.intern("a");
    REQUIRE(in.resolve(0).empty());
    REQUIRE(in.resolve(2).empty());
    REQUIRE(in.resolve(UINT32_MAX).empty());
    REQUIRE(in.find("zzz") == 0u);
    REQUIRE(in.find("") == 0u);
}

TEST_CASE("Interner: intern_lower folds ASCII only, at 127/128/129/1000 length boundaries", "[adv][interner]") {
    eidos::StringInterner in;
    for (size_t len : {1u, 127u, 128u, 129u, 1000u}) {
        const std::string up(len, 'Q');
        const std::string lo(len, 'q');
        const uint32_t a = in.intern_lower(up);
        INFO("len=" << len);
        REQUIRE(a != 0u);
        REQUIRE(in.resolve(a) == lo);
        REQUIRE(in.intern(lo) == a);
        REQUIRE(in.intern_lower(lo) == a);
    }
    // Non-ASCII bytes must be left untouched.
    const std::string utf8 = "\xC3\x89" "A";  // 'É' + 'A'
    const uint32_t id = in.intern_lower(utf8);
    REQUIRE(in.resolve(id) == "\xC3\x89" "a");
}

TEST_CASE("Interner: strings with embedded NUL are distinct", "[adv][interner]") {
    eidos::StringInterner in;
    const std::string a("a\0b", 3);
    const std::string b("a\0c", 3);
    const uint32_t ia = in.intern(a);
    const uint32_t ib = in.intern(b);
    REQUIRE(ia != ib);
    REQUIRE(in.resolve(ia) == a);
    REQUIRE(in.resolve(ib) == b);
    REQUIRE(in.intern(std::string_view("a")) != ia);
}

TEST_CASE("Interner: clear() resets state and ids restart at 1", "[adv][interner]") {
    eidos::StringInterner in;
    for (int i = 0; i < 200; ++i) (void)in.intern("k" + std::to_string(i));
    in.clear();
    REQUIRE(in.size() == 1u);
    REQUIRE(in.find("k0") == 0u);
    REQUIRE(in.intern("fresh") == 1u);
    REQUIRE(in.resolve(1) == "fresh");
}

// ───────────────────────── FlatDom ─────────────────────────

TEST_CASE("FlatDom: structural invariants hold for every node", "[adv][flat_dom]") {
    Ingested r;
    ingest(r, "<html><body><div id=a><p>one</p><p>two <b>bold</b> tail</p><ul><li>1</li><li>2</li></ul></div></body></html>");
    REQUIRE(r.ok);
    const auto &ns = r.dom.nodes;
    REQUIRE(ns[0].subtree_size == ns.size());
    for (uint32_t i = 0; i < ns.size(); ++i) {
        const auto &n = ns[i];
        REQUIRE(n.subtree_size >= 1u);
        REQUIRE(i + n.subtree_size <= ns.size());
        if (i != 0) {
            REQUIRE(n.parent_idx < i);
            REQUIRE(n.depth == ns[n.parent_idx].depth + 1);
        }
        // subtree_size == 1 + sum(children subtree sizes); children chain is ordered
        uint32_t sum = 1, prev = eidos::EIDOS_NO_NODE;
        for (uint32_t c = n.first_child_idx; c != eidos::EIDOS_NO_NODE; c = ns[c].next_sibling_idx) {
            REQUIRE(ns[c].parent_idx == i);
            if (prev != eidos::EIDOS_NO_NODE) REQUIRE(c > prev);
            prev = c;
            sum += ns[c].subtree_size;
        }
        REQUIRE(n.subtree_size == sum);
        if (n.kind == eidos::FlatNodeKind::TEXT) {
            REQUIRE(n.first_child_idx == eidos::EIDOS_NO_NODE);
            REQUIRE(n.text_len > 0u);
        }
    }
}

TEST_CASE("FlatDom: ingest into a reused FlatDom must not keep stale nodes", "[adv][flat_dom]") {
    eidos::StringInterner interner;
    eidos::FlatDom dom;
    Document d1, d2;
    REQUIRE(d1.parseMemory("<html><body><p>first</p><p>again</p></body></html>"));
    REQUIRE(d2.parseMemory("<html><body><i>x</i></body></html>"));
    REQUIRE(eidos::ingest_document(d1, interner, dom));
    REQUIRE(eidos::ingest_document(d2, interner, dom));
    REQUIRE(dom.nodes[0].subtree_size == dom.nodes.size());
    for (const auto &n : dom.nodes) {
        if (n.kind == eidos::FlatNodeKind::ELEMENT)
            REQUIRE(interner.resolve(n.tag_id) != "p");
    }
    REQUIRE(dom.text_arena.find("first") == std::string::npos);
}

TEST_CASE("FlatDom: text is whitespace-normalized exactly", "[adv][flat_dom]") {
    Ingested r;
    ingest(r, "<html><body><p>  a \t\n\r b   c  </p></body></html>");
    REQUIRE(r.ok);
    const uint32_t p = find_tag(r, "p");
    REQUIRE(p != eidos::EIDOS_NO_NODE);
    REQUIRE(eidos::collect_subtree_text(r.dom, p) == "a b c");
}

TEST_CASE("FlatDom: collect_subtree_text joins text nodes with single space and is bounded", "[adv][flat_dom]") {
    Ingested r;
    ingest(r, "<html><body><div><span>x</span><span>y</span></div><div>z</div></body></html>");
    REQUIRE(r.ok);
    const uint32_t d0 = find_tag(r, "div", 0);
    const uint32_t d1 = find_tag(r, "div", 1);
    REQUIRE(eidos::collect_subtree_text(r.dom, d0) == "x y");
    REQUIRE(eidos::collect_subtree_text(r.dom, d1) == "z");
    REQUIRE(eidos::collect_subtree_text(r.dom, static_cast<uint32_t>(r.dom.nodes.size())).empty());
    REQUIRE(eidos::collect_subtree_text(r.dom, eidos::EIDOS_NO_NODE).empty());
}

TEST_CASE("FlatDom: attribute names are lower-cased and event handlers dropped, but data-on* kept", "[adv][flat_dom]") {
    Ingested r;
    ingest(r, "<html><body><div ID=\"i\" Data-X=\"1\" onClick=\"a()\" data-onclick=\"k\" style=\"c:d\"></div></body></html>");
    REQUIRE(r.ok);
    const uint32_t d = find_tag(r, "div");
    REQUIRE(attr_names(r, r.dom.nodes[d]) == std::vector<std::string>{"id", "data-x", "data-onclick"});
}

TEST_CASE("FlatDom: non-event attributes that merely start with 'on' are preserved", "[adv][flat_dom]") {
    // Event handlers are on<event>; attributes like "one"/"only" are not events.
    Ingested r;
    ingest(r, "<html><body><div only=\"1\" one=\"2\" onclick=\"x()\"></div></body></html>");
    REQUIRE(r.ok);
    const uint32_t d = find_tag(r, "div");
    REQUIRE(attr_names(r, r.dom.nodes[d]) == std::vector<std::string>{"only", "one"});
}

TEST_CASE("FlatDom: attribute values with entities and empty values are exact", "[adv][flat_dom]") {
    Ingested r;
    ingest(r, "<html><body><a href=\"/p?a=1&amp;b=2\" title=\"\" data-q=\"x y\">t</a></body></html>");
    REQUIRE(r.ok);
    const auto &a = r.dom.nodes[find_tag(r, "a")];
    REQUIRE(a.attr_span_len == 3);
    REQUIRE(r.dom.attr_value_view(r.dom.attrs[a.attr_span_offset + 0]) == "/p?a=1&b=2");
    REQUIRE(r.dom.attr_value_view(r.dom.attrs[a.attr_span_offset + 1]).empty());
    REQUIRE(r.dom.attr_value_view(r.dom.attrs[a.attr_span_offset + 2]) == "x y");
}

TEST_CASE("FlatDom: script/style/template/noscript subtrees are fully excluded", "[adv][flat_dom]") {
    Ingested r;
    ingest(r, "<html><body><template><div>t</div></template><script>var a='<p>x</p>'</script>"
              "<noscript><b>n</b></noscript><p>keep</p></body></html>");
    REQUIRE(r.ok);
    REQUIRE(find_tag(r, "div") == eidos::EIDOS_NO_NODE);
    REQUIRE(find_tag(r, "b") == eidos::EIDOS_NO_NODE);
    REQUIRE(find_tag(r, "script") == eidos::EIDOS_NO_NODE);
    REQUIRE(r.dom.text_arena.find("var a") == std::string::npos);
    REQUIRE(eidos::collect_subtree_text(r.dom, 0) == "keep");
}

TEST_CASE("FlatDom: class tokens are deduplicated per element, not across elements", "[adv][flat_dom]") {
    Ingested r;
    ingest(r, "<html><body><p class=\"a b a\">1</p><p class=\"a\">2</p></body></html>");
    REQUIRE(r.ok);
    const auto &p0 = r.dom.nodes[find_tag(r, "p", 0)];
    const auto &p1 = r.dom.nodes[find_tag(r, "p", 1)];
    REQUIRE(p0.class_span_len == 2);
    REQUIRE(p1.class_span_len == 1);
    REQUIRE(r.interner.resolve(r.dom.class_token_ids[p1.class_span_offset]) == "a");
}

TEST_CASE("FlatDom: class tokens are case-sensitive (HTML class matching)", "[adv][flat_dom]") {
    Ingested r;
    ingest(r, "<html><body><p class=\"Btn btn\">1</p></body></html>");
    REQUIRE(r.ok);
    const auto &p = r.dom.nodes[find_tag(r, "p")];
    REQUIRE(p.class_span_len == 2);
}

TEST_CASE("FlatDom: deep nesting keeps correct depth and subtree_size", "[adv][flat_dom]") {
    std::string html = "<html><body>";
#if defined(LXQ_BACKEND_LIBXML2) && !defined(LXQ_HAS_HTML5)
    // libxml2's HTML parser caps element nesting at 256 without HTML_PARSE_HUGE.
    constexpr int D = 250;
#else
    constexpr int D = 400;
#endif
    for (int i = 0; i < D; ++i) html += "<div>";
    html += "leaf";
    for (int i = 0; i < D; ++i) html += "</div>";
    html += "</body></html>";
    Ingested r;
    ingest(r, html);
    REQUIRE(r.ok);
    REQUIRE(find_tag(r, "div", D - 1) != eidos::EIDOS_NO_NODE);  // all D divs ingested\n    REQUIRE(find_tag(r, "div", D) == eidos::EIDOS_NO_NODE);
    REQUIRE(r.dom.nodes.back().kind == eidos::FlatNodeKind::TEXT);
    REQUIRE(r.dom.nodes.back().depth == r.dom.nodes[find_tag(r, "div", D - 1)].depth + 1);
    REQUIRE(r.dom.nodes[0].subtree_size == r.dom.nodes.size());
}

TEST_CASE("FlatDom: more than 65535 children does not corrupt sibling chain", "[adv][flat_dom]") {
    std::string html = "<html><body><ul>";
    constexpr int N = 70000;
    html.reserve(N * 9);
    for (int i = 0; i < N; ++i) html += "<li></li>";
    html += "</ul></body></html>";
    Ingested r;
    ingest(r, html);
    REQUIRE(r.ok);
    const auto &ul = r.dom.nodes[find_tag(r, "ul")];
    REQUIRE(ul.subtree_size == static_cast<uint32_t>(N + 1));
    uint32_t count = 0;
    for (uint32_t c = ul.first_child_idx; c != eidos::EIDOS_NO_NODE; c = r.dom.nodes[c].next_sibling_idx) ++count;
    REQUIRE(count == static_cast<uint32_t>(N));
}

// ───────────────────────── Fingerprint ─────────────────────────

TEST_CASE("hamming_distance extremes", "[adv][fingerprint]") {
    REQUIRE(eidos::hamming_distance(0, 0) == 0);
    REQUIRE(eidos::hamming_distance(0, ~0ULL) == 64);
    REQUIRE(eidos::hamming_distance(0b1010, 0b0101) == 4);
    REQUIRE(eidos::hamming_distance(~0ULL, ~0ULL) == 0);
}

TEST_CASE("fnv1a_64 known vectors", "[adv][fingerprint]") {
    REQUIRE(eidos::fnv1a_64("") == 14695981039346656037ULL);
    REQUIRE(eidos::fnv1a_64("a") == 0xaf63dc4c8601ec8cULL);
    REQUIRE(eidos::fnv1a_64("foobar") == 0x85944171f73967e8ULL);
}

TEST_CASE("is_hashed_class: empty and degenerate tokens", "[adv][fingerprint]") {
    REQUIRE_FALSE(eidos::is_hashed_class(""));
    REQUIRE_FALSE(eidos::is_hashed_class("_"));
    REQUIRE_FALSE(eidos::is_hashed_class("__"));
    REQUIRE_FALSE(eidos::is_hashed_class("a"));
    REQUIRE_FALSE(eidos::is_hashed_class("w-[120px"));  // unbalanced bracket
    REQUIRE_FALSE(eidos::is_hashed_class("w-120px]"));
}

TEST_CASE("is_hashed_class: semantic BEM classes are not hashes", "[adv][fingerprint]") {
    REQUIRE_FALSE(eidos::is_hashed_class("card__title"));
    REQUIRE_FALSE(eidos::is_hashed_class("nav__item"));
    REQUIRE_FALSE(eidos::is_hashed_class("card__item2"));   // numbered BEM element
    REQUIRE_FALSE(eidos::is_hashed_class("menu__link1"));
    REQUIRE_FALSE(eidos::is_hashed_class("block__elem--mod"));
}

TEST_CASE("is_hashed_class: human-readable words sharing a CSS-in-JS prefix are not hashes", "[adv][fingerprint]") {
    REQUIRE_FALSE(eidos::is_hashed_class("styled-table"));
    REQUIRE_FALSE(eidos::is_hashed_class("css-grid"));
    REQUIRE_FALSE(eidos::is_hashed_class("sc-header"));
    REQUIRE_FALSE(eidos::is_hashed_class("svelte-header"));
    REQUIRE_FALSE(eidos::is_hashed_class("astro-grid"));
    REQUIRE_FALSE(eidos::is_hashed_class("data-v-header"));
    // StyleX/Griffel lookalike English words (no digits) must not be flagged
    REQUIRE_FALSE(eidos::is_hashed_class("function"));
    REQUIRE_FALSE(eidos::is_hashed_class("floating"));
    REQUIRE_FALSE(eidos::is_hashed_class("flexible"));
    REQUIRE_FALSE(eidos::is_hashed_class("features"));
}

TEST_CASE("Merkle hash: identical subtrees equal, different structure/order differ", "[adv][fingerprint]") {
    Ingested r;
    ingest(r, "<html><body>"
              "<div><a></a><b></b></div>"
              "<div><a></a><b></b></div>"
              "<div><b></b><a></a></div>"
              "<div><a></a></div>"
              "</body></html>");
    REQUIRE(r.ok);
    eidos::compute_merkle_hashes(r.dom);
    const auto h = [&](uint32_t n) { return r.dom.nodes[find_tag(r, "div", n)].merkle_hash; };
    REQUIRE(h(0) == h(1));
    REQUIRE(h(0) != h(2));
    REQUIRE(h(0) != h(3));
    REQUIRE(h(0) != 0u);
}

TEST_CASE("MinHash: identical-structure subtrees at different positions match exactly", "[adv][fingerprint]") {
    Ingested r;
    ingest(r, "<html><body>"
              "<ul class=\"l\"><li class=\"x\"></li><li class=\"x\"></li></ul>"
              "<ul class=\"l\"><li class=\"x\"></li><li class=\"x\"></li></ul>"
              "</body></html>");
    REQUIRE(r.ok);
    const auto s0 = eidos::compute_subtree_minhash(r.dom, find_tag(r, "ul", 0), r.interner, true);
    const auto s1 = eidos::compute_subtree_minhash(r.dom, find_tag(r, "ul", 1), r.interner, true);
    REQUIRE(s0 == s1);
    REQUIRE(eidos::minhash_jaccard(s0, s1) == 1.0);
}

TEST_CASE("MinHash: out-of-range root yields saturated signature; disjoint trees score low", "[adv][fingerprint]") {
    Ingested r;
    ingest(r, "<html><body><table><tr><td></td><td></td></tr></table>"
              "<ul><li></li><li></li></ul></body></html>");
    REQUIRE(r.ok);
    const auto bad = eidos::compute_subtree_minhash(r.dom, static_cast<uint32_t>(r.dom.nodes.size()), r.interner, true);
    for (auto v : bad) REQUIRE(v == UINT32_MAX);

    const auto t = eidos::compute_subtree_minhash(r.dom, find_tag(r, "table"), r.interner, true);
    const auto u = eidos::compute_subtree_minhash(r.dom, find_tag(r, "ul"), r.interner, true);
    REQUIRE(eidos::minhash_jaccard(t, u) <= 0.1);
}

TEST_CASE("MinHash: leaf elements with different tags are distinguishable as roots", "[adv][fingerprint]") {
    Ingested r;
    ingest(r, "<html><body><p></p><span></span></body></html>");
    REQUIRE(r.ok);
    const auto a = eidos::compute_subtree_minhash(r.dom, find_tag(r, "p"), r.interner, true);
    const auto b = eidos::compute_subtree_minhash(r.dom, find_tag(r, "span"), r.interner, true);
    REQUIRE(a != b);
}

TEST_CASE("MinHash: hashed classes are ignored only when requested", "[adv][fingerprint]") {
    Ingested r;
    ingest(r, "<html><body>"
              "<ul><li class=\"css-1a2b3c4\"></li><li class=\"css-1a2b3c4\"></li></ul>"
              "<ul><li class=\"css-zz9y8x7\"></li><li class=\"css-zz9y8x7\"></li></ul>"
              "</body></html>");
    REQUIRE(r.ok);
    const auto ign0 = eidos::compute_subtree_minhash(r.dom, find_tag(r, "ul", 0), r.interner, true);
    const auto ign1 = eidos::compute_subtree_minhash(r.dom, find_tag(r, "ul", 1), r.interner, true);
    REQUIRE(ign0 == ign1);
    const auto raw0 = eidos::compute_subtree_minhash(r.dom, find_tag(r, "ul", 0), r.interner, false);
    const auto raw1 = eidos::compute_subtree_minhash(r.dom, find_tag(r, "ul", 1), r.interner, false);
    REQUIRE(raw0 != raw1);
}

TEST_CASE("SimHash: structurally identical siblings share a signature; different ones differ", "[adv][fingerprint]") {
    Ingested r;
    ingest(r, "<html><body>"
              "<div><p class=\"a\">x</p><p class=\"a\">y</p></div>"
              "<div><p class=\"a\">q</p><p class=\"a\">w</p></div>"
              "<div><table><tr><td>1</td></tr></table></div>"
              "</body></html>");
    REQUIRE(r.ok);
    eidos::compute_simhashes(r.dom, r.interner, true);
    const auto sh = [&](uint32_t n) { return r.dom.nodes[find_tag(r, "div", n)].simhash; };
    REQUIRE(sh(0) == sh(1));
    REQUIRE(eidos::hamming_distance(sh(0), sh(2)) > 0);
}

// ===== Hardening additions =====

TEST_CASE("StringInterner: intern_lower with embedded NUL and >128-byte ASCII/UTF-8", "[adv][interner][hardening]") {
    eidos::StringInterner interner;
    const std::string up_nul("AB\0CD", 5);
    const std::string lo_nul("ab\0cd", 5);
    const uint32_t id1 = interner.intern_lower(up_nul);
    const uint32_t id2 = interner.intern(lo_nul);
    REQUIRE(id1 != 0);
    REQUIRE(id1 == id2);
    REQUIRE(interner.resolve(id1) == lo_nul);

    std::string long_up(200, 'Z');
    long_up[150] = '\xC3';
    long_up[151] = '\x89';
    std::string long_lo(200, 'z');
    long_lo[150] = '\xC3';
    long_lo[151] = '\x89';
    const uint32_t lid = interner.intern_lower(long_up);
    REQUIRE(lid == interner.intern(long_lo));
    REQUIRE(interner.resolve(lid) == long_lo);
}

TEST_CASE("FlatDom: zero-length text_view and attr_value_view return empty without reading arena", "[adv][flat_dom][hardening]") {
    eidos::FlatDom dom;
    eidos::FlatNode n;
    n.text_offset = 999999u;
    n.text_len = 0u;
    REQUIRE(dom.text_view(n).empty());

    eidos::FlatAttr a;
    a.value_offset = 999999u;
    a.value_len = 0u;
    REQUIRE(dom.attr_value_view(a).empty());
}

TEST_CASE("AhoCorasick: FindAny picks longest suffix while Find reports all suffixes, AlphabetSize exact", "[adv][ahocorasick][hardening]") {
    AhoCorasick ac;
    const uint32_t id_c = ac.AddPattern("c");
    const uint32_t id_bc = ac.AddPattern("bc");
    const uint32_t id_abc = ac.AddPattern("abc");
    ac.Compile();
    // 3 distinct bytes ('a','b','c') + column 0 => AlphabetSize == 4
    REQUIRE(ac.AlphabetSize() == 4u);

    AhoCorasick::MatchList all_m;
    REQUIRE(ac.Find("abc", all_m));
    REQUIRE(all_m.size() == 3u);

    AhoCorasick::MatchList any_m;
    REQUIRE(ac.FindAny("abc", any_m));
    REQUIRE(any_m.size() == 1u);
    REQUIRE(any_m[0].pattern_id == id_abc);
    REQUIRE(any_m[0].start == 0u);
    REQUIRE(any_m[0].length == 3u);
    (void)id_c;
    (void)id_bc;
}

TEST_CASE("Fingerprint: deep tree (>16 levels) computes valid non-zero Merkle and SimHashes without crash", "[adv][fingerprint][hardening]") {
    constexpr int D = 24;
    std::string html = "<html><body>";
    for (int i = 0; i < D; ++i) html += "<div>";
    html += "<span>leaf</span>";
    for (int i = 0; i < D; ++i) html += "</div>";
    html += "</body></html>";

    Ingested r;
    ingest(r, html);
    REQUIRE(r.ok);
    eidos::compute_merkle_hashes(r.dom);
    eidos::compute_simhashes(r.dom, r.interner, true);
    for (const auto &n : r.dom.nodes) {
        REQUIRE(n.merkle_hash != 0u);
    }
    const uint32_t outer = find_tag(r, "div", 0);
    const uint32_t inner = find_tag(r, "div", D - 1);
    REQUIRE(outer != eidos::EIDOS_NO_NODE);
    REQUIRE(inner != eidos::EIDOS_NO_NODE);
    REQUIRE(r.dom.nodes[outer].merkle_hash != r.dom.nodes[inner].merkle_hash);
}

TEST_CASE("Scratch reuse: alternating valid, empty, malformed, and large HTML calls stay isolated", "[adv][scratch][hardening]") {
    const std::string train_html =
        "<html><body><ul class=\"items\">"
        "<li class=\"row\"><span class=\"name\">Alpha</span><span class=\"val\">10</span></li>"
        "<li class=\"row\"><span class=\"name\">Beta</span><span class=\"val\">20</span></li>"
        "<li class=\"row\"><span class=\"name\">Gamma</span><span class=\"val\">30</span></li>"
        "</ul></body></html>";

    const char *docs[] = {train_html.data()};
    const size_t lens[] = {train_html.size()};
    const eidos_config_t cfg = eidos_default_config();
    eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(model != nullptr);

    // 1. Valid extraction
    char *r1 = eidos_extract_html_json(model, train_html.data(), train_html.size());
    REQUIRE(r1 != nullptr);
    const std::string s1(r1);
    eidos_free_string(r1);
    REQUIRE(s1.find("Alpha") != std::string::npos);

    // 2. Blank / malformed HTML
    const char *blank = "   \n\t  ";
    char *r_blank = eidos_extract_html_json(model, blank, std::strlen(blank));
    REQUIRE(r_blank != nullptr);
    REQUIRE(std::string(r_blank) == "{\"records\":[]}");
    eidos_free_string(r_blank);

    // 3. Different smaller HTML (must not leak Alpha/Beta/Gamma)
    const std::string small_html =
        "<html><body><ul class=\"items\">"
        "<li class=\"row\"><span class=\"name\">Zeta</span><span class=\"val\">99</span></li>"
        "</ul></body></html>";
    char *r2 = eidos_extract_html_json(model, small_html.data(), small_html.size());
    REQUIRE(r2 != nullptr);
    const std::string s2(r2);
    eidos_free_string(r2);
    REQUIRE(s2.find("Zeta") != std::string::npos);
    REQUIRE(s2.find("Alpha") == std::string::npos);

    // 4. Diagnostics + Distill on same thread
    const eidos_diag_config_t dcfg = eidos_default_diag_config();
    char *r_diag = eidos_extract_html_with_diag(model, small_html.data(), small_html.size(), &dcfg);
    REQUIRE(r_diag != nullptr);
    REQUIRE(std::string(r_diag).find("Zeta") != std::string::npos);
    eidos_free_string(r_diag);

    const eidos_distill_config_t dist_cfg = eidos_default_distill_config();
    char *r_dist = eidos_distill_html(train_html.data(), train_html.size(), &dist_cfg);
    REQUIRE(r_dist != nullptr);
    REQUIRE(std::string(r_dist).find("Alpha") != std::string::npos);
    eidos_free_string(r_dist);

    eidos_free_model(model);
}

TEST_CASE("Full pipeline is byte-for-byte deterministic and survives 500-level deep DOM and invalid UTF-8", "[adversarial][determinism]") {
    const std::string html =
        "<html><body><section class=\"grid\">"
        "<article class=\"card\"><h3>Alpha \xFF\xFE</h3><span class=\"price\">$12.50</span><a href=\"/1\">Buy</a></article>"
        "<article class=\"card\"><h3>Beta</h3><span class=\"price\">$24.00</span><a href=\"/2\">Buy</a></article>"
        "<article class=\"card\"><h3>Gamma</h3><span class=\"price\">$36.25</span><a href=\"/3\">Buy</a></article>"
        "</section></body></html>";

    auto run_once = [&]() {
        const char *docs[] = {html.data()};
        const size_t lens[] = {html.size()};
        eidos_model_t *m = eidos_fit_html(docs, lens, 1, nullptr);
        REQUIRE(m != nullptr);

        char *rules = eidos_save_rules_json(m);
        char *ext = eidos_extract_html_json(m, html.data(), html.size());
        char *tmpl = eidos_emit_template(m, EIDOS_TEMPLATE_JINJA2);
        char *xsel = eidos_export_xsel2_spec(m);
        char *dist = eidos_distill_html(html.data(), html.size(), nullptr);
#if EIDOS_HAS_SCHEMA_EXPORT
        char *sch = eidos_export_schema(m, EIDOS_SCHEMA_JSON_SCHEMA);
        std::string sch_s = sch ? sch : "";
        eidos_free_string(sch);
#else
        std::string sch_s;
#endif
        std::string combined = std::string(rules) + "|" + ext + "|" + tmpl + "|" + xsel + "|" + dist + "|" + sch_s;
        eidos_free_string(rules);
        eidos_free_string(ext);
        eidos_free_string(tmpl);
        eidos_free_string(xsel);
        eidos_free_string(dist);
        eidos_free_model(m);
        return combined;
    };

    REQUIRE(run_once() == run_once());

    // 500-level deep DOM must not stack-overflow in fit, distill, or extract
    std::string deep = "<html><body>";
    for (int i = 0; i < 500; ++i) deep += "<div>";
    deep += "<ul><li><span>One</span><b>$1</b></li><li><span>Two</span><b>$2</b></li></ul>";
    for (int i = 0; i < 500; ++i) deep += "</div>";
    deep += "</body></html>";

    const char *ddocs[] = {deep.data()};
    const size_t dlens[] = {deep.size()};
    eidos_model_t *dm = eidos_fit_html(ddocs, dlens, 1, nullptr);
    if (dm != nullptr) {
        char *dext = eidos_extract_html_json(dm, deep.data(), deep.size());
        REQUIRE(dext != nullptr);
        eidos_free_string(dext);
        eidos_free_model(dm);
    }
    char *ddist = eidos_distill_html(deep.data(), deep.size(), nullptr);
    REQUIRE(ddist != nullptr);
    eidos_free_string(ddist);
}
