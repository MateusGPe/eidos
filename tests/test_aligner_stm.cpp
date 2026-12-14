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

TEST_CASE("Transparent wrapper contraction aligns wrapped nodes across depth changes", "[aligner_stm]") {
    const std::string html = R"(
      <section class="grid">
        <article class="card"><h3>Alpha</h3><span class="price">$10.00</span></article>
        <article class="card"><h3>Beta</h3><span class="price">$20.00</span></article>
        <article class="card"><h3>Gamma</h3><div><span><span class="price">$30.00</span></span></div></article>
      </section>
    )";

    eidos::StringInterner interner;
    const auto doms = parse_all({html}, interner);
    const uint32_t card_tag = interner.find("article");
    eidos::ContainerCandidate cand;
    for (uint32_t i = 0; i < doms[0].nodes.size(); ++i) {
        if (doms[0].nodes[i].kind == eidos::FlatNodeKind::ELEMENT &&
            doms[0].nodes[i].tag_id == card_tag) {
            cand.instances.push_back(eidos::RecordInstance{0, doms[0].nodes[i].parent_idx, {i}});
        }
    }
    REQUIRE(cand.instances.size() == 3);

    eidos::AlignerConfig off_cfg;
    off_cfg.enable_wrapper_contraction = false;
    const eidos::SchemaNode schema_off = eidos::align_records(doms, interner, cand, off_cfg);
    const auto *price_off = find_child_by_tag(schema_off, "span");
    REQUIRE(price_off != nullptr);
    REQUIRE(price_off->obs.observed_texts.size() == 2);

    eidos::AlignerConfig on_cfg;
    on_cfg.enable_wrapper_contraction = true;
    on_cfg.enable_partial_tree_alignment = false;
    const eidos::SchemaNode schema_on = eidos::align_records(doms, interner, cand, on_cfg);
    const auto *price_on = find_child_by_tag(schema_on, "span");
    REQUIRE(price_on != nullptr);
    REQUIRE(price_on->obs.observed_texts == std::vector<std::string>{"$10.00", "$20.00", "$30.00"});
}

TEST_CASE("Partial Tree Alignment (PTA) seeds from most complete record and splices optional nodes", "[aligner_stm]") {
    const std::string html = R"(
      <section class="grid">
        <article class="card"><h3>A</h3></article>
        <article class="card"><h3>B</h3><span class="price">$20</span></article>
        <article class="card"><h3>C</h3><span class="badge">New</span><span class="price">$30</span></article>
        <article class="card"><h3>D</h3><span class="price">$40</span><span class="stock">In stock</span></article>
      </section>
    )";

    eidos::StringInterner interner;
    const auto doms = parse_all({html}, interner);
    const uint32_t card_tag = interner.find("article");
    eidos::ContainerCandidate cand;
    for (uint32_t i = 0; i < doms[0].nodes.size(); ++i) {
        if (doms[0].nodes[i].kind == eidos::FlatNodeKind::ELEMENT &&
            doms[0].nodes[i].tag_id == card_tag) {
            cand.instances.push_back(eidos::RecordInstance{0, doms[0].nodes[i].parent_idx, {i}});
        }
    }
    REQUIRE(cand.instances.size() == 4);

    eidos::AlignerConfig pta_cfg;
    pta_cfg.enable_partial_tree_alignment = true;
    const eidos::SchemaNode schema = eidos::align_records(doms, interner, cand, pta_cfg);
    REQUIRE(schema.children.size() == 4);
    REQUIRE(schema.children[0].tag_name == "h3");
    REQUIRE(!schema.children[0].is_optional);
    REQUIRE(schema.children[1].tag_name == "span");
    REQUIRE(schema.children[1].is_optional);
    REQUIRE(schema.children[1].obs.observed_texts == std::vector<std::string>{"New"});
    REQUIRE(schema.children[2].tag_name == "span");
    REQUIRE(schema.children[2].obs.observed_texts == std::vector<std::string>{"$30", "$40", "$20"});
    REQUIRE(schema.children[3].tag_name == "span");
    REQUIRE(schema.children[3].is_optional);
    REQUIRE(schema.children[3].obs.observed_texts == std::vector<std::string>{"In stock"});
}

