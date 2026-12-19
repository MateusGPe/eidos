#include <Document.h>
#include <catch2/catch_test_macros.hpp>

#include "common/cetd_scorer.hpp"
#include "common/dom_text.hpp"
#include "common/filter_matcher.hpp"
#include "common/utf8_text.hpp"
#include "fingerprint.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"

#include <cstring>
#include <string>

using namespace eidos;

TEST_CASE("QA cetd_scorer: empty DOM, invalid parent, all punctuation/whitespace, and link farm vs content",
          "[qa][common][cetd]") {
    StringInterner interner;
    FlatDom empty_dom;
    const auto empty_mask = common::compute_cetd_boilerplate_mask(empty_dom, interner);
    CHECK(empty_mask.empty());
    common::prune_cetd_boilerplate(empty_dom, interner);
    CHECK(empty_dom.nodes.empty());

    // Synthetic FlatDom with a TEXT root and an out-of-range parent
    {
        FlatDom synth;
        FlatNode n;
        n.kind = FlatNodeKind::TEXT;
        n.parent_idx = EIDOS_NO_NODE;
        n.first_child_idx = EIDOS_NO_NODE;
        n.next_sibling_idx = EIDOS_NO_NODE;
        n.subtree_size = 1;
        const std::string txt = "a,b;c:d!e?f.\t\n\r\f ";
        n.text_offset = 0;
        n.text_len = static_cast<uint32_t>(txt.size());
        synth.text_arena = txt;
        synth.nodes.push_back(n);

        auto mask = common::compute_cetd_boilerplate_mask(synth, interner);
        REQUIRE(mask.size() == 1);
        CHECK(mask[0] == 0);
        common::prune_cetd_boilerplate(synth, interner);
        CHECK(synth.nodes.size() == 1);
    }

    // Real HTML exercising <head>, <main>, <article>, empty <div>, link_farm, and low_ctd
    Document doc;
    const char *html = R"(
    <html>
      <head><title>Page</title></head>
      <body>
        <div id="empty"></div>
        <nav id="links">
          <a href="/1">One</a>
          <a href="/2">Two</a>
          <a href="/3">Three</a>
          <a href="/4">Four</a>
        </nav>
        <div id="low">
          <span><a href="/a">A</a><a href="/b">B</a></span>
        </div>
        <main>
          <article>
            <p>Long prose sentence with commas, semicolons; colons: bangs! and questions? Plus tabs	and newlines
            and lots of rich text content to raise composite text density significantly above the nav block.</p>
          </article>
        </main>
      </body>
    </html>)";
    REQUIRE(doc.parseMemory(html));
    FlatDom dom;
    REQUIRE(ingest_document(doc, interner, dom));
    auto mask = common::compute_cetd_boilerplate_mask(dom, interner);
    REQUIRE(mask.size() == dom.nodes.size());

    // <nav id="links"> should be marked boilerplate while <article> is preserved
    bool nav_marked = false;
    bool article_kept = false;
    for (size_t i = 0; i < dom.nodes.size(); ++i) {
        const auto &fn = dom.nodes[i];
        if (fn.kind != FlatNodeKind::ELEMENT) {
            continue;
        }
        const auto tag = interner.resolve(fn.tag_id);
        if (tag == "nav") {
            nav_marked = (mask[i] == 1);
        }
        if (tag == "article") {
            article_kept = (mask[i] == 0);
        }
    }
    CHECK(nav_marked);
    CHECK(article_kept);

    common::prune_cetd_boilerplate(dom, interner);
    CHECK(dom.nodes.size() == mask.size());
}

