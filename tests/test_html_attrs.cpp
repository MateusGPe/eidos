#include <catch2/catch_test_macros.hpp>

#include "common/html_attrs.hpp"
#include "common/portability.hpp"

using namespace eidos::common;

// Verify compile-time constexpr evaluation of all predicates.
static_assert(is_semantic_attr_name("id"));
static_assert(is_semantic_attr_name("data-testid"));
static_assert(!is_semantic_attr_name("class"));
static_assert(!is_semantic_attr_name(""));

static_assert(is_stm_weight_attr("href"));
static_assert(is_stm_weight_attr("datetime"));
static_assert(!is_stm_weight_attr("id"));

static_assert(is_url_attr("srcset"));
static_assert(is_url_attr("action"));
static_assert(!is_url_attr("itemprop"));

static_assert(is_distill_kept_attr("alt", "photo"));
static_assert(is_distill_kept_attr("data-price", "19.99"));
static_assert(!is_distill_kept_attr("id", ""));
static_assert(!is_distill_kept_attr("style", "color:red"));

static_assert(is_ascii_blank(""));
static_assert(is_ascii_blank(" \t\n\r\f\v"));
static_assert(!is_ascii_blank(" a "));

TEST_CASE("html_attrs predicates match expected attribute sets", "[common][html_attrs]") {
    SECTION("is_semantic_attr_name") {
        for (std::string_view a : {"id", "href", "src", "itemprop", "data-testid",
                                   "aria-label", "role", "name", "datetime", "content"}) {
            CHECK(is_semantic_attr_name(a));
        }
        for (std::string_view a : {"", "class", "style", "alt", "title", "ID", "HREF", "data-id"}) {
            CHECK_FALSE(is_semantic_attr_name(a));
        }
    }

    SECTION("is_stm_weight_attr") {
        for (std::string_view a : {"href", "src", "itemprop", "datetime"}) {
            CHECK(is_stm_weight_attr(a));
        }
        for (std::string_view a : {"", "id", "role", "name", "data-testid", "HREF"}) {
            CHECK_FALSE(is_stm_weight_attr(a));
        }
    }

    SECTION("is_url_attr") {
        for (std::string_view a : {"href", "src", "srcset", "action"}) {
            CHECK(is_url_attr(a));
        }
        for (std::string_view a : {"", "id", "itemprop", "alt", "HREF"}) {
            CHECK_FALSE(is_url_attr(a));
        }
    }

    SECTION("is_distill_kept_attr") {
        for (std::string_view a : {"id", "href", "src", "alt", "title", "datetime",
                                   "name", "role", "aria-label", "itemprop", "data-id", "data-src"}) {
            CHECK(is_distill_kept_attr(a, "v"));
            CHECK_FALSE(is_distill_kept_attr(a, ""));
        }
        CHECK(is_distill_kept_attr("data-x", std::string(64, 'a')));
        CHECK_FALSE(is_distill_kept_attr("data-x", std::string(65, 'a')));
        CHECK_FALSE(is_distill_kept_attr("class", "card"));
        CHECK_FALSE(is_distill_kept_attr("style", "display:none"));
    }

    SECTION("is_ascii_blank") {
        CHECK(is_ascii_blank(""));
        CHECK(is_ascii_blank("   "));
        CHECK(is_ascii_blank(" \t\n\r\f\v "));
        CHECK_FALSE(is_ascii_blank("x"));
        CHECK_FALSE(is_ascii_blank("  x  "));
        CHECK_FALSE(is_ascii_blank("\xC2\xA0")); // non-ASCII NBSP
    }
}
