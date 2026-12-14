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

} // namespace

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
    constexpr int kDepth = 500;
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
