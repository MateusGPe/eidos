#include <catch2/catch_test_macros.hpp>

#include "context/runtime_context.hpp"
#include "induction/slot_naming.hpp"
#include "model.hpp"

#include <string>
#include <unordered_set>

TEST_CASE("Induction coverage: slot_naming trim, sanitize, collisions & UTF-8 folding",
          "[induction][slot_naming][coverage]") {
    using namespace eidos::induction;
    const auto &ctx = eidos::RuntimeContext::default_snapshot();

    // trim_ascii leading, trailing, blank, empty
    CHECK(trim_ascii("") == "");
    CHECK(trim_ascii("   \t\r\n  ") == "");
    CHECK(trim_ascii("  hello  \t\n") == "hello");
    CHECK(trim_ascii("nowhitespace") == "nowhitespace");

    // sanitize_identifier edge cases
    CHECK(sanitize_identifier("") == "slot");
    CHECK(sanitize_identifier("!!!___---") == "slot");
    CHECK(sanitize_identifier("123Price") == "s_123price");
    CHECK(sanitize_identifier("0_index__name___") == "s_0_index_name");
    CHECK(sanitize_identifier("MyCard--Title__Main") == "mycard_title_main");

    // allocate_unique_name collision resolution (base, base_2, base_3)
    std::unordered_set<std::string> used;
    CHECK(allocate_unique_name("Price", used) == "price");
    CHECK(allocate_unique_name("price", used) == "price_2");
    CHECK(allocate_unique_name("PRICE!", used) == "price_3");
    CHECK(allocate_unique_name("???", used) == "slot");
    CHECK(allocate_unique_name("###", used) == "slot_2");

    // semantic_base_name with non-ASCII class (hits fold_case_utf8 path line 26)
    eidos::SchemaNode utf8_node;
    utf8_node.tag_name = "span";
    utf8_node.static_classes.push_back("pre\xC3\xA7o");
    CHECK(semantic_base_name(utf8_node, nullptr, eidos::SlotType::TEXT, ctx) == "pre_o");

    // semantic_base_name repeating node falling back to parent semantic class
    eidos::SchemaNode parent;
    parent.tag_name = "div";
    parent.static_classes.push_back("feature-list");
    eidos::SchemaNode child;
    child.tag_name = "span";
    child.is_repeating = true;
    child.static_classes.push_back("flex"); // generic, skipped
    CHECK(semantic_base_name(child, &parent, eidos::SlotType::TEXT, ctx) == "feature_list");

    // semantic_base_name skipping class="img" on <a>
    eidos::SchemaNode anchor;
    anchor.tag_name = "a";
    anchor.static_classes.push_back("img");
    CHECK(semantic_base_name(anchor, nullptr, eidos::SlotType::URL, ctx) != "img");

    // semantic_base_name falling back to tag_name when not span/div and no mapped tag/type
    eidos::RuntimeContext empty_ctx;
    REQUIRE(empty_ctx.set_map_entry("type_slot_names", "text", "custom_txt"));
    eidos::SchemaNode div_node;
    div_node.tag_name = "div";
    CHECK(semantic_base_name(div_node, nullptr, eidos::SlotType::TEXT, *empty_ctx.snapshot()) == "custom_txt");
}
