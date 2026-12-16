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
    REQUIRE(eidos::infer_slot_type(V{"42", "1,250", "99.5"}, "") == eidos::SlotType::NUMBER);
    REQUIRE(eidos::infer_slot_type(V{"42%", "99.5%", "10%"}, "") == eidos::SlotType::PERCENTAGE);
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

TEST_CASE("Intra-node token LCS strips static affixes and infers micro-slot types", "[classifier]") {
    const std::string html =
        "<section class=\"feed\">"
        "  <article class=\"post\"><h3>Alpha</h3>"
        "    <span class=\"pub\">Published on 2026-10-12</span>"
        "    <span class=\"deal\">R$ 199,90 a vista</span>"
        "  </article>"
        "  <article class=\"post\"><h3>Beta</h3>"
        "    <span class=\"pub\">Published on 2026-11-15</span>"
        "    <span class=\"deal\">R$ 249,00 a vista</span>"
        "  </article>"
        "</section>";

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

    // Off: falls back to TEXT
    eidos::SchemaNode schema_off = eidos::align_records(doms, interner, *cand, true);
    eidos::ClassifierConfig off_cfg;
    off_cfg.enable_token_lcs = false;
    const auto slots_off = eidos::classify_schema(schema_off, interner, off_cfg, 2);
    REQUIRE(slots_off[static_cast<size_t>(schema_off.children[1].text_slot_id)].inferred_type == eidos::SlotType::TEXT);
    REQUIRE(slots_off[static_cast<size_t>(schema_off.children[2].text_slot_id)].inferred_type == eidos::SlotType::TEXT);

    // On: strips "Published on " and " a vista", inferring ISO_DATE and CURRENCY
    eidos::SchemaNode schema_on = eidos::align_records(doms, interner, *cand, true);
    eidos::ClassifierConfig on_cfg;
    on_cfg.enable_token_lcs = true;
    const auto slots_on = eidos::classify_schema(schema_on, interner, on_cfg, 2);
    REQUIRE(schema_on.children[1].text_prefix_strip == "Published on ");
    REQUIRE(schema_on.children[1].text_suffix_strip.empty());
    REQUIRE(slots_on[static_cast<size_t>(schema_on.children[1].text_slot_id)].inferred_type == eidos::SlotType::ISO_DATE);

    REQUIRE(schema_on.children[2].text_prefix_strip.empty());
    REQUIRE(schema_on.children[2].text_suffix_strip == " a vista");
    REQUIRE(slots_on[static_cast<size_t>(schema_on.children[2].text_slot_id)].inferred_type == eidos::SlotType::CURRENCY);
}

TEST_CASE("Semantic context propagation disambiguates NUMBER near buy/cart cues as CURRENCY", "[classifier]") {
    const std::string html =
        "<section class=\"grid\">"
        "  <article class=\"card\"><h3>Alpha</h3><span class=\"val\">199.90</span><button>Add to Cart</button></article>"
        "  <article class=\"card\"><h3>Beta</h3><span class=\"val\">249.50</span><button>Add to Cart</button></article>"
        "</section>";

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

    eidos::SchemaNode schema_off = eidos::align_records(doms, interner, *cand, true);
    eidos::ClassifierConfig off_cfg;
    off_cfg.enable_context_propagation = false;
    const auto slots_off = eidos::classify_schema(schema_off, interner, off_cfg, 2);
    REQUIRE(slots_off[static_cast<size_t>(schema_off.children[1].text_slot_id)].inferred_type == eidos::SlotType::NUMBER);

    eidos::SchemaNode schema_on = eidos::align_records(doms, interner, *cand, true);
    eidos::ClassifierConfig on_cfg;
    on_cfg.enable_context_propagation = true;
    const auto slots_on = eidos::classify_schema(schema_on, interner, on_cfg, 2);
    REQUIRE(slots_on[static_cast<size_t>(schema_on.children[1].text_slot_id)].inferred_type == eidos::SlotType::CURRENCY);
}

// ===== Hardening additions =====

