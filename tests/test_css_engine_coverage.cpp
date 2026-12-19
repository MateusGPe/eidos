#include <catch2/catch_test_macros.hpp>

#include "css/css_parser.hpp"
#include "css/css_internal.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"
#include <Document.h>

#include <string>
#include <unordered_map>
#include <vector>

TEST_CASE("CSS Engine coverage: css_parser canonicalize, inline & batch edge cases",
          "[css][parser][coverage]") {
    using namespace eidos::css;
    using namespace eidos::css::detail;

    // canonicalize_declarations empty & !important cascade & empty property/value
    std::vector<CssDeclaration> decls;
    canonicalize_declarations(decls);
    CHECK(decls.empty());

    decls.push_back({"COLOR", "red", true});
    decls.push_back({"color", "blue", false}); // must lose to earlier !important
    decls.push_back({"", "10px", false});
    decls.push_back({"margin", "   ", false});
    decls.push_back({"display", "flex", false});
    decls.push_back({"display", "grid", false}); // later wins
    canonicalize_declarations(decls);
    REQUIRE(decls.size() == 2);
    CHECK(decls[0].property == "color");
    CHECK(decls[0].value == "red");
    CHECK(decls[0].important);
    CHECK(decls[1].property == "display");
    CHECK(decls[1].value == "grid");

    // parse_stylesheet_classes empty & malformed CSS
    std::unordered_map<std::string, std::vector<CssDeclaration>> class_decls;
    CHECK(parse_stylesheet_classes("", class_decls));
    CHECK(class_decls.empty());

    CHECK(parse_stylesheet_classes("/* unclosed comment .x { color: red; }", class_decls));
    CHECK(parse_stylesheet_classes(".a { content: \"escaped \\\" quote\"; color: #fff; } .b { }", class_decls));
    CHECK(class_decls.count("a") == 1);

    // parse_inline_declarations empty, valid, malformed
    std::vector<CssDeclaration> inline_decls;
    CHECK(parse_inline_declarations("", inline_decls));
    CHECK(inline_decls.empty());
    CHECK(parse_inline_declarations("color: red !important; font-size: 14px; margin: 0px;", inline_decls));
    REQUIRE(inline_decls.size() == 3);
    CHECK(inline_decls[0].property == "color");
    CHECK(inline_decls[0].important);
    CHECK(parse_inline_declarations("color: ; ::: broken", inline_decls));

    // parse_inline_declarations_batch empty & mixed
    std::vector<InlineStyleNode> batch;
    std::vector<std::vector<CssDeclaration>> batch_out;
    parse_inline_declarations_batch(batch, batch_out);
    CHECK(batch_out.empty());

    batch.push_back({"div", "body", 1, ""});
    batch.push_back({"span", "div", 2, "color: green; display: block;"});
    parse_inline_declarations_batch(batch, batch_out);
    REQUIRE(batch_out.size() == 2);
    CHECK(batch_out[0].empty());
    CHECK(batch_out[1].size() == 2);

    // extract_doc_css_sources on invalid doc
    Document invalid_doc;
    std::vector<std::string> blocks, hrefs;
    std::vector<InlineStyleNode> inlines;
    extract_doc_css_sources(invalid_doc, true, blocks, hrefs, inlines);
    CHECK(blocks.empty());
    CHECK(hrefs.empty());
    CHECK(inlines.empty());
}

TEST_CASE("CSS Engine coverage: clustering singleton fallback & FlatDom canonicalization",
          "[css][clustering][coverage]") {
    using namespace eidos::css;

    // Build reference store with singleton minified signature (not in groups)
    CssSignatureStore ref;
    CssClassSignature ref_sig;
    ref_sig.class_name = "a1b2c3";
    ref_sig.is_random_or_minified = true;
    ref_sig.declarations = {
        {"color", "#112233", false},
        {"display", "flex", false},
        {"font-size", "16px", false},
        {"padding", "8px", false},
    };
    ref_sig.prop_hash = 0x1234567890abcdefULL;
    ref.signatures.push_back(ref_sig);

    // Also include a group with empty group_id to hit guard branch
    CssClassGroup empty_grp;
    empty_grp.group_id = "";
    empty_grp.members = {"ignored"};
    ref.groups.push_back(empty_grp);

    CssClassGroup valid_grp;
    valid_grp.group_id = "grp_card";
    valid_grp.members = {"card_v1", ""};
    ref.groups.push_back(valid_grp);

    auto gmap = build_group_class_map(ref);
    CHECK(gmap.size() == 1);
    CHECK(gmap.at("card_v1") == "grp_card");

    // Empty class map canonicalization is a no-op
    eidos::FlatDom dom;
    eidos::StringInterner interner;
    std::unordered_map<std::string, std::string> empty_map;
    canonicalize_flat_dom_classes(dom, interner, empty_map);
    CHECK(dom.class_token_ids.empty());

    // Exact prop_hash singleton match
    CssSignatureStore cur_exact;
    CssClassSignature cur_sig1 = ref_sig;
    cur_sig1.class_name = "x9y8z7";
    cur_exact.signatures.push_back(cur_sig1);

    auto match_exact = match_classes_to_groups(cur_exact, ref, 0.75f);
    CHECK(match_exact.count("x9y8z7") == 1);

    // Jaccard singleton match (different prop_hash, 3/4 overlapping properties)
    CssSignatureStore cur_jacc;
    CssClassSignature cur_sig2;
    cur_sig2.class_name = "m4n5p6";
    cur_sig2.is_random_or_minified = true;
    cur_sig2.prop_hash = 0xfedcba0987654321ULL;
    cur_sig2.declarations = {
        {"color", "#112233", false},
        {"display", "flex", false},
        {"font-size", "16px", false},
        {"padding", "8px", false},
    };
    cur_jacc.signatures.push_back(cur_sig2);

    auto match_jacc = match_classes_to_groups(cur_jacc, ref, 0.75f);
    CHECK(match_jacc.count("m4n5p6") == 1);
}