TEST_CASE("Weighted STM assigns higher match score to semantic tags and structural attributes", "[aligner_stm]") {
    const std::string sem_html = "<article><a href=\"/p1\">Link</a><time datetime=\"2026-01-01\">Jan</time></article>";
    const std::string gen_html = "<article><div>Link</div><span>Jan</span></article>";

    eidos::StringInterner interner;
    const auto doms = parse_all({sem_html, gen_html}, interner);

    auto find_article = [&](const eidos::FlatDom &d) -> uint32_t {
        const uint32_t art = interner.find("article");
        for (uint32_t i = 0; i < d.nodes.size(); ++i) {
            if (d.nodes[i].kind == eidos::FlatNodeKind::ELEMENT && d.nodes[i].tag_id == art) {
                return i;
            }
        }
        return eidos::EIDOS_NO_NODE;
    };

    const uint32_t sem_root = find_article(doms[0]);
    const uint32_t gen_root = find_article(doms[1]);
    const eidos::SchemaNode sem_schema = eidos::build_schema_prototype(doms[0], sem_root, interner);
    const eidos::SchemaNode gen_schema = eidos::build_schema_prototype(doms[1], gen_root, interner);

    eidos::StmWorkspace ws;
    const int32_t unweighted_sem = eidos::stm_match_score(sem_schema, doms[0], sem_root, ws, &interner, false);
    const int32_t unweighted_gen = eidos::stm_match_score(gen_schema, doms[1], gen_root, ws, &interner, false);
    REQUIRE(unweighted_sem == unweighted_gen);

    const int32_t weighted_sem = eidos::stm_match_score(sem_schema, doms[0], sem_root, ws, &interner, true);
    const int32_t weighted_gen = eidos::stm_match_score(gen_schema, doms[1], gen_root, ws, &interner, true);
    REQUIRE(weighted_sem > weighted_gen);
}

// ===== Adversarial additions =====

namespace {

uint32_t nth_element_by_tag(const eidos::FlatDom &dom, const eidos::StringInterner &interner,
                            std::string_view tag, size_t nth = 0) {
    const uint32_t id = interner.find(tag);
    size_t seen = 0;
    for (uint32_t i = 0; i < dom.nodes.size(); ++i) {
        if (dom.nodes[i].kind == eidos::FlatNodeKind::ELEMENT && dom.nodes[i].tag_id == id) {
            if (seen++ == nth) {
                return i;
            }
        }
    }
    return eidos::EIDOS_NO_NODE;
}

} // namespace

TEST_CASE("is_transparent_wrapper rejects invalid indices, text nodes, semantic attrs and mixed text", "[aligner][hardening]") {
    eidos::StringInterner interner;
    const auto doms = parse_all({
        "<body><div><p>x</p></div>"
        "<div id=\"k\"><p>x</p></div>"
        "<div>hello<p>x</p></div>"
        "<div>  \n <p>x</p> </div>"
        "<div><p>a</p><p>b</p></div>"
        "<span></span></body>"}, interner);
    const auto &dom = doms[0];

    // Invalid indices must be rejected (function is noexcept; must not read out of bounds).
    REQUIRE_FALSE(eidos::is_transparent_wrapper(dom, eidos::EIDOS_NO_NODE, interner));
    REQUIRE_FALSE(eidos::is_transparent_wrapper(dom, static_cast<uint32_t>(dom.nodes.size()), interner));

    REQUIRE(eidos::is_transparent_wrapper(dom, nth_element_by_tag(dom, interner, "div", 0), interner));
    REQUIRE_FALSE(eidos::is_transparent_wrapper(dom, nth_element_by_tag(dom, interner, "div", 1), interner)); // id
    REQUIRE_FALSE(eidos::is_transparent_wrapper(dom, nth_element_by_tag(dom, interner, "div", 2), interner)); // direct text
    REQUIRE(eidos::is_transparent_wrapper(dom, nth_element_by_tag(dom, interner, "div", 3), interner));      // whitespace only
    REQUIRE_FALSE(eidos::is_transparent_wrapper(dom, nth_element_by_tag(dom, interner, "div", 4), interner)); // 2 children
    REQUIRE_FALSE(eidos::is_transparent_wrapper(dom, nth_element_by_tag(dom, interner, "span", 0), interner)); // 0 children
    REQUIRE_FALSE(eidos::is_transparent_wrapper(dom, nth_element_by_tag(dom, interner, "p", 0), interner));    // not div/span

    // A TEXT node is never a wrapper.
    for (uint32_t i = 0; i < dom.nodes.size(); ++i) {
        if (dom.nodes[i].kind == eidos::FlatNodeKind::TEXT) {
            REQUIRE_FALSE(eidos::is_transparent_wrapper(dom, i, interner));
        }
    }
}

TEST_CASE("unwrap_transparent descends mixed div/span chains to the first non-wrapper", "[aligner][hardening]") {
    eidos::StringInterner interner;
    const auto doms = parse_all({"<body><div><span><div><h1>t</h1></div></span></div></body>"}, interner);
    const auto &dom = doms[0];
    const uint32_t outer = nth_element_by_tag(dom, interner, "div", 0);
    const uint32_t h1 = nth_element_by_tag(dom, interner, "h1", 0);
    REQUIRE(eidos::unwrap_transparent(dom, outer, interner) == h1);
    // Non-wrapper input is returned unchanged.
    REQUIRE(eidos::unwrap_transparent(dom, h1, interner) == h1);
    // Out-of-range input must be returned as-is, not dereferenced.
    REQUIRE(eidos::unwrap_transparent(dom, eidos::EIDOS_NO_NODE, interner) == eidos::EIDOS_NO_NODE);
}