namespace {

struct ClFit {
    eidos::StringInterner interner;
    eidos::SchemaNode schema;
    std::vector<eidos::SlotMetrics> slots;
    std::vector<std::pair<std::string, std::string>> aliases;
};

void cl_fit(ClFit &out, const std::string &html, eidos::ClassifierConfig ccfg = {}) {
    Document doc;
    REQUIRE(doc.parseMemory(html));
    eidos::FlatDom dom;
    REQUIRE(eidos::ingest_document(doc, out.interner, dom));
    eidos::compute_merkle_hashes(dom);
    eidos::compute_simhashes(dom, out.interner, true);
    std::vector<eidos::FlatDom> doms;
    doms.push_back(std::move(dom));
    const auto cand = eidos::discover_records(doms, out.interner, eidos::MdrConfig{});
    REQUIRE(cand.has_value());
    out.schema = eidos::align_records(doms, out.interner, *cand, true);
    out.slots = eidos::classify_schema(out.schema, out.interner, ccfg,
                                       static_cast<uint32_t>(cand->instances.size()), &out.aliases);
}

} // namespace

TEST_CASE("Slot type detectors honour format boundaries and the 70% majority rule", "[classifier][hardening]") {
    using eidos::SlotType;
    using V = std::vector<std::string>;
    // ISO dates must be real calendar-shaped values, not just digit patterns.
    REQUIRE(eidos::value_matches_slot_type("2026-12-01", SlotType::ISO_DATE));
    REQUIRE(eidos::value_matches_slot_type("  2026-12-01T10:00:00Z ", SlotType::ISO_DATE));
    REQUIRE_FALSE(eidos::value_matches_slot_type("2026-12-0", SlotType::ISO_DATE));
    REQUIRE_FALSE(eidos::value_matches_slot_type("2026-12-01x", SlotType::ISO_DATE));
    CHECK_FALSE(eidos::value_matches_slot_type("2026-13-01", SlotType::ISO_DATE)); // month 13
    CHECK_FALSE(eidos::value_matches_slot_type("2026-00-10", SlotType::ISO_DATE)); // month 0
    CHECK_FALSE(eidos::value_matches_slot_type("2026-12-32", SlotType::ISO_DATE)); // day 32

    // Numbers.
    REQUIRE(eidos::value_matches_slot_type("-1,250.50", SlotType::NUMBER));
    REQUIRE(eidos::value_matches_slot_type("42%", SlotType::PERCENTAGE));
    REQUIRE(!eidos::value_matches_slot_type("42%", SlotType::NUMBER));
    REQUIRE_FALSE(eidos::value_matches_slot_type("%", SlotType::NUMBER));
    REQUIRE_FALSE(eidos::value_matches_slot_type("+-5", SlotType::NUMBER));
    REQUIRE_FALSE(eidos::value_matches_slot_type(".", SlotType::NUMBER));
    REQUIRE_FALSE(eidos::value_matches_slot_type("12abc", SlotType::NUMBER));

    // Currency, including negative amounts and trailing symbols.
    REQUIRE(eidos::value_matches_slot_type("$5.00", SlotType::CURRENCY));
    REQUIRE(eidos::value_matches_slot_type("R$ 1.299,90", SlotType::CURRENCY));
    REQUIRE(eidos::value_matches_slot_type("19,99 \xE2\x82\xAC", SlotType::CURRENCY));
    REQUIRE_FALSE(eidos::value_matches_slot_type("$", SlotType::CURRENCY));
    REQUIRE_FALSE(eidos::value_matches_slot_type("5.00", SlotType::CURRENCY)); // no marker
    CHECK(eidos::value_matches_slot_type("-$5.00", SlotType::CURRENCY));     // refund / discount amount

    // Empty / whitespace never matches any typed slot but TEXT-like ones also reject it.
    REQUIRE_FALSE(eidos::value_matches_slot_type("", SlotType::TEXT));
    REQUIRE_FALSE(eidos::value_matches_slot_type(" \t", SlotType::URL, "href"));

    // 70% majority: 7/10 passes, 2/3 does not.
    V seven_of_ten(7, "12");
    for (int i = 0; i < 3; ++i) seven_of_ten.push_back("word");
    REQUIRE(eidos::infer_slot_type(seven_of_ten, "") == SlotType::NUMBER);
    REQUIRE(eidos::infer_slot_type(V{"1", "2", "x"}, "") == SlotType::TEXT);
    // Blank entries don't dilute the vote; all-blank is TEXT.
    REQUIRE(eidos::infer_slot_type(V{"", "  ", "5", "6"}, "") == SlotType::NUMBER);
    REQUIRE(eidos::infer_slot_type(V{"", " "}, "") == SlotType::TEXT);
    REQUIRE(eidos::infer_slot_type(V{}, "") == SlotType::TEXT);
    // Attribute name forces URL typing of src/href values.
    REQUIRE(eidos::infer_slot_type(V{"a.png", "b.png"}, "src") == SlotType::URL);
    REQUIRE(eidos::infer_slot_type(V{"a.png", "b.png"}, "alt") == SlotType::TEXT);

    for (auto t : {SlotType::TEXT, SlotType::NUMBER, SlotType::CURRENCY, SlotType::URL,
                   SlotType::ISO_DATE, SlotType::CLASS_LIST}) {
        const auto name = eidos::slot_type_name(t);
        REQUIRE_FALSE(name.empty());
        for (char c : name) REQUIRE((std::isupper(static_cast<unsigned char>(c)) || c == '_'));
    }
    REQUIRE(eidos::slot_type_name(static_cast<SlotType>(200)) == "TEXT");
}

