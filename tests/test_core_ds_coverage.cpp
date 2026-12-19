#include <catch2/catch_test_macros.hpp>

#include "ahocorasick.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"
#include <Document.h>

#include <stdexcept>
#include <string>

TEST_CASE("Core DS coverage: StringInterner & FlatDom via ingest_document",
          "[core_ds][interner][flat_dom][coverage]") {
    // Build HTML with >64 unique tags/classes/attrs, uppercase names (short & >128 bytes),
    // empty attr values, and non-ASCII class tokens to force rehash and intern_lower paths
    // inside libeidos (src/flat_dom.cpp).
    std::string long_upper_attr(140, 'X');
    std::string html = "<html><body>";
    for (int i = 0; i < 80; ++i) {
        html += "<div class=\"CLS_" + std::to_string(i) + " caf\xC3\xA9_" + std::to_string(i) +
                "\" data-empty=\"\" " + "data-key-" + std::to_string(i) + "=\"val_" + std::to_string(i) +
                "\"><span>item_" + std::to_string(i) + "</span></div>";
    }
    html += "<section data-" + long_upper_attr + "=\"LONG\"><span></span></section>";
    html += "</body></html>";

    Document doc;
    REQUIRE(doc.parseMemory(html));

    eidos::StringInterner interner;
    eidos::FlatDom dom;
    REQUIRE(eidos::ingest_document(doc, interner, dom));
    CHECK(dom.nodes.size() > 160);
    CHECK(interner.size() > 80);

    // Exercise StringInterner edge cases
    CHECK(interner.intern("") == 0);
    CHECK(interner.intern_lower("") == 0);
    CHECK(interner.intern_lower_utf8("") == 0);
    CHECK(interner.find("") == 0);
    CHECK(interner.find("definitely_not_interned_token_xyz") == 0);
    CHECK(interner.resolve(0).empty());
    CHECK(interner.resolve(static_cast<uint32_t>(interner.size() + 10)).empty());

    const uint32_t short_up = interner.intern_lower("MixedCaseShort");
    CHECK(interner.resolve(short_up) == "mixedcaseshort");
    const std::string long_upper(150, 'A');
    const uint32_t long_id = interner.intern_lower(long_upper);
    CHECK(interner.resolve(long_id) == std::string(150, 'a'));

    // Empty text node & empty attr value views
    eidos::FlatNode empty_node;
    CHECK(dom.text_view(empty_node).empty());
    eidos::FlatAttr empty_attr;
    CHECK(dom.attr_value_view(empty_attr).empty());

    // clear() retaining buckets
    interner.clear();
    CHECK(interner.size() == 1);
    CHECK(interner.find("mixedcaseshort") == 0);
}

TEST_CASE("Core DS coverage: AhoCorasick edge cases & error contracts",
          "[core_ds][ahocorasick][coverage]") {
    AhoCorasick ac;
    CHECK(ac.AddPattern("") == AhoCorasick::kInvalidPattern);

    ac.Compile();
    ac.Compile(); // idempotent second call

    AhoCorasick::MatchList matches;
    CHECK_FALSE(ac.Find("hello world", matches));
    CHECK(matches.empty());
    CHECK_FALSE(ac.HasAnyPattern("hello world"));
    CHECK(ac.HasAllPatterns("hello world"));

    CHECK_THROWS_AS(ac.AddPattern("late"), std::logic_error);

    ac.Clear();
    const uint32_t id0 = ac.AddPattern("he");
    const uint32_t id1 = ac.AddPattern("she");
    const uint32_t id2 = ac.AddPattern("his");
    const uint32_t id3 = ac.AddPattern("hers");
    CHECK(ac.AddPattern("he") == id0); // duplicate returns original id
    ac.Compile();

    CHECK(ac.Find("ushers", matches));
    CHECK(matches.size() == 3); // "she", "he", "hers"
    CHECK(ac.HasAnyPattern("xxhexx"));
    CHECK_FALSE(ac.HasAnyPattern("zzzz"));
    CHECK(ac.HasAllPatterns("she his hers"));
    CHECK_FALSE(ac.HasAllPatterns("she his"));

    // > 64 patterns path in HasAllPatterns
    ac.Clear();
    std::string corpus;
    for (int i = 0; i < 70; ++i) {
        std::string p = "pat" + std::to_string(i) + "_";
        CHECK(ac.AddPattern(p) == static_cast<uint32_t>(i));
        corpus += p;
    }
    ac.Compile();
    CHECK(ac.HasAllPatterns(corpus));
    CHECK_FALSE(ac.HasAllPatterns("pat0_ pat1_"));
    (void)id1;
    (void)id2;
    (void)id3;
}