TEST_CASE("QA dom_text: subtree_size overflow and empty TEXT nodes",
          "[qa][common][dom_text]") {
    FlatDom dom;
    FlatNode elem;
    elem.kind = FlatNodeKind::ELEMENT;
    elem.parent_idx = EIDOS_NO_NODE;
    elem.first_child_idx = 1;
    elem.next_sibling_idx = EIDOS_NO_NODE;
    elem.subtree_size = 99; // intentionally exceeds dom.nodes.size()
    dom.nodes.push_back(elem);

    FlatNode empty_txt;
    empty_txt.kind = FlatNodeKind::TEXT;
    empty_txt.parent_idx = 0;
    empty_txt.first_child_idx = EIDOS_NO_NODE;
    empty_txt.next_sibling_idx = 2;
    empty_txt.subtree_size = 1;
    empty_txt.text_offset = 0;
    empty_txt.text_len = 0;
    dom.nodes.push_back(empty_txt);

    FlatNode txt;
    txt.kind = FlatNodeKind::TEXT;
    txt.parent_idx = 0;
    txt.first_child_idx = EIDOS_NO_NODE;
    txt.next_sibling_idx = EIDOS_NO_NODE;
    txt.subtree_size = 1;
    txt.text_offset = 0;
    txt.text_len = 3;
    dom.text_arena = "abc";
    dom.nodes.push_back(txt);

    std::string out;
    common::append_subtree_text(dom, 0, out);
    CHECK(out == "abc");

    common::append_direct_text(dom, 0, out);
    CHECK(out == "abc");

    // Out-of-bounds node index
    common::append_subtree_text(dom, 10, out);
    CHECK(out.empty());
    common::append_direct_text(dom, 10, out);
    CHECK(out.empty());
}

TEST_CASE("QA filter_matcher: add_regex error paths with null err and empty checks per rule kind",
          "[qa][common][filter_matcher]") {
    {
        common::FilterMatcher fm;
        CHECK(fm.empty());
        CHECK_FALSE(fm.has_regexes());
        // err == nullptr paths
        CHECK_FALSE(fm.add_regex("", nullptr));
        CHECK_FALSE(fm.add_regex("[unclosed", nullptr));
        // err != nullptr paths
        std::string err;
        CHECK_FALSE(fm.add_regex("", &err));
        CHECK_FALSE(err.empty());
        err.clear();
        CHECK_FALSE(fm.add_regex("[unclosed", &err));
        CHECK_FALSE(err.empty());
        fm.compile();
        CHECK(fm.empty());
    }

    // Substring-only matcher
    {
        common::FilterMatcher fm;
        fm.add_substring("needle");
        fm.compile();
        CHECK_FALSE(fm.empty());
        CHECK(fm.matches("hayneedle"));
        CHECK_FALSE(fm.matches("haystack"));
    }

    // Word-only matcher
    {
        common::FilterMatcher fm;
        fm.add_word("sale");
        fm.compile();
        CHECK_FALSE(fm.empty());
        CHECK(fm.matches("big sale today"));
        CHECK_FALSE(fm.matches("wholesale"));
    }

    // Regex-only matcher (multiple regexes, match second, miss all)
    {
        common::FilterMatcher fm;
        REQUIRE(fm.add_regex("^foo[0-9]+$"));
        REQUIRE(fm.add_regex("^bar[a-z]+$"));
        fm.compile();
        CHECK_FALSE(fm.empty());
        CHECK(fm.has_regexes());
        CHECK(fm.matches("barxyz"));
        CHECK_FALSE(fm.matches("baz123"));
    }

    // Exact-only and prefix-only matchers
    {
        common::FilterMatcher fm_exact;
        fm_exact.add_exact("exact");
        fm_exact.compile();
        CHECK_FALSE(fm_exact.empty());
        CHECK(fm_exact.matches("EXACT"));

        common::FilterMatcher fm_pref;
        fm_pref.add_prefix("pre");
        fm_pref.compile();
        CHECK_FALSE(fm_pref.empty());
        CHECK(fm_pref.matches("prefix"));
    }
}

