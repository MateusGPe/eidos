#include <catch2/catch_test_macros.hpp>

#include "common/html_tags.hpp"

using namespace eidos::common;

// Verify compile-time constexpr evaluation of all predicates.
static_assert(is_ignored_tag("script"));
static_assert(!is_ignored_tag("div"));
static_assert(is_void_tag("img"));
static_assert(!is_void_tag("div"));
static_assert(is_pruned_subtree_tag("svg"));
static_assert(is_pruned_subtree_tag("script"));
static_assert(!is_pruned_subtree_tag("p"));
static_assert(is_heading_tag("h1"));
static_assert(!is_heading_tag("p"));
static_assert(!is_heading_tag("h10"));
static_assert(is_leaf_or_heading_tag("span"));
static_assert(!is_leaf_or_heading_tag("div"));
static_assert(is_nav_chrome_tag("aside"));
static_assert(!is_nav_chrome_tag("svg"));
static_assert(is_page_chrome_tag("svg"));
static_assert(!is_page_chrome_tag("aside"));
static_assert(is_table_section_tag("tbody"));
static_assert(!is_table_section_tag("table"));
static_assert(is_media_or_link_tag("picture"));
static_assert(!is_media_or_link_tag("span"));
static_assert(is_stm_high_weight_tag("price"));
static_assert(!is_stm_high_weight_tag("div"));
static_assert(is_stm_low_weight_tag("div"));
static_assert(!is_stm_low_weight_tag("p"));

TEST_CASE("html_tags predicates match expected tag sets", "[common][html_tags]") {
    SECTION("is_ignored_tag") {
        for (std::string_view t : {"script", "style", "noscript", "template"}) {
            CHECK(is_ignored_tag(t));
        }
        for (std::string_view t : {"", "div", "svg", "SCRIPT", "head"}) {
            CHECK_FALSE(is_ignored_tag(t));
        }
    }

    SECTION("is_void_tag") {
        for (std::string_view t : {"area", "base", "br", "col", "embed", "hr", "img",
                                   "input", "link", "meta", "param", "source", "track", "wbr"}) {
            CHECK(is_void_tag(t));
        }
        for (std::string_view t : {"", "div", "span", "p", "IMG", "script"}) {
            CHECK_FALSE(is_void_tag(t));
        }
    }

    SECTION("is_pruned_subtree_tag") {
        for (std::string_view t : {"script", "style", "noscript", "template",
                                   "svg", "head", "meta", "link", "iframe", "path"}) {
            CHECK(is_pruned_subtree_tag(t));
        }
        for (std::string_view t : {"", "div", "body", "nav", "SVG", "img"}) {
            CHECK_FALSE(is_pruned_subtree_tag(t));
        }
    }

    SECTION("is_heading_tag") {
        for (std::string_view t : {"h1", "h2", "h3", "h4", "h5", "h6"}) {
            CHECK(is_heading_tag(t));
        }
        for (std::string_view t : {"", "h", "h0", "h7", "h10", "h2o", "h1a", "p", "H1", "header"}) {
            CHECK_FALSE(is_heading_tag(t));
        }
    }

    SECTION("is_leaf_or_heading_tag") {
        for (std::string_view t : {"h1", "h2", "h3", "h4", "h5", "h6",
                                   "span", "p", "a", "em", "strong", "time"}) {
            CHECK(is_leaf_or_heading_tag(t));
        }
        for (std::string_view t : {"", "div", "ul", "li", "img", "SPAN"}) {
            CHECK_FALSE(is_leaf_or_heading_tag(t));
        }
    }

    SECTION("is_nav_chrome_tag and is_page_chrome_tag") {
        for (std::string_view t : {"nav", "header", "footer", "aside", "head"}) {
            CHECK(is_nav_chrome_tag(t));
        }
        CHECK_FALSE(is_nav_chrome_tag("svg"));
        CHECK_FALSE(is_nav_chrome_tag(""));

        for (std::string_view t : {"head", "nav", "footer", "header", "svg"}) {
            CHECK(is_page_chrome_tag(t));
        }
        CHECK_FALSE(is_page_chrome_tag("aside"));
        CHECK_FALSE(is_page_chrome_tag(""));
    }

    SECTION("is_table_section_tag") {
        for (std::string_view t : {"tbody", "thead", "tfoot"}) {
            CHECK(is_table_section_tag(t));
        }
        for (std::string_view t : {"", "table", "tr", "td", "TBODY"}) {
            CHECK_FALSE(is_table_section_tag(t));
        }
    }

    SECTION("is_media_or_link_tag") {
        for (std::string_view t : {"a", "img", "picture", "video"}) {
            CHECK(is_media_or_link_tag(t));
        }
        for (std::string_view t : {"", "audio", "source", "div", "A"}) {
            CHECK_FALSE(is_media_or_link_tag(t));
        }
    }

    SECTION("STM weight-tier tags") {
        for (std::string_view t : {"h1", "h2", "h3", "h4", "h5", "h6",
                                   "a", "img", "time", "data", "price", "strong", "em"}) {
            CHECK(is_stm_high_weight_tag(t));
            CHECK_FALSE(is_stm_low_weight_tag(t));
        }
        for (std::string_view t : {"div", "span"}) {
            CHECK(is_stm_low_weight_tag(t));
            CHECK_FALSE(is_stm_high_weight_tag(t));
        }
        CHECK_FALSE(is_stm_high_weight_tag(""));
        CHECK_FALSE(is_stm_low_weight_tag(""));
        CHECK_FALSE(is_stm_high_weight_tag("p"));
        CHECK_FALSE(is_stm_low_weight_tag("p"));
    }
}
