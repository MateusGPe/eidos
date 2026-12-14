#include <catch2/catch_test_macros.hpp>

#include "aligner_stm.hpp"
#include "fingerprint.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"
#include "mdr_cluster.hpp"
#include <Document.h>

#include <string>
#include <vector>

namespace {

std::vector<eidos::FlatDom> parse_all(const std::vector<std::string> &htmls,
                                      eidos::StringInterner &interner) {
    std::vector<eidos::FlatDom> doms;
    for (const auto &h : htmls) {
        Document doc;
        REQUIRE(doc.parseMemory(h));
        eidos::FlatDom dom;
        REQUIRE(eidos::ingest_document(doc, interner, dom));
        eidos::compute_merkle_hashes(dom);
        eidos::compute_simhashes(dom, interner, true);
        doms.push_back(std::move(dom));
    }
    return doms;
}

const eidos::SchemaNode *find_child_by_tag(const eidos::SchemaNode &parent, std::string_view tag) {
    for (const auto &ch : parent.children) {
        if (ch.tag_name == tag) {
            return &ch;
        }
    }
    return nullptr;
}

} // namespace

TEST_CASE("STM preserves parent-child hierarchy and reuses workspace capacity", "[aligner]") {
    const std::string html =
        "<div class=\"grid\">"
        "  <article class=\"card\"><h2>Alpha</h2><div class=\"meta\"><span>$10</span></div></article>"
        "  <article class=\"card\"><h2>Beta</h2><p><span>$20</span></p></article>"
        "</div>";

    eidos::StringInterner interner;
    const auto doms = parse_all({html}, interner);
    const uint32_t art_id = interner.find("article");
    std::vector<uint32_t> cards;
    for (uint32_t i = 0; i < doms[0].nodes.size(); ++i) {
        if (doms[0].nodes[i].kind == eidos::FlatNodeKind::ELEMENT &&
            doms[0].nodes[i].tag_id == art_id) {
            cards.push_back(i);
        }
    }
    REQUIRE(cards.size() == 2);

    const uint32_t card0 = cards[0];
    const uint32_t card1 = cards[1];

    eidos::SchemaNode proto = eidos::build_schema_prototype(doms[0], card0, interner);
    eidos::StmWorkspace ws;
    // Card0 vs Card0: exact match of article(1) + h2(1) + div(1) + span(1) = 4
    REQUIRE(eidos::stm_match_score(proto, doms[0], card0, ws) == 4);
    // Card0 vs Card1: article(1) + h2(1) = 2 (span under <p> cannot match span under <div>)
    REQUIRE(eidos::stm_match_score(proto, doms[0], card1, ws) == 2);

    // Warm workspace capacity stabilizes on repeated calls
    const size_t cap_after_first = ws.dp_buf.capacity();
    for (int i = 0; i < 10; ++i) {
        REQUIRE(eidos::stm_match_score(proto, doms[0], card1, ws) == 2);
    }
    REQUIRE(ws.dp_buf.capacity() == cap_after_first);
}

TEST_CASE("Partial tree alignment splices optional subtrees in order and collapses repeating child lists", "[aligner]") {
    const std::string html =
        "<div class=\"grid\">"
        "  <article class=\"card\">"
        "    <h2>One</h2>"
        "    <ul class=\"tags\"><li>A</li></ul>"
        "    <span class=\"price\">$10</span>"
        "  </article>"
        "  <article class=\"card\">"
        "    <h2>Two</h2>"
        "    <span class=\"badge\">Sale</span>"
        "    <ul class=\"tags\"><li>B</li><li>C</li><li>D</li></ul>"
        "    <span class=\"price\">$20</span>"
        "  </article>"
        "  <article class=\"card\">"
        "    <h2>Three</h2>"
        "    <ul class=\"tags\"><li>E</li><li>F</li></ul>"
        "    <span class=\"price\">$30</span>"
        "  </article>"
        "</div>";

    eidos::StringInterner interner;
    const auto doms = parse_all({html}, interner);
    const auto cand = eidos::discover_records(doms, interner, eidos::MdrConfig{});
    REQUIRE(cand.has_value());
    REQUIRE(cand->instances.size() == 3);

    const eidos::SchemaNode schema = eidos::align_records(doms, interner, *cand, true);
    REQUIRE(schema.tag_name == "article");
    REQUIRE(schema.obs.instance_hits == 3);

    // Expected order: h2 (mandatory), span.badge (optional), ul.tags (mandatory), span.price (mandatory)
    REQUIRE(schema.children.size() == 4);
    REQUIRE(schema.children[0].tag_name == "h2");
    REQUIRE_FALSE(schema.children[0].is_optional);
    REQUIRE(schema.children[0].obs.instance_hits == 3);

    REQUIRE(schema.children[1].tag_name == "span");
    REQUIRE(schema.children[1].is_optional);
    REQUIRE(schema.children[1].obs.instance_hits == 1);
    REQUIRE(schema.children[1].obs.observed_texts == std::vector<std::string>{"Sale"});

    const eidos::SchemaNode *ul = &schema.children[2];
    REQUIRE(ul->tag_name == "ul");
    REQUIRE_FALSE(ul->is_optional);
    REQUIRE(ul->children.size() == 1);
    REQUIRE(ul->children[0].tag_name == "li");
    REQUIRE(ul->children[0].is_repeating);
    REQUIRE(ul->children[0].obs.observed_texts.size() == 6);

    REQUIRE(schema.children[3].tag_name == "span");
    REQUIRE_FALSE(schema.children[3].is_optional);
    REQUIRE(schema.children[3].obs.instance_hits == 3);
}

TEST_CASE("Aligner wraps multi-element stride-2 records in a virtual record root", "[aligner]") {
    const std::string html =
        "<dl>"
        "  <dt>Weight</dt><dd>850g</dd>"
        "  <dt>Layout</dt><dd>75%</dd>"
        "</dl>";

    eidos::StringInterner interner;
    const auto doms = parse_all({html}, interner);
    const auto cand = eidos::discover_records(doms, interner, eidos::MdrConfig{});
    REQUIRE(cand.has_value());
    REQUIRE(cand->stride == 2);

    const eidos::SchemaNode schema = eidos::align_records(doms, interner, *cand, true);
    REQUIRE(schema.is_virtual_record);
    REQUIRE(schema.children.size() == 2);
    REQUIRE(find_child_by_tag(schema, "dt") != nullptr);
    REQUIRE(find_child_by_tag(schema, "dd") != nullptr);
    REQUIRE(schema.children[0].obs.observed_texts == std::vector<std::string>{"Weight", "Layout"});
    REQUIRE(schema.children[1].obs.observed_texts == std::vector<std::string>{"850g", "75%"});
}
