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

} // namespace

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