TEST_CASE("Entropy is bounded, scale-free and independent of value order", "[classifier][hardening]") {
    using V = std::vector<std::string>;
    // n distinct values -> exactly 1.0 regardless of n.
    for (size_t n : {2u, 3u, 8u, 100u}) {
        V v;
        for (size_t i = 0; i < n; ++i) v.push_back("v" + std::to_string(i));
        REQUIRE_THAT(eidos::compute_normalized_entropy(v), Catch::Matchers::WithinAbs(1.0f, 1e-5f));
    }
    // Known value: {A,A,B,B,C,C,C,C}: H = 1.5 bits, max 3 bits -> 0.5.
    V a{"A", "A", "B", "B", "C", "C", "C", "C"};
    REQUIRE_THAT(eidos::compute_normalized_entropy(a), Catch::Matchers::WithinAbs(0.5f, 1e-5f));
    V b = a;
    std::reverse(b.begin(), b.end());
    REQUIRE(eidos::compute_normalized_entropy(a) == eidos::compute_normalized_entropy(b));
    // Empty strings are values like any other and count as a distinct symbol.
    REQUIRE_THAT(eidos::compute_normalized_entropy(V{"", "x"}), Catch::Matchers::WithinAbs(1.0f, 1e-5f));
    REQUIRE(eidos::compute_normalized_entropy(V{"", "", ""}) == 0.0f);
    // Case-sensitive distinctness.
    REQUIRE(eidos::compute_normalized_entropy(V{"Sale", "sale"}) > 0.99f);
    // 1 outlier among 1000 identical values stays strictly within (0, 1).
    V big(999, "same");
    big.push_back("odd");
    const float e = eidos::compute_normalized_entropy(big);
    REQUIRE(e > 0.0f);
    REQUIRE(e < 0.05f);
}

TEST_CASE("Token LCS affixes: exact prefixes/suffixes, uneven token counts, currency guard and strip no-ops", "[classifier][hardening]") {
    using V = std::vector<std::string>;
    auto [p1, s1] = eidos::compute_token_lcs_affixes(V{"Rated 4.5 stars", "Rated 3.0 stars", "Rated 5.0 stars"});
    REQUIRE(p1 == "Rated ");
    REQUIRE(s1 == " stars");

    // Different token counts: the shared suffix must be aligned from the END of each value.
    auto [p2, s2] = eidos::compute_token_lcs_affixes(V{"Only 5 left", "Only 12 items left"});
    REQUIRE(p2 == "Only ");
    REQUIRE(s2 == " left");

    // Currency marker token is never consumed as a prefix.
    auto [p3, s3] = eidos::compute_token_lcs_affixes(V{"$ 5", "$ 7"});
    REQUIRE(p3.empty());
    REQUIRE(s3.empty());

    // Single-token values or <2 values -> nothing to strip.
    REQUIRE(eidos::compute_token_lcs_affixes(V{"a", "b"}) == std::pair<std::string, std::string>{});
    REQUIRE(eidos::compute_token_lcs_affixes(V{"only one value here"}) == std::pair<std::string, std::string>{});
    REQUIRE(eidos::compute_token_lcs_affixes(V{}) == std::pair<std::string, std::string>{});
    // Identical values: at least one core token must remain.
    auto [p4, s4] = eidos::compute_token_lcs_affixes(V{"same words", "same words"});
    REQUIRE((p4.size() + s4.size()) < std::string("same words").size());

    // strip_text_affixes
    std::string t = "Rated 4.5 stars";
    eidos::strip_text_affixes(t, "Rated ", " stars");
    REQUIRE(t == "4.5");
    std::string whole = "abc";
    eidos::strip_text_affixes(whole, "abc", "");   // never reduce a value to the empty string
    REQUIRE(whole == "abc");
    std::string untouched = "xyz";
    eidos::strip_text_affixes(untouched, "Rated ", " stars");
    REQUIRE(untouched == "xyz");
    std::string overlap = "aba";
    eidos::strip_text_affixes(overlap, "ab", "ba"); // overlapping affixes must not underflow
    REQUIRE_FALSE(overlap.empty());
    std::string e;
    eidos::strip_text_affixes(e, "a", "b");
    REQUIRE(e.empty());
}

