#include <catch2/catch_test_macros.hpp>

#include "flat_dom.hpp"
#include "interner.hpp"
#include <Document.h>

#include <string>
#include <vector>

namespace {

std::vector<std::string_view> node_classes(const eidos::FlatDom &dom,
                                           const eidos::FlatNode &n,
                                           const eidos::StringInterner &interner) {
    std::vector<std::string_view> out;
    for (uint16_t i = 0; i < n.class_span_len; ++i) {
        out.push_back(interner.resolve(dom.class_token_ids[n.class_span_offset + i]));
    }
    return out;
}

bool hd_ingest(const std::string &html, eidos::StringInterner &interner, eidos::FlatDom &dom) {
    Document doc;
    REQUIRE(doc.parseMemory(html));
    return eidos::ingest_document(doc, interner, dom);
}

uint32_t hd_find(const eidos::FlatDom &dom, const eidos::StringInterner &interner,
                 std::string_view tag, size_t nth = 0) {
    for (uint32_t i = 0; i < dom.nodes.size(); ++i) {
        if (dom.nodes[i].kind == eidos::FlatNodeKind::ELEMENT &&
            interner.resolve(dom.nodes[i].tag_id) == tag && nth-- == 0) {
            return i;
        }
    }
    return eidos::EIDOS_NO_NODE;
}

} // namespace
TEST_CASE("Ingestion handles boolean, empty, duplicate and quoted attributes safely", "[flat_dom][hardening]") {
    eidos::StringInterner interner;
    eidos::FlatDom dom;
    REQUIRE(hd_ingest(
        "<input readonly type=\"text\" name=\"q\">"
        "<a href=\"/a\" href=\"/b\" data-k=\"v\">link</a>"
        "<div data-empty=\"\" title='has \"quotes\"' data-y=\"a&amp;b\">t</div>",
        interner, dom));

    REQUIRE(hd_find(dom, interner, "input") != eidos::EIDOS_NO_NODE);
    REQUIRE(hd_find(dom, interner, "a") != eidos::EIDOS_NO_NODE);
    const uint32_t div = hd_find(dom, interner, "div");
    REQUIRE(div != eidos::EIDOS_NO_NODE);

    // data-empty may be kept (with empty value) or dropped — both OK, but if kept the value is empty.
    for (uint16_t i = 0; i < dom.nodes[div].attr_span_len; ++i) {
        const auto &at = dom.attrs[dom.nodes[div].attr_span_offset + i];
        if (interner.resolve(at.name_id) == "data-empty") {
            REQUIRE(dom.attr_value_view(at).empty());
        }
    }
}

TEST_CASE("Whitespace-only text is dropped; mixed whitespace collapses to single spaces", "[flat_dom][hardening]") {
    eidos::StringInterner interner;
    eidos::FlatDom dom;
    REQUIRE(hd_ingest("<div>   \t\n   <span>a</span>   \r\n   </div>", interner, dom));

    for (const auto &n : dom.nodes) {
        if (n.kind == eidos::FlatNodeKind::TEXT) {
            REQUIRE(n.text_len > 0);
            const auto t = dom.text_view(n);
            REQUIRE(t.front() != ' ');
            REQUIRE(t.back() != ' ');
        }
    }

    eidos::FlatDom dom2;
    REQUIRE(hd_ingest("<p>foo\t\nbar  baz</p>", interner, dom2));
    REQUIRE(eidos::collect_subtree_text(dom2, hd_find(dom2, interner, "p")) == "foo bar baz");
}

TEST_CASE("UTF-8 text and attribute values survive ingestion byte-for-byte", "[flat_dom][hardening]") {
    eidos::StringInterner interner;
    eidos::FlatDom dom;
    REQUIRE(hd_ingest(
        "<div data-label=\"caf\xC3\xA9\">hello \xE4\xB8\x96\xE7\x95\x8C</div>",
        interner, dom));

    const uint32_t div = hd_find(dom, interner, "div");
    REQUIRE(div != eidos::EIDOS_NO_NODE);

    bool found_label = false;
    for (uint16_t i = 0; i < dom.nodes[div].attr_span_len; ++i) {
        const auto &at = dom.attrs[dom.nodes[div].attr_span_offset + i];
        if (interner.resolve(at.name_id) == "data-label") {
            found_label = true;
            REQUIRE(dom.attr_value_view(at) == "caf\xC3\xA9");
        }
    }
    REQUIRE(found_label);
    REQUIRE(eidos::collect_subtree_text(dom, div) == "hello \xE4\xB8\x96\xE7\x95\x8C");
}

