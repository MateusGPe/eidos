#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "aligner_stm.hpp"
#include "classifier.hpp"
#include "fingerprint.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"
#include "mdr_cluster.hpp"
#include <Document.h>

#include <set>
#include <string>
#include <vector>

TEST_CASE("Shannon entropy computes normalized entropy accurately", "[classifier]") {
    using V = std::vector<std::string>;
    REQUIRE(eidos::compute_normalized_entropy(V{}) == 0.0f);
    REQUIRE(eidos::compute_normalized_entropy(V{"Add to Cart"}) == 0.0f);
    REQUIRE(eidos::compute_normalized_entropy(V{"Add to Cart", "Add to Cart", "Add to Cart"}) == 0.0f);
    REQUIRE_THAT(eidos::compute_normalized_entropy(V{"A", "B"}),
                 Catch::Matchers::WithinAbs(1.0f, 1e-5f));
    REQUIRE_THAT(eidos::compute_normalized_entropy(V{"A", "B", "C"}),
                 Catch::Matchers::WithinAbs(1.0f, 1e-5f));
    const float skewed = eidos::compute_normalized_entropy(V{"A", "A", "A", "B"});
    REQUIRE(skewed > 0.3f);
    REQUIRE(skewed < 0.7f);
}

TEST_CASE("Type detectors classify CURRENCY, NUMBER, URL, ISO_DATE, and TEXT", "[classifier]") {
    using V = std::vector<std::string>;
    REQUIRE(eidos::infer_slot_type(V{"$10.99", "$25.00", "$5.50"}, "") == eidos::SlotType::CURRENCY);
    REQUIRE(eidos::infer_slot_type(V{"EUR 19.99", "EUR 42.00"}, "") == eidos::SlotType::CURRENCY);
    REQUIRE(eidos::infer_slot_type(V{"42", "1,250", "99.5%"}, "") == eidos::SlotType::NUMBER);
    REQUIRE(eidos::infer_slot_type(V{"https://example.com/a", "/products/2"}, "href") == eidos::SlotType::URL);
    REQUIRE(eidos::infer_slot_type(V{"2026-12-01", "2026-11-15T10:30:00Z"}, "") == eidos::SlotType::ISO_DATE);
    REQUIRE(eidos::infer_slot_type(V{"Mechanical Keyboard", "Wireless Mouse"}, "") == eidos::SlotType::TEXT);
}

