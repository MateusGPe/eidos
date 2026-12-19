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

TEST_CASE("FilterMatcher: empty inputs, boundaries, and long ASCII folding", "[filter_matcher]") {
    FilterMatcher m;
    CHECK(m.empty());
    CHECK_FALSE(m.has_regexes());
    CHECK_FALSE(m.matches(""));
    CHECK_FALSE(m.matches("anything"));

    // Empty literal patterns are ignored
    m.add_exact("");
    m.add_prefix("");
    m.add_substring("");
    m.add_word("");
    m.compile();
    CHECK(m.empty());
    CHECK_FALSE(m.matches(""));
    CHECK_FALSE(m.matches("nonempty"));

    // Empty regex pattern fails with explicit error message
    std::string err;
    CHECK_FALSE(m.add_regex("", &err));
#if EIDOS_HAS_RE2
    CHECK(err == "empty regex pattern");
#else
    CHECK_FALSE(err.empty());
#endif

    // ASCII input > 256 bytes exercises heap-buffer case-folding path
    const std::string long_exact = std::string(300, 'A') + "TAIL";
    const std::string long_prefix = std::string(280, 'B') + "PRE";
    const std::string long_word = std::string(270, 'X') + " NEEDLE " + std::string(40, 'Y');
    m.add_exact(long_exact);
    m.add_prefix(long_prefix);
    m.add_substring("MIDMARKER");
    m.add_word("needle");
    // Duplicate entries are deduplicated cleanly
    m.add_exact(long_exact);
    m.add_prefix(long_prefix);
    m.compile();

    CHECK(m.matches(std::string(300, 'a') + "tail"));
    CHECK(m.matches(std::string(300, 'A') + "TAIL"));
    CHECK_FALSE(m.matches(std::string(299, 'a') + "tail"));
    CHECK(m.matches(std::string(280, 'b') + "pre-suffix"));
    CHECK(m.matches(std::string(280, 'C') + "midmarker" + std::string(40, 'D')));
    CHECK(m.matches(long_word));
}

TEST_CASE("FilterMatcher: clear, recompile, and move semantics preserve state integrity", "[filter_matcher]") {
    FilterMatcher m;
    m.add_exact("alpha");
    m.add_prefix("pre-");
    m.add_substring("sub");
    m.add_word("tok");
#if EIDOS_HAS_RE2
    std::string err;
    REQUIRE(m.add_regex("^id-[0-9]+$", &err));
#endif
    m.compile();

    REQUIRE_FALSE(m.empty());
    REQUIRE(m.matches("alpha"));
    REQUIRE(m.matches("pre-1"));
    REQUIRE(m.matches("xsuby"));
    REQUIRE(m.matches("a tok b"));
#if EIDOS_HAS_RE2
    REQUIRE(m.has_regexes());
    REQUIRE(m.matches("id-42"));
#endif

    // Adding a pattern after compile() takes effect after re-compiling
    m.add_exact("beta");
    m.compile();
    REQUIRE(m.matches("beta"));
    REQUIRE(m.matches("alpha"));

    // Move constructor transfers all state
    FilterMatcher moved(std::move(m));
    REQUIRE(moved.matches("alpha"));
    REQUIRE(moved.matches("beta"));
    REQUIRE(moved.matches("pre-2"));
    REQUIRE(moved.matches("xsuby"));
    REQUIRE(moved.matches("tok"));
#if EIDOS_HAS_RE2
    REQUIRE(moved.has_regexes());
    REQUIRE(moved.matches("id-99"));
#endif

    // Move assignment transfers state
    FilterMatcher assigned;
    assigned = std::move(moved);
    REQUIRE(assigned.matches("beta"));
    REQUIRE(assigned.matches("pre-3"));

    // clear() resets all matchers including regexes
    assigned.clear();
    CHECK(assigned.empty());
    CHECK_FALSE(assigned.has_regexes());
    CHECK_FALSE(assigned.matches("alpha"));
    CHECK_FALSE(assigned.matches("beta"));
    CHECK_FALSE(assigned.matches("pre-3"));
    CHECK_FALSE(assigned.matches("xsuby"));
    CHECK_FALSE(assigned.matches("tok"));
#if EIDOS_HAS_RE2
    CHECK_FALSE(assigned.matches("id-99"));
#endif

    // Matcher remains reusable after clear()
    assigned.add_exact("gamma");
    assigned.compile();
    CHECK_FALSE(assigned.empty());
    CHECK(assigned.matches("GAMMA"));
    CHECK_FALSE(assigned.matches("alpha"));
}