TEST_CASE("Long class lists and attribute values are preserved intact", "[flat_dom][hardening]") {
    std::string cls;
    for (int i = 0; i < 100; ++i) {
        if (i) cls += ' ';
        cls += "c" + std::to_string(i);
    }
    const std::string val(4096, 'x');
    const std::string html = "<div class=\"" + cls + "\" data-big=\"" + val + "\">t</div>";

    eidos::StringInterner interner;
    eidos::FlatDom dom;
    REQUIRE(hd_ingest(html, interner, dom));

    const uint32_t div = hd_find(dom, interner, "div");
    REQUIRE(dom.nodes[div].class_span_len == 100);
    for (uint16_t i = 0; i < dom.nodes[div].attr_span_len; ++i) {
        const auto &at = dom.attrs[dom.nodes[div].attr_span_offset + i];
        if (interner.resolve(at.name_id) == "data-big") {
            REQUIRE(dom.attr_value_view(at).size() == 4096);
        }
    }
}

TEST_CASE("StringInterner maps strings deterministically and resolves views", "[interner]") {
    eidos::StringInterner interner;
    REQUIRE(interner.intern("") == 0);
    REQUIRE(interner.resolve(0).empty());

    const uint32_t div_id = interner.intern("div");
    const uint32_t span_id = interner.intern("span");
    REQUIRE(div_id != 0);
    REQUIRE(span_id != 0);
    REQUIRE(div_id != span_id);
    REQUIRE(interner.intern("div") == div_id);
    REQUIRE(interner.resolve(div_id) == "div");
    REQUIRE(interner.resolve(span_id) == "span");
    REQUIRE(interner.find("missing") == 0);
    REQUIRE(interner.find("div") == div_id);

    const uint32_t upper_div = interner.intern_lower("DIV");
    REQUIRE(upper_div == div_id);
}

TEST_CASE("FlatDom performs single-pass pre-order ingestion with exact links and subtree_size", "[flat_dom]") {
    const std::string html =
        "<html><body>"
        "<!-- comment ignored -->"
        "<script>var x = 1;</script>"
        "<style>.a{color:red}</style>"
        "<noscript><p>no js</p></noscript>"
        "   \n\t   "
        "<ul class=\"list  main list\" id=\"nav\" style=\"color:blue\" onclick=\"go()\" data-track=\"1\">"
        "  <li class=\"item\">  Hello \n\t  world  </li>"
        "  <li class=\"item active\"><a href=\"/p/1\">Link</a></li>"
        "</ul>"
        "</body></html>";

    Document doc;
    REQUIRE(doc.parseMemory(html));

    eidos::StringInterner interner;
    eidos::FlatDom dom;
    REQUIRE(eidos::ingest_document(doc, interner, dom));
    REQUIRE(!dom.nodes.empty());

    // Root is <html>
    REQUIRE(dom.nodes[0].kind == eidos::FlatNodeKind::ELEMENT);
    REQUIRE(interner.resolve(dom.nodes[0].tag_id) == "html");
    REQUIRE(dom.nodes[0].depth == 0);
    REQUIRE(dom.nodes[0].parent_idx == eidos::EIDOS_NO_NODE);
    REQUIRE(dom.nodes[0].subtree_size == dom.nodes.size());

    // Locate <ul>
    uint32_t ul_idx = eidos::EIDOS_NO_NODE;
    for (uint32_t i = 0; i < dom.nodes.size(); ++i) {
        if (dom.nodes[i].kind == eidos::FlatNodeKind::ELEMENT &&
            interner.resolve(dom.nodes[i].tag_id) == "ul") {
            ul_idx = i;
            break;
        }
    }
    REQUIRE(ul_idx != eidos::EIDOS_NO_NODE);

    const auto &ul = dom.nodes[ul_idx];
    // Classes are tokenized and deduplicated in order
    REQUIRE(node_classes(dom, ul, interner) == std::vector<std::string_view>{"list", "main"});

    // Attributes retain id and data-track, while dropping class, style, and onclick
    std::vector<std::pair<std::string_view, std::string_view>> ul_attrs;
    for (uint16_t i = 0; i < ul.attr_span_len; ++i) {
        const auto &a = dom.attrs[ul.attr_span_offset + i];
        ul_attrs.emplace_back(interner.resolve(a.name_id), dom.attr_value_view(a));
    }
    REQUIRE(ul_attrs.size() == 2);
    REQUIRE(ul_attrs[0] == std::pair<std::string_view, std::string_view>{"id", "nav"});
    REQUIRE(ul_attrs[1] == std::pair<std::string_view, std::string_view>{"data-track", "1"});

    // Verify no script/style/noscript/comment nodes exist
    for (const auto &n : dom.nodes) {
        if (n.kind == eidos::FlatNodeKind::ELEMENT) {
            const auto tag = interner.resolve(n.tag_id);
            REQUIRE(tag != "script");
            REQUIRE(tag != "style");
            REQUIRE(tag != "noscript");
        }
    }

    // Verify first <li> and its normalized text child
    const uint32_t li1_idx = ul.first_child_idx;
    REQUIRE(li1_idx != eidos::EIDOS_NO_NODE);
    const auto &li1 = dom.nodes[li1_idx];
    REQUIRE(interner.resolve(li1.tag_id) == "li");
    REQUIRE(li1.parent_idx == ul_idx);
    REQUIRE(li1.subtree_size == 2); // li + text

    const uint32_t text_idx = li1.first_child_idx;
    REQUIRE(text_idx == li1_idx + 1);
    REQUIRE(dom.nodes[text_idx].kind == eidos::FlatNodeKind::TEXT);
    REQUIRE(dom.text_view(dom.nodes[text_idx]) == "Hello world");

    // Verify second <li> via next_sibling_idx
    const uint32_t li2_idx = li1.next_sibling_idx;
    REQUIRE(li2_idx != eidos::EIDOS_NO_NODE);
    const auto &li2 = dom.nodes[li2_idx];
    REQUIRE(interner.resolve(li2.tag_id) == "li");
    REQUIRE(li2.next_sibling_idx == eidos::EIDOS_NO_NODE);
    REQUIRE(li2.subtree_size == 3); // li + a + text
    REQUIRE(ul.subtree_size == 1 + li1.subtree_size + li2.subtree_size);
}

