#include <catch2/catch_test_macros.hpp>

#if EIDOS_HAS_CSS_SIGNATURES

#include "css/css_internal.hpp"
#include "css/css_parser.hpp"
#include "css/css_value_norm.hpp"
#include "eidos_lxq.hpp"

#include <string>
#include <unordered_map>
#include <vector>

using namespace eidos::css;
using namespace eidos::css::detail;

TEST_CASE("CSS value norm: quotes, calc(), hex colors, and zero units", "[css][norm]") {
    // Empty / whitespace-only
    CHECK(normalize_css_value("") == "");
    CHECK(normalize_css_value("   \t\n  ") == "");

    // Single quotes normalized to double quotes with proper escaping
    CHECK(normalize_css_value("content: 'it\\'s \"ok\"'") == "content: \"it's \\\"ok\\\"\"");
    CHECK(normalize_css_value("  font-family:  'Open Sans' ,  sans-serif  ") ==
          "font-family: \"Open Sans\" , sans-serif");
    // Escaped quote inside double quotes preserved
    CHECK(normalize_css_value("\"a\\\"b\"") == "\"a\\\"b\"");

    // calc() preserves zero units including nested parens
    CHECK(normalize_css_value("calc(0px + 10px)") == "calc(0px + 10px)");
    CHECK(normalize_css_value("calc((0px + 5px) * 2) 0px") == "calc((0px + 5px) * 2) 0");

    // Standalone zero lengths normalized outside calc()
    CHECK(normalize_css_value("0.00px 0em 0% 0rem 0vw") == "0 0 0 0 0");
    // Non-zero fractional and leading-zero numbers are not stripped
    CHECK(normalize_css_value("0.5px 01px") == "0.5px 01px");

    // Hex colors expanded and lowercased
    CHECK(normalize_css_value("#AbC") == "#aabbcc");
    CHECK(normalize_css_value("#f0a8") == "#ff00aa88");
    CHECK(normalize_css_value("#ABCDEF") == "#abcdef");
    // Invalid hex lengths or trailing ident chars left unchanged
    CHECK(normalize_css_value("#12 #12345 #abc-x") == "#12 #12345 #abc-x");
}

TEST_CASE("CSS value norm: strip_redundant_vendor_prefixes handles scoped and single-item lists", "[css][norm]") {
    // Single declaration is untouched
    {
        std::vector<CssDeclaration> decls = {{"-webkit-transform", "none", false}};
        strip_redundant_vendor_prefixes(decls);
        REQUIRE(decls.size() == 1);
        CHECK(decls[0].property == "-webkit-transform");
    }

    // Scoped redundant prefix stripped when scoped unprefixed exists; orphan prefix kept
    {
        std::vector<CssDeclaration> decls = {
            {"@media screen|-webkit-transform", "scale(1)", false},
            {"@media screen|transform", "scale(1)", false},
            {"@media screen|-moz-user-select", "none", false},
            {"-o-transition", "all 1s", false},
            {"transition", "all 1s", false},
        };
        strip_redundant_vendor_prefixes(decls);
        REQUIRE(decls.size() == 3);
        CHECK(decls[0].property == "@media screen|transform");
        CHECK(decls[1].property == "@media screen|-moz-user-select");
        CHECK(decls[2].property == "transition");
    }
}

TEST_CASE("CSS parser: empty inputs, batch preservation, cascade !important, and invalid Document", "[css][parser]") {
    // Empty stylesheet returns true and leaves map empty
    std::unordered_map<std::string, std::vector<CssDeclaration>> cls_map;
    CHECK(parse_stylesheet_classes("", cls_map));
    CHECK(cls_map.empty());

    // Empty inline style returns true and clears output
    std::vector<CssDeclaration> decls = {{"color", "red", false}};
    CHECK(parse_inline_declarations("", decls));
    CHECK(decls.empty());

    // Empty batch produces empty output
    std::vector<std::vector<CssDeclaration>> batch_out;
    parse_inline_declarations_batch({}, batch_out);
    CHECK(batch_out.empty());

    // Batch with empty/valid/invalid entries preserves 1:1 length
    std::vector<InlineStyleNode> nodes = {
        {"div", "body", 1, ""},
        {"span", "div", 2, "color: #FFF !important; color: #000; margin: 0px;"},
        {"p", "div", 2, "color: red; color: blue !important;"},
    };
    parse_inline_declarations_batch(nodes, batch_out);
    REQUIRE(batch_out.size() == 3);
    CHECK(batch_out[0].empty());
    REQUIRE(batch_out[1].size() == 2);
    CHECK(batch_out[1][0].property == "color");
    CHECK(batch_out[1][0].value == "#ffffff");
    CHECK(batch_out[1][0].important == true);
    CHECK(batch_out[1][1].property == "margin");
    CHECK(batch_out[1][1].value == "0");
    REQUIRE(batch_out[2].size() == 1);
    CHECK(batch_out[2][0].property == "color");
    CHECK(batch_out[2][0].value == "blue");
    CHECK(batch_out[2][0].important == true);

    // Invalid (unparsed) Document safely produces no CSS sources
    Document invalid_doc;
    std::vector<std::string> style_blocks;
    std::vector<std::string> hrefs;
    std::vector<InlineStyleNode> inline_styles;
    extract_doc_css_sources(invalid_doc, true, style_blocks, hrefs, inline_styles);
    CHECK(style_blocks.empty());
    CHECK(hrefs.empty());
    CHECK(inline_styles.empty());

    // Multi-token rel attribute (case-insensitive) is recognized as stylesheet
    Document doc;
    REQUIRE(doc.parseMemory(
        "<html><head>"
        "<link REL=\"  Preload  STYLESHEET \" href=\"app.css\">"
        "<link rel=\"icon\" href=\"favicon.ico\">"
        "<style>.a { color: #000; }</style>"
        "</head><body><div style=\"display:block\"></div></body></html>"));
    extract_doc_css_sources(doc, true, style_blocks, hrefs, inline_styles);
    REQUIRE(hrefs.size() == 1);
    CHECK(hrefs[0] == "app.css");
    REQUIRE(style_blocks.size() == 1);
    REQUIRE(inline_styles.size() == 1);
}

TEST_CASE("CSS rule walker: complex pseudo-element selectors and nested at-rules", "[css][walker]") {
    const std::string css = R"CSS(
        @media (min-width: 600px) {
            .card:hover::before { content: "x"; color: #ABC; }
        }
        div > .badge[data-label="a, b \\\"c\\\""]:is(.hot)::after { content: "!"; }
        .empty-rule { }
    )CSS";
    std::unordered_map<std::string, std::vector<CssDeclaration>> cls_map;
    REQUIRE(parse_stylesheet_classes(css, cls_map));
    REQUIRE(cls_map.count("card") == 1);
    canonicalize_declarations(cls_map["card"]);
    bool saw_scoped = false;
    for (const auto &d : cls_map["card"]) {
        if (d.property.find(":hover") != std::string::npos &&
            d.property.find("::before") != std::string::npos &&
            d.property.find("color") != std::string::npos) {
            saw_scoped = true;
            CHECK(d.value == "#aabbcc");
        }
    }
    CHECK(saw_scoped);
    CHECK(cls_map.count("empty-rule") == 0);
}

#endif // EIDOS_HAS_CSS_SIGNATURES