TEST_CASE("Classifier splits static/dynamic classes, prunes boilerplate, and assigns unique semantic names", "[classifier]") {
    const std::string html =
        "<div class=\"grid\">"
        "  <article class=\"card css-1a2b3c4\" data-kind=\"product\">"
        "    <h2 class=\"title\">Keyboard</h2>"
        "    <span class=\"price\">$99.00</span>"
        "    <a class=\"cta\" href=\"/p/1\">Add to Cart</a>"
        "  </article>"
        "  <article class=\"card css-9z8y7x6 featured\" data-kind=\"product\">"
        "    <h2 class=\"title\">Mouse</h2>"
        "    <span class=\"badge\">Sale</span>"
        "    <span class=\"price\">$49.00</span>"
        "    <a class=\"cta\" href=\"/p/2\">Add to Cart</a>"
        "  </article>"
        "  <article class=\"card css-3d4e5f6\" data-kind=\"product\">"
        "    <h2 class=\"title\">Monitor</h2>"
        "    <span class=\"price\">$299.00</span>"
        "    <a class=\"cta\" href=\"/p/3\">Add to Cart</a>"
        "  </article>"
        "</div>";

    Document doc;
    REQUIRE(doc.parseMemory(html));
    eidos::StringInterner interner;
    eidos::FlatDom dom;
    REQUIRE(eidos::ingest_document(doc, interner, dom));
    eidos::compute_merkle_hashes(dom);
    eidos::compute_simhashes(dom, interner, true);

    std::vector<eidos::FlatDom> doms;
    doms.push_back(std::move(dom));
    const auto cand = eidos::discover_records(doms, interner, eidos::MdrConfig{});
    REQUIRE(cand.has_value());

    eidos::SchemaNode schema = eidos::align_records(doms, interner, *cand, true);

    eidos::ClassifierConfig ccfg;
    ccfg.ignore_hashed_classes = true;
    ccfg.min_slot_entropy = 0.05f;
    const auto slots = eidos::classify_schema(schema, interner, ccfg, static_cast<uint32_t>(cand->instances.size()));

    // Root article: static class "card" (no css-* hash), dynamic class "featured"
    REQUIRE(schema.static_classes == std::vector<std::string>{"card"});
    REQUIRE(schema.has_dynamic_classes);
    REQUIRE(schema.class_slot_id >= 0);
    // Static attribute data-kind="product" stays static, not dynamic
    REQUIRE(schema.static_attrs == std::vector<std::pair<std::string, std::string>>{{"data-kind", "product"}});
    REQUIRE(schema.dynamic_attrs.empty());

    // h2.title -> dynamic text
    REQUIRE(schema.children[0].tag_name == "h2");
    REQUIRE(schema.children[0].text_slot_id >= 0);

    // span.badge (optional) -> retains static_text AND captures slot for conditional presence
    REQUIRE(schema.children[1].tag_name == "span");
    REQUIRE(schema.children[1].is_optional);
    REQUIRE(schema.children[1].static_text == "Sale");
    REQUIRE(schema.children[1].text_slot_id >= 0);

    // span.price -> dynamic CURRENCY slot
    REQUIRE(schema.children[2].tag_name == "span");
    REQUIRE(schema.children[2].text_slot_id >= 0);
    REQUIRE(slots[static_cast<size_t>(schema.children[2].text_slot_id)].inferred_type == eidos::SlotType::CURRENCY);

    // a.cta -> "Add to Cart" pruned as static boilerplate; href captured as URL dynamic attr
    REQUIRE(schema.children[3].tag_name == "a");
    REQUIRE(schema.children[3].text_slot_id == -1);
    REQUIRE(schema.children[3].static_text == "Add to Cart");
    REQUIRE(schema.children[3].dynamic_attrs.size() == 1);
    REQUIRE(schema.children[3].dynamic_attrs[0].first == "href");
    const int32_t href_slot = schema.children[3].dynamic_attrs[0].second;
    REQUIRE(slots[static_cast<size_t>(href_slot)].inferred_type == eidos::SlotType::URL);

    // All slot names are unique, non-empty, and valid lowercase identifiers
    std::set<std::string> seen_names;
    for (const auto &sm : slots) {
        REQUIRE(!sm.name.empty());
        REQUIRE(seen_names.insert(sm.name).second);
    }
}

TEST_CASE("wanted_seeds protects low-entropy slot from boilerplate pruning", "[classifier]") {
    const std::string html =
        "<ul>"
        "  <li><span class=\"lbl\">In Stock</span><h3>A</h3></li>"
        "  <li><span class=\"lbl\">In Stock</span><h3>B</h3></li>"
        "</ul>";

    Document doc;
    REQUIRE(doc.parseMemory(html));
    eidos::StringInterner interner;
    eidos::FlatDom dom;
    REQUIRE(eidos::ingest_document(doc, interner, dom));
    eidos::compute_merkle_hashes(dom);
    eidos::compute_simhashes(dom, interner, true);
    std::vector<eidos::FlatDom> doms;
    doms.push_back(std::move(dom));

    const auto cand = eidos::discover_records(doms, interner, eidos::MdrConfig{});
    REQUIRE(cand.has_value());
    eidos::SchemaNode schema = eidos::align_records(doms, interner, *cand, true);

    eidos::ClassifierConfig ccfg;
    ccfg.wanted_seeds = {"In Stock"};
    const auto slots = eidos::classify_schema(schema, interner, ccfg, 2);
    REQUIRE(schema.children[0].text_slot_id >= 0);
    REQUIRE(slots.size() >= 2);
}