TEST_CASE("Mandatory node whose text is present in only some records must stay a slot, not static text", "[classifier][hardening]") {
    ClFit f;
    cl_fit(f,
        "<ul>"
        "<li><h3>A</h3><em class=\"tag\">Sale</em></li>"
        "<li><h3>B</h3><em class=\"tag\"></em></li>"
        "<li><h3>C</h3><em class=\"tag\">Sale</em></li>"
        "<li><h3>D</h3><em class=\"tag\"></em></li>"
        "</ul>");
    const eidos::SchemaNode *em = nullptr;
    for (const auto &c : f.schema.children) if (c.tag_name == "em") em = &c;
    REQUIRE(em != nullptr);
    // "Sale" is NOT constant across all 4 records (2 records have empty tag) => cannot be static boilerplate.
    REQUIRE(em->static_text.empty());
    REQUIRE(em->text_slot_id >= 0);
}

TEST_CASE("Semantic context: purchase cues are word-level, so 'Workshop' does not turn numbers into prices", "[classifier][hardening]") {
    ClFit f;
    cl_fit(f,
        "<ul>"
        "<li><h3>Workshop Alpha</h3><span class=\"seats\">12</span></li>"
        "<li><h3>Workshop Beta</h3><span class=\"seats\">30</span></li>"
        "<li><h3>Workshop Gamma</h3><span class=\"seats\">8</span></li>"
        "</ul>");
    const eidos::SchemaNode *seats = nullptr;
    for (const auto &c : f.schema.children) if (c.tag_name == "span") seats = &c;
    REQUIRE(seats != nullptr);
    REQUIRE(seats->text_slot_id >= 0);
    REQUIRE(f.slots[static_cast<size_t>(seats->text_slot_id)].inferred_type == eidos::SlotType::NUMBER);
}

TEST_CASE("Slot naming is unique, sanitized and honours labeled-seed bindings with aliases", "[classifier][hardening]") {
    eidos::ClassifierConfig ccfg;
    ccfg.labeled_seeds = {{"Product Title!", {"Alpha"}}, {"Product Title!", {"Beta"}}};
    ClFit f;
    cl_fit(f,
        "<ul>"
        "<li><b class=\"nm\">Alpha</b><i class=\"nm2\">x1</i></li>"
        "<li><b class=\"nm\">Beta</b><i class=\"nm2\">x2</i></li>"
        "<li><b class=\"nm\">Gamma</b><i class=\"nm2\">x3</i></li>"
        "</ul>", ccfg);

    std::set<std::string> names;
    for (const auto &s : f.slots) {
        REQUIRE_FALSE(s.name.empty());
        REQUIRE(names.insert(s.name).second);
        for (char c : s.name) REQUIRE((std::islower(static_cast<unsigned char>(c)) || std::isdigit(static_cast<unsigned char>(c)) || c == '_'));
    }
    // Two labeled seeds with the same label sanitise to the same name; the second must be de-duplicated, not overwritten.
    REQUIRE(names.count("product_title") == 1);
    // Every alias maps an ORIGINAL existing-name to a name that exists.
    for (const auto &[orig, now] : f.aliases) {
        REQUIRE(orig != now);
        REQUIRE(names.count(now) == 1);
    }
}