TEST_CASE("FlatDom handles invalid documents and deep nesting without stack overflow", "[flat_dom]") {
    Document invalid_doc;
    eidos::StringInterner interner;
    eidos::FlatDom dom;
    REQUIRE_FALSE(eidos::ingest_document(invalid_doc, interner, dom));
    REQUIRE(dom.nodes.empty());

    std::string deep_html;
#if defined(LXQ_BACKEND_LIBXML2) && !defined(LXQ_HAS_HTML5)
    // libxml2's HTML parser caps element nesting at 256 without HTML_PARSE_HUGE.
    constexpr int kDepth = 250;
#else
    constexpr int kDepth = 500;
#endif
    for (int i = 0; i < kDepth; ++i) {
        deep_html += "<div>";
    }
    deep_html += "leaf";
    for (int i = 0; i < kDepth; ++i) {
        deep_html += "</div>";
    }
    Document deep_doc;
    REQUIRE(deep_doc.parseMemory(deep_html));
    REQUIRE(eidos::ingest_document(deep_doc, interner, dom));
    REQUIRE(dom.nodes.size() >= static_cast<size_t>(kDepth) + 1);
    REQUIRE(dom.nodes[0].subtree_size == dom.nodes.size());
}

// ===== Hardening additions =====

namespace {

std::vector<std::string> hd_attr_names(const eidos::FlatDom &dom, const eidos::StringInterner &interner,
                                       uint32_t idx) {
    std::vector<std::string> out;
    const auto &n = dom.nodes[idx];
    for (uint16_t a = 0; a < n.attr_span_len; ++a) {
        out.emplace_back(interner.resolve(dom.attrs[n.attr_span_offset + a].name_id));
    }
    return out;
}

} // namespace