TEST_CASE("QA utf8_text: unicode boundaries, invalid UTF-8, ASCII-vs-UTF-8 icase and word checks",
          "[qa][common][utf8]") {
    // Word boundary with ASCII digits, uppercase, lowercase, punctuation
    CHECK(common::is_word_boundary_at("abc123", 0, 6));
    CHECK(common::is_word_boundary_at("A1Z", 0, 3));
    CHECK_FALSE(common::is_word_boundary_at("a1b", 1, 1));
    CHECK(common::is_word_boundary_at("a-b", 0, 1));

    // Unicode whitespace in trim_ws: NBSP (U+00A0), EM SPACE (U+2003), IDEOGRAPHIC SPACE (U+3000)
    CHECK(common::trim_ws("\xC2\xA0\xE2\x80\x83word\xE3\x80\x80") == "word");
    // Only Unicode whitespace
    CHECK(common::trim_ws("\xC2\xA0\xE2\x80\x83").empty());
    // Invalid UTF-8 bytes at start/end must NOT be trimmed
    const std::string bad_lead = "\xFFword\xFE";
    CHECK(common::trim_ws(bad_lead) == bad_lead);
    // Truncated multi-byte sequence at end
    const std::string trunc = "ok\xE2\x80";
    CHECK(common::trim_ws(trunc) == trunc);
    // Trailing continuation byte sequence (> 4 bytes)
    const std::string overlong = "a\x80\x80\x80\x80\x80";
    CHECK(common::trim_ws(overlong) == overlong);

    // Unicode word boundaries: accented letter blocks boundary, punctuation allows it
    CHECK(common::contains_word_icase_utf8("Über café!", "café"));
    CHECK_FALSE(common::contains_word_icase_utf8("décaféine", "café"));
    CHECK(common::contains_word_icase_utf8("foo \xE2\x80\xA6 bar", "bar"));
    // ASCII hay with non-ASCII needle
    CHECK_FALSE(common::contains_icase_utf8("hello world", "café"));
    CHECK_FALSE(common::contains_word_icase_utf8("hello world", "café"));
    // Non-ASCII hay with ASCII needle
    CHECK(common::contains_icase_utf8("café latte", "LATTE"));
    CHECK(common::contains_word_icase_utf8("café latte", "LATTE"));
    // Invalid UTF-8 in hay adjacent to match
    CHECK(common::contains_word_icase_utf8("\xFF" "word\xFE", "word"));
    // Word with Unicode superscript digit / letter (U+00B2 = ², category NO)
    CHECK_FALSE(common::contains_word_icase_utf8("m\xC2\xB2", "m"));
    // Empty needle / hay shorter than needle
    CHECK_FALSE(common::contains_icase_utf8("abc", ""));
    CHECK_FALSE(common::contains_icase_utf8("ab", "abcd"));
    CHECK_FALSE(common::contains_word_icase_utf8("abc", ""));
    CHECK_FALSE(common::contains_word_icase_utf8("ab", "abcd"));
    // Casefold empty string and non-ASCII lowercase/uppercase
    CHECK(common::trim_ws("").empty());
    CHECK(common::trim_ws("   \t\r\n   ").empty());
    // Line separator U+2028 (UTF8PROC_CATEGORY_ZL) and paragraph separator U+2029 (ZP)
    CHECK(common::trim_ws("\xE2\x80\xA8hello\xE2\x80\xA9") == "hello");
    // Leading invalid UTF-8 followed by valid ASCII
    CHECK(common::trim_ws("\xC0\xAF" "hi") == "\xC0\xAF" "hi");
    // Truncated UTF-8 before ASCII match
    CHECK(common::contains_word_icase_utf8("a\xE2\x80 match", "match"));
}

TEST_CASE("QA flat_dom & fingerprint: empty doc, trailing class spaces, uppercase tags, out-of-bounds text",
          "[qa][common][flat_dom]") {
    StringInterner interner;

    // Default-constructed Document (empty)
    Document empty_doc;
    FlatDom empty_dom;
    CHECK_FALSE(ingest_document(empty_doc, interner, empty_dom));

    // HTML with uppercase tag, multiple/trailing class spaces, empty text nodes
    Document doc;
    REQUIRE(doc.parseMemory("<DIV CLASS='  alpha   beta  '>   </DIV><P>hello</P>"));
    FlatDom dom;
    REQUIRE(ingest_document(doc, interner, dom));
    REQUIRE(dom.nodes.size() >= 2);
    compute_merkle_hashes(dom);
    compute_simhashes(dom, interner, true);

    // Verify class tokens are normalized without empty tokens
    bool found_div = false;
    for (const auto &fn : dom.nodes) {
        if (fn.kind == FlatNodeKind::ELEMENT && interner.resolve(fn.tag_id) == "div") {
            REQUIRE(fn.class_span_len == 2);
            CHECK(interner.resolve(dom.class_token_ids[fn.class_span_offset]) == "alpha");
            CHECK(interner.resolve(dom.class_token_ids[fn.class_span_offset + 1]) == "beta");
            found_div = true;
        }
    }
    CHECK(found_div);
}
