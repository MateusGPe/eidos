#include <catch2/catch_test_macros.hpp>

#include "common/utf8_text.hpp"
#include "interner.hpp"

#include <string>

using namespace eidos;
using namespace eidos::common;

TEST_CASE("utf8_text: is_ascii_only detects ASCII vs UTF-8", "[utf8_text]") {
    REQUIRE(is_ascii_only(""));
    REQUIRE(is_ascii_only("hello world 123!"));
    REQUIRE_FALSE(is_ascii_only("caf\xC3\xA9"));
    REQUIRE_FALSE(is_ascii_only("\xC2\xA0")); // NBSP
}

TEST_CASE("utf8_text: trim_ws trims ASCII and Unicode whitespace", "[utf8_text]") {
    REQUIRE(trim_ws("  \t\nhello\r\n ") == "hello");
    REQUIRE(trim_ws("") == "");
    REQUIRE(trim_ws("   \t ") == "");

#if EIDOS_HAS_UTF8PROC
    // Leading/trailing NBSP (U+00A0 = \xC2\xA0) and EM SPACE (U+2003 = \xE2\x80\x83)
    REQUIRE(trim_ws("\xC2\xA0\xE2\x80\x83" "price 10" "\xC2\xA0 ") == "price 10");
    REQUIRE(trim_ws("\xC2\xA0\xE2\x80\x83") == "");
#endif
}

TEST_CASE("utf8_text: normalize_nfc and fold_case_utf8", "[utf8_text]") {
    REQUIRE(normalize_nfc("hello") == "hello");
    REQUIRE(fold_case_utf8("Hello WORLD 123") == "hello world 123");

#if EIDOS_HAS_UTF8PROC
    // NFD "e\u0301" -> NFC "\xC3\xA9" ('é')
    const std::string nfd = "caf" "e\xCC\x81";
    const std::string nfc = "caf\xC3\xA9";
    REQUIRE(normalize_nfc(nfd) == nfc);
    REQUIRE(fold_case_utf8("CAF\xC3\x89") == nfc);
    REQUIRE(fold_case_utf8(nfd) == nfc);
    // German Eszett folds to "ss" under Unicode casefold
    REQUIRE(fold_case_utf8("STRA\xC3\x9F" "E") == "strasse");
#endif
}

TEST_CASE("utf8_text: contains_icase_utf8 and contains_word_icase_utf8", "[utf8_text]") {
    REQUIRE(contains_icase_utf8("Add to Cart Now", "cart"));
    REQUIRE(contains_word_icase_utf8("Add to Cart Now", "cart"));
    REQUIRE_FALSE(contains_word_icase_utf8("cartoon", "cart"));

#if EIDOS_HAS_UTF8PROC
    REQUIRE(contains_icase_utf8("PRE\xC3\x87O R$ 10", "pre\xC3\xA7o"));
    REQUIRE(contains_word_icase_utf8("Ver Pre\xC3\xA7o!", "pre\xC3\xA7o"));
    REQUIRE_FALSE(contains_word_icase_utf8("pre\xC3\xA7os", "pre\xC3\xA7o"));
#endif
}

TEST_CASE("StringInterner: intern_lower_utf8 folds ASCII and UTF-8 deterministically", "[utf8_text][interner]") {
    StringInterner in;
    const uint32_t id1 = in.intern_lower_utf8("HelloWorld");
    const uint32_t id2 = in.intern_lower_utf8("helloworld");
    REQUIRE(id1 == id2);
    REQUIRE(in.resolve(id1) == "helloworld");

#if EIDOS_HAS_UTF8PROC
    const uint32_t u1 = in.intern_lower_utf8("\xC3\x89" "A"); // 'ÉA'
    const uint32_t u2 = in.intern_lower_utf8("\xC3\xA9" "a"); // 'éa'
    REQUIRE(u1 == u2);
    REQUIRE(in.resolve(u1) == "\xC3\xA9" "a");
#endif
}

TEST_CASE("utf8_text: edge cases for empty, invalid UTF-8, and boundary matching", "[utf8_text]") {
    REQUIRE(normalize_nfc("") == "");
    REQUIRE(fold_case_utf8("") == "");
    REQUIRE_FALSE(contains_icase_utf8("abc", ""));
    REQUIRE_FALSE(contains_icase_utf8("", "abc"));
    REQUIRE_FALSE(contains_word_icase_utf8("abc", ""));
    REQUIRE_FALSE(contains_word_icase_utf8("", "abc"));
    REQUIRE(contains_word_icase_utf8("cart", "cart"));
    REQUIRE(contains_word_icase_utf8("a-cart-b", "cart"));
    REQUIRE(contains_word_icase_utf8("my_cart", "cart"));
    REQUIRE_FALSE(contains_word_icase_utf8("mycart", "cart"));
    REQUIRE_FALSE(contains_word_icase_utf8("cartitem", "cart"));

    REQUIRE_FALSE(contains_icase_utf8("hello", "world"));
    REQUIRE_FALSE(contains_word_icase_utf8("hello", "world"));
#if EIDOS_HAS_UTF8PROC
    // Alternating Unicode + ASCII whitespace and line/paragraph separators (U+2028)
    REQUIRE(trim_ws("\xC2\xA0 \xE2\x80\xA8" "ok" " \xC2\xA0") == "ok");
    // Unicode word boundary checks with non-ASCII prefix/suffix characters
    REQUIRE_FALSE(contains_word_icase_utf8("\xC3\xA9" "cart", "cart"));
    REQUIRE_FALSE(contains_word_icase_utf8("cart\xC3\xA9", "cart"));
    REQUIRE(contains_word_icase_utf8("\xC3\xA9 cart \xE2\x80\x94", "cart"));
#endif
    // Invalid UTF-8 sequences must not crash or hang
    const std::string bad_utf8 = "\xFF\xFE\x80\xC3\x28";
    REQUIRE_FALSE(is_ascii_only(bad_utf8));
    (void)trim_ws(bad_utf8);
    (void)normalize_nfc(bad_utf8);
    (void)fold_case_utf8(bad_utf8);
    REQUIRE_FALSE(contains_icase_utf8(bad_utf8, "abc"));
}
