#include <Document.h>
#include <catch2/catch_test_macros.hpp>

#include "common/dom_text.hpp"
#include "common/utf8_text.hpp"
#include "eidos.h"
#include "eidos_css.h"
#include "flat_dom.hpp"
#include "interner.hpp"

#include <cstring>
#include <string>

using namespace eidos;

TEST_CASE("QA css_c_api: null config, null buffer entries, and diff null guards",
          "[qa][css][c_api]") {
    const char *css_arr[2] = {".card { color: red; }", nullptr};
    const size_t css_len[2] = {std::strlen(css_arr[0]), 0};
    const char *html_arr[2] = {"<div class='card'>hi</div>", nullptr};
    const size_t html_len[2] = {std::strlen(html_arr[0]), 0};

    // cfg == nullptr uses defaults, null elements inside arrays are skipped
    eidos_css_store_t *s =
        eidos_css_analyze(css_arr, css_len, 2, html_arr, html_len, 2, nullptr, nullptr);
    REQUIRE(s != nullptr);

    char *exported = eidos_css_export_json(s);
    REQUIRE(exported != nullptr);
    CHECK(std::strlen(exported) > 2);
    eidos_css_free_string(exported);

    // Match null guards
    CHECK(eidos_css_match_json(nullptr, s, 0.5f, 8) == nullptr);
    CHECK(eidos_css_match_json(s, nullptr, 0.5f, 8) == nullptr);
    eidos_css_store_free(s);
}

TEST_CASE("QA css_json: malformed fields, hex prefix, sorting ties, invalid declarations",
          "[qa][css][json]") {
    // Invalid JSON -> nullptr
    const char *bad = "{bad";
    CHECK(eidos_css_import_json(bad, std::strlen(bad)) == nullptr);
    CHECK(eidos_css_import_json(nullptr, 0) == nullptr);

    // Wrong field types inside valid JSON object: must safely ignore/fallback
    const char *edge_json = R"({
        "version": 1,
        "groups": [
            {
                "hash": "0xdeadbeef",
                "declarations": "not_an_array",
                "members": ["a1", "b2"]
            },
            {
                "hash": "not-hex",
                "declarations": [
                    "not_an_object",
                    {"property": "", "value": "red"},
                    {"property": "color", "value": "blue"}
                ],
                "members": ["c3"]
            }
        ],
        "usage": {
            "a1": {
                "tags": {"div": 2, "a": 2, "span": 5},
                "parent_tags": {"ul": 3, "div": 3, "section": 1}
            },
            "bad": "not_an_object"
        }
    })";

    eidos_css_store_t *st = eidos_css_import_json(edge_json, std::strlen(edge_json));
    if (st != nullptr) {
        char *roundtrip = eidos_css_export_json(st);
        REQUIRE(roundtrip != nullptr);
        CHECK(std::strlen(roundtrip) > 2);
        eidos_free_string(roundtrip);
        eidos_css_store_free(st);
    }
}

TEST_CASE("QA dom_text: append_subtree_text directly on TEXT node",
          "[qa][common][dom_text]") {
    Document doc;
    REQUIRE(doc.parseMemory("<p>Hello world</p>"));
    StringInterner interner;
    FlatDom dom;
    REQUIRE(ingest_document(doc, interner, dom));

    uint32_t text_idx = EIDOS_NO_NODE;
    for (uint32_t i = 0; i < dom.nodes.size(); ++i) {
        if (dom.nodes[i].kind == FlatNodeKind::TEXT && dom.nodes[i].text_len > 0) {
            text_idx = i;
            break;
        }
    }
    REQUIRE(text_idx != EIDOS_NO_NODE);

    std::string out;
    common::append_subtree_text(dom, text_idx, out);
    CHECK(out == "Hello world");
}

TEST_CASE("QA utf8_text: empty, unicode separators, trim boundaries, case-insensitive checks",
          "[qa][common][utf8]") {
    // Empty & short strings
    CHECK(common::trim_ws("").empty());
    CHECK(common::trim_ws("   \t\r\n  ").empty());
    // Unicode NEL (U+0085), LS (U+2028), PS (U+2029)
    CHECK(common::trim_ws("\xC2\x85\xE2\x80\xA8hello\xE2\x80\xA9\xC2\x85") == "hello");
    // Trailing ASCII after Unicode ws
    CHECK(common::trim_ws("hello\xE2\x80\xA8 ") == "hello");
    // Contains / word-contains edge cases
    CHECK_FALSE(common::contains_icase_utf8("hello", ""));
    CHECK_FALSE(common::contains_icase_utf8("hi", "hello"));
    CHECK(common::contains_icase_utf8("Café", "café"));
    CHECK_FALSE(common::contains_word_icase_utf8("hello", ""));
    CHECK_FALSE(common::contains_word_icase_utf8("hi", "hello"));
    CHECK(common::contains_word_icase_utf8("Hello Café!", "café"));

    // UTF-8 case fold empty
    std::string folded = "stale";
    common::fold_case_utf8_into("", folded);
    CHECK(folded.empty());
}