TEST_CASE("StringInterner survives growth, long mixed-case input and misses without inserting", "[interner][hardening]") {
    eidos::StringInterner interner;
    std::vector<uint32_t> ids;
    for (int i = 0; i < 5000; ++i) {
        ids.push_back(interner.intern("tok" + std::to_string(i)));
    }
    REQUIRE(interner.size() == 5001); // 5000 + reserved empty slot
    for (int i = 0; i < 5000; ++i) {
        REQUIRE(interner.intern("tok" + std::to_string(i)) == ids[i]); // stable across rehashes
        REQUIRE(interner.resolve(ids[i]) == "tok" + std::to_string(i));
    }
    const size_t before = interner.size();
    REQUIRE(interner.find("never-seen") == 0);
    REQUIRE(interner.size() == before); // find() must not mutate

    // Case folding across the 128-byte stack-buffer boundary.
    for (const size_t len : {127u, 128u, 129u, 300u}) {
        std::string up(len, 'A');
        up[len / 2] = 'Q';
        std::string low(len, 'a');
        low[len / 2] = 'q';
        const uint32_t id = interner.intern_lower(up);
        REQUIRE(id != 0);
        REQUIRE(interner.resolve(id) == low);
        REQUIRE(interner.intern(low) == id);
    }
    // Non-ASCII bytes are left untouched by intern_lower.
    const std::string hi = "\xC3\x89TE"; // "ÉTE"
    REQUIRE(interner.resolve(interner.intern_lower(hi)) == "\xC3\x89te");

    // resolve() of unknown ids is empty, and clear() fully resets.
    REQUIRE(interner.resolve(0xFFFFFFFFu).empty());
    interner.clear();
    REQUIRE(interner.size() == 1);
    REQUIRE(interner.find("tok1") == 0);
    REQUIRE(interner.intern("fresh") == 1);
}

TEST_CASE("Class tokenization splits on all ASCII whitespace, dedups in first-seen order", "[flat_dom][hardening]") {
    eidos::StringInterner interner;
    eidos::FlatDom dom;
    REQUIRE(hd_ingest("<div class=\"  b\ta\n b\r\f a  c \"></div><p class=\"\"></p><i class=\"   \"></i><u CLASS=\"X x\"></u>",
                      interner, dom));
    const auto &d = dom.nodes[hd_find(dom, interner, "div")];
    REQUIRE(node_classes(dom, d, interner) == std::vector<std::string_view>({"b", "a", "c"}));
    REQUIRE(dom.nodes[hd_find(dom, interner, "p")].class_span_len == 0);
    REQUIRE(dom.nodes[hd_find(dom, interner, "i")].class_span_len == 0);
    // Attribute-name match is case-insensitive; token case is preserved (CSS classes are case-sensitive).
    const auto &u = dom.nodes[hd_find(dom, interner, "u")];
    REQUIRE(node_classes(dom, u, interner) == std::vector<std::string_view>({"X", "x"}));
}

TEST_CASE("Ingestion drops script/style/noscript/template subtrees entirely", "[flat_dom][hardening]") {
    eidos::StringInterner interner;
    eidos::FlatDom dom;
    REQUIRE(hd_ingest("<body><p>keep</p><script>var a='<b>leak</b>';</script><style>.x{}</style>"
                      "<noscript><span>nojs</span></noscript><template><em>tpl</em></template><p>tail</p></body>",
                      interner, dom));
    for (const char *t : {"script", "style", "noscript", "template", "b", "span", "em"}) {
        INFO("tag " << t);
        REQUIRE(hd_find(dom, interner, t) == eidos::EIDOS_NO_NODE);
    }
    const uint32_t body = hd_find(dom, interner, "body");
    REQUIRE(eidos::collect_subtree_text(dom, body) == "keep tail");
    // Linked structure must skip the dropped siblings: p -> p.
    const uint32_t p0 = hd_find(dom, interner, "p", 0);
    const uint32_t p1 = hd_find(dom, interner, "p", 1);
    REQUIRE(dom.nodes[p0].next_sibling_idx == p1);
}

TEST_CASE("Attribute filtering: style/event handlers dropped, ordinary 'on*' names and case kept", "[flat_dom][hardening]") {
    eidos::StringInterner interner;
    eidos::FlatDom dom;
    REQUIRE(hd_ingest("<a HREF=\"/Path\" style=\"color:red\" onclick=\"x()\" onMouseOver=\"y()\" "
                      "online=\"yes\" data-id=\"7\">t</a>", interner, dom));
    const uint32_t a = hd_find(dom, interner, "a");
    const auto names = hd_attr_names(dom, interner, a);
    // Attribute names are lower-cased, style and true event handlers are stripped.
    REQUIRE(std::find(names.begin(), names.end(), "href") != names.end());
    REQUIRE(std::find(names.begin(), names.end(), "data-id") != names.end());
    REQUIRE(std::find(names.begin(), names.end(), "style") == names.end());
    REQUIRE(std::find(names.begin(), names.end(), "onclick") == names.end());
    REQUIRE(std::find(names.begin(), names.end(), "onmouseover") == names.end());
    // "online" is NOT an event handler (no such DOM event); dropping it silently loses data.
    REQUIRE(std::find(names.begin(), names.end(), "online") != names.end());
    // Values keep their case.
    const auto &fn = dom.nodes[a];
    for (uint16_t i = 0; i < fn.attr_span_len; ++i) {
        const auto &at = dom.attrs[fn.attr_span_offset + i];
        if (interner.resolve(at.name_id) == "href") {
            REQUIRE(dom.attr_value_view(at) == "/Path");
        }
    }
}