TEST_CASE("Weighted STM scores exact tag/attribute weights; unweighted is flat", "[aligner][hardening]") {
    eidos::StringInterner interner;
    const auto doms = parse_all({"<body><div><a href=\"/x\">t</a><span>s</span></div></body>"}, interner);
    const auto &dom = doms[0];
    const uint32_t root = nth_element_by_tag(dom, interner, "div", 0);
    const auto proto = eidos::build_schema_prototype(dom, root, interner);
    REQUIRE(proto.tag_name == "div");
    REQUIRE(proto.children.size() == 2);

    eidos::StmWorkspace ws;
    // div(512) + a(1536 + 256 for href) + span(512) = 2816, no class overlap.
    REQUIRE(eidos::stm_match_score(proto, dom, root, ws, &interner, true) == 2816);
    // Unweighted: 3 nodes * 1024.
    REQUIRE(eidos::stm_match_score(proto, dom, root, ws, &interner, false) == 3072);
    // The legacy overload returns node count.
    REQUIRE(eidos::stm_match_score(proto, dom, root, ws) == 3);
    // Mismatched root tag scores zero.
    const uint32_t a_idx = nth_element_by_tag(dom, interner, "a", 0);
    REQUIRE(eidos::stm_match_score(proto, dom, a_idx, ws, &interner, true) == 0);
}

TEST_CASE("align_records on an empty candidate returns an empty schema", "[aligner][hardening]") {
    eidos::StringInterner interner;
    const std::vector<eidos::FlatDom> doms;
    eidos::ContainerCandidate cand;
    for (const bool partial : {true, false}) {
        eidos::AlignerConfig cfg;
        cfg.enable_partial_tree_alignment = partial;
        const auto s = eidos::align_records(doms, interner, cand, cfg);
        REQUIRE(s.tag_name.empty());
        REQUIRE(s.children.empty());
        REQUIRE(s.obs.instance_hits == 0);
        REQUIRE_FALSE(s.is_virtual_record);
    }
}

TEST_CASE("align_records computes per-node hit counts and optional flags across heterogeneous records", "[aligner][hardening]") {
    eidos::StringInterner interner;
    const auto doms = parse_all({
        "<body><article><h2>A</h2><span class=\"p\">1</span></article></body>",
        "<body><article><h2>B</h2></article></body>",
        "<body><article><h2>C</h2><span class=\"p\">3</span><em>x</em></article></body>"}, interner);

    eidos::ContainerCandidate cand;
    for (size_t d = 0; d < doms.size(); ++d) {
        eidos::RecordInstance inst;
        inst.doc_idx = d;
        inst.root_node_indices = {nth_element_by_tag(doms[d], interner, "article")};
        cand.instances.push_back(inst);
    }

    for (const bool partial : {true, false}) {
        eidos::AlignerConfig cfg;
        cfg.enable_partial_tree_alignment = partial;
        const auto root = eidos::align_records(doms, interner, cand, cfg);
        REQUIRE(root.tag_name == "article");
        REQUIRE(root.obs.instance_hits == 3);
        REQUIRE_FALSE(root.is_optional);

        const auto *h2 = find_child_by_tag(root, "h2");
        const auto *span = find_child_by_tag(root, "span");
        const auto *em = find_child_by_tag(root, "em");
        REQUIRE(h2 != nullptr);
        REQUIRE(span != nullptr);
        REQUIRE(em != nullptr);
        REQUIRE(h2->obs.instance_hits == 3);
        REQUIRE_FALSE(h2->is_optional);
        REQUIRE(span->obs.instance_hits == 2);
        REQUIRE(span->is_optional);
        REQUIRE(em->obs.instance_hits == 1);
        REQUIRE(em->is_optional);
        REQUIRE(h2->obs.observed_texts.size() == 3);
    }
}

TEST_CASE("Prototype collapses adjacent identical siblings into one repeating node", "[aligner][hardening]") {
    eidos::StringInterner interner;
    const auto doms = parse_all({"<body><ul><li>a</li><li>b</li><li>c</li></ul></body>"}, interner);
    eidos::ContainerCandidate cand;
    eidos::RecordInstance inst;
    inst.doc_idx = 0;
    inst.root_node_indices = {nth_element_by_tag(doms[0], interner, "ul")};
    cand.instances.push_back(inst);
    const auto root = eidos::align_records(doms, interner, cand, eidos::AlignerConfig{});
    REQUIRE(root.tag_name == "ul");
    REQUIRE(root.children.size() == 1);
    REQUIRE(root.children[0].tag_name == "li");
    REQUIRE(root.children[0].is_repeating);
    // Every <li> instance must be observed (3 texts), not just the first.
    REQUIRE(root.children[0].obs.instance_hits == 3);
    REQUIRE(root.children[0].obs.observed_texts == std::vector<std::string>({"a", "b", "c"}));
}
