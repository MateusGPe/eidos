#include <catch2/catch_test_macros.hpp>

#include "common/filter_matcher.hpp"
#include "context/runtime_context.hpp"
#include "eidos.h"

#include <string>

using namespace eidos;
using namespace eidos::common;

TEST_CASE("FilterMatcher: exact, prefix, AhoCorasick substring & word modes", "[filter_matcher]") {
    FilterMatcher m;
    m.add_exact("id");
    m.add_exact("class");
    m.add_prefix("data-gtm");
    m.add_substring("blurred");
    m.add_word("cart");
    m.add_word("pre\xC3\xA7o"); // "preço"
    m.compile();

    // Exact
    REQUIRE(m.matches("id"));
    REQUIRE(m.matches("CLASS")); // case-insensitive
    REQUIRE_FALSE(m.matches("identifier"));

    // Prefix
    REQUIRE(m.matches("data-gtm-click"));
    REQUIRE(m.matches("DATA-GTM"));
    REQUIRE_FALSE(m.matches("x-data-gtm"));

    // Substring (Aho-Corasick)
    REQUIRE(m.matches("card-blurred-v2"));
    REQUIRE(m.matches("BLURRED"));

    // Word (Aho-Corasick + word boundary)
    REQUIRE(m.matches("Add to Cart"));
    REQUIRE_FALSE(m.matches("cartoon"));
#if EIDOS_HAS_UTF8PROC
    REQUIRE(m.matches("Ver Pre\xC3\x87o!"));
    REQUIRE_FALSE(m.matches("pre\xC3\xA7os"));
#endif
}

TEST_CASE("FilterMatcher: RE2 regexes and invalid regex handling", "[filter_matcher]") {
    FilterMatcher m;
    std::string err;
    const bool added = m.add_regex("^btn-[0-9]{3,}$", &err);
#if EIDOS_HAS_RE2
    REQUIRE(added);
    REQUIRE(err.empty());
    REQUIRE_FALSE(m.add_regex("[unclosed", &err));
    REQUIRE_FALSE(err.empty());
    m.compile();

    REQUIRE(m.has_regexes());
    REQUIRE(m.matches("btn-123"));
    REQUIRE(m.matches("btn-9999"));
    REQUIRE_FALSE(m.matches("btn-12"));
    REQUIRE_FALSE(m.matches("xbtn-123"));
#else
    REQUIRE_FALSE(added);
    m.compile();
    REQUIRE_FALSE(m.has_regexes());
    REQUIRE_FALSE(m.matches("btn-123"));
#endif
}

TEST_CASE("RuntimeContext: JSON round-trip and CompiledContext matchers for *_regexes", "[filter_matcher][runtime_context]") {
    RuntimeContext ctx;
    const std::string json = R"({
        "purchase_cue_regexes": ["(?i)\\bcompre\\s+agora\\b"],
        "non_price_number_exclusion_regexes": ["^sku-\\d+$"],
        "non_semantic_class_regexes": ["^u-[a-z]+-[0-9]+$"],
        "analytics_attr_regexes": ["^data-track-[a-z0-9_]+$"],
        "transient_state_class_regexes": ["^state-(open|busy)$"],
        "hashed_class_regexes": ["^css-[a-z0-9]{6,}$"],
        "type_pattern_regexes": {
            "CURRENCY": ["^BRL\\s+[0-9]+$"]
        }
    })";
    REQUIRE(ctx.load_json(json, true));

    const auto snap = ctx.snapshot();
#if EIDOS_HAS_RE2
    REQUIRE(snap->purchase_cue_matcher.matches("Compre   agora!"));
    REQUIRE(snap->non_price_exclusion_matcher.matches("sku-42"));
    REQUIRE(snap->non_semantic_class_matcher.matches("u-flex-10"));
    REQUIRE(snap->analytics_attr_matcher.matches("data-track-id_1"));
    REQUIRE(snap->transient_class_matcher.matches("state-open"));
    REQUIRE(snap->hashed_class_matcher.matches("css-abc123"));
#endif

    // Round-trip save/load preserves all regex keys
    const std::string saved = ctx.save_json();
    RuntimeContext ctx2;
    REQUIRE(ctx2.load_json(saved, false));
    const auto snap2 = ctx2.snapshot();
#if EIDOS_HAS_RE2
    REQUIRE(snap2->purchase_cue_matcher.matches("Compre agora"));
    REQUIRE(snap2->transient_class_matcher.matches("state-busy"));
    REQUIRE(snap2->hashed_class_matcher.matches("css-xyz789"));
#endif
}