TEST_CASE("Ingested structure satisfies pre-order, linkage, depth and subtree_size invariants", "[flat_dom][hardening]") {
    eidos::StringInterner interner;
    eidos::FlatDom dom;
    REQUIRE(hd_ingest("<html><body><ul><li>a<b>b</b>c</li><li></li><li><ul><li>deep</li></ul></li></ul>"
                      "<p>  spaced \n\t out  </p></body></html>", interner, dom));
    const uint32_t n = static_cast<uint32_t>(dom.nodes.size());
    REQUIRE(dom.nodes[0].parent_idx == eidos::EIDOS_NO_NODE);
    for (uint32_t i = 0; i < n; ++i) {
        const auto &node = dom.nodes[i];
        REQUIRE(i + node.subtree_size <= n);
        if (i > 0) {
            REQUIRE(node.parent_idx < i);
            REQUIRE(node.depth == dom.nodes[node.parent_idx].depth + 1);
        }
        uint32_t sum = 1;
        uint32_t prev = eidos::EIDOS_NO_NODE;
        for (uint32_t c = node.first_child_idx; c != eidos::EIDOS_NO_NODE; c = dom.nodes[c].next_sibling_idx) {
            REQUIRE(dom.nodes[c].parent_idx == i);
            REQUIRE((prev == eidos::EIDOS_NO_NODE || c > prev + dom.nodes[prev].subtree_size - 1));
            sum += dom.nodes[c].subtree_size;
            prev = c;
        }
        REQUIRE(node.subtree_size == sum);
        if (node.kind == eidos::FlatNodeKind::TEXT) {
            REQUIRE(node.first_child_idx == eidos::EIDOS_NO_NODE);
            REQUIRE(node.text_len > 0);
            const auto t = dom.text_view(node);
            REQUIRE(t.front() != ' ');
            REQUIRE(t.back() != ' ');
            REQUIRE(t.find("  ") == std::string_view::npos);
        }
    }
    REQUIRE(eidos::collect_subtree_text(dom, hd_find(dom, interner, "p")) == "spaced out");
    REQUIRE(eidos::collect_subtree_text(dom, hd_find(dom, interner, "ul")) == "a b c deep");
}

TEST_CASE("collect_subtree_text and ingest_document handle invalid inputs deterministically", "[flat_dom][hardening]") {
    eidos::StringInterner interner;
    eidos::FlatDom dom;
    REQUIRE(hd_ingest("<div>x<i>y</i></div>", interner, dom));
    REQUIRE(eidos::collect_subtree_text(dom, eidos::EIDOS_NO_NODE).empty());
    REQUIRE(eidos::collect_subtree_text(dom, static_cast<uint32_t>(dom.nodes.size())).empty());
    // A TEXT node yields exactly its own text.
    for (uint32_t i = 0; i < dom.nodes.size(); ++i) {
        if (dom.nodes[i].kind == eidos::FlatNodeKind::TEXT) {
            REQUIRE(eidos::collect_subtree_text(dom, i) == std::string(dom.text_view(dom.nodes[i])));
        }
    }

    // Failure leaves the output cleared (no stale nodes from a previous ingest).
    Document empty_doc;
    REQUIRE_FALSE(eidos::ingest_document(empty_doc, interner, dom));
    REQUIRE(dom.nodes.empty());
    REQUIRE(dom.text_arena.empty());
    REQUIRE(dom.attrs.empty());
    REQUIRE(dom.class_token_ids.empty());

    // Re-ingesting into the same FlatDom must not accumulate state.
    REQUIRE(hd_ingest("<p class=\"a\">z</p>", interner, dom));
    const size_t first = dom.nodes.size();
    REQUIRE(hd_ingest("<p class=\"a\">z</p>", interner, dom));
    REQUIRE(dom.nodes.size() == first);
    REQUIRE(dom.class_token_ids.size() == 1);
}
