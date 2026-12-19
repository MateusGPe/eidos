#include <catch2/catch_test_macros.hpp>

#include "common/c_str_utils.hpp"
#include "common/html_attrs.hpp"
#include "common/html_overlay.hpp"
#include "common/json_escape.hpp"
#include "common/portability.hpp"
#include "common/utf8_text.hpp"
#include "context/runtime_context.hpp"
#include "eidos.h"
#include "eval/inspector.hpp"
#include "model.hpp"
#include "rules/schema_exporter.hpp"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

TEST_CASE("Common coverage: json_escape via schema_exporter inside libeidos",
          "[common][json_escape][coverage]") {
    eidos::CompiledModel model;
    eidos::SlotMetrics slot;
    slot.name = std::string("quote\"backslash\\back\bform\fnew\nret\rtab\tctrl\x01\x1f");
    model.slots.push_back(slot);

    const std::string saved =
        eidos::rules::export_model_schema(model, eidos::rules::SchemaExportFormat::JSON_SCHEMA);
    CHECK(saved.find("\\\"") != std::string::npos);
    CHECK(saved.find("\\\\") != std::string::npos);
    CHECK(saved.find("\\b") != std::string::npos);
    CHECK(saved.find("\\f") != std::string::npos);
    CHECK(saved.find("\\n") != std::string::npos);
    CHECK(saved.find("\\r") != std::string::npos);
    CHECK(saved.find("\\t") != std::string::npos);
    CHECK(saved.find("\\u0001") != std::string::npos);
    CHECK(saved.find("\\u001f") != std::string::npos);
}

TEST_CASE("Common coverage: html_overlay escaping via eidos_inspect_candidates_html",
          "[common][html_overlay][coverage]") {
    const std::string html =
        "<html><body><div class=\"list\">"
        "<div class=\"item\"><h2 class=\"title\">A &amp; B &lt;tag&gt; \"quoted\"</h2><span class=\"price\">$10</span></div>"
        "<div class=\"item\"><h2 class=\"title\">C &amp; D &lt;tag&gt; \"quoted\"</h2><span class=\"price\">$20</span></div>"
        "<div class=\"item\"><h2 class=\"title\">E &amp; F &lt;tag&gt; \"quoted\"</h2><span class=\"price\">$30</span></div>"
        "</div></body></html>";
    eidos_distill_config_t dcfg = eidos_default_distill_config();
    dcfg.format = EIDOS_DISTILL_OVERLAY_HTML;
    char *overlay = eidos_distill_html(html.c_str(), html.size(), &dcfg);
    REQUIRE(overlay != nullptr);
    const std::string out(overlay);
    eidos_free_string(overlay);
    CHECK(out.find("<!DOCTYPE html>") != std::string::npos);
    CHECK(out.find("&amp;") != std::string::npos);
    CHECK(out.find("&lt;") != std::string::npos);
    CHECK(out.find("&gt;") != std::string::npos);
    CHECK(out.find("&quot;") != std::string::npos);
    CHECK(out.find("</body></html>") != std::string::npos);
}

TEST_CASE("Common coverage: html_attrs all semantic/url/distill predicates",
          "[common][html_attrs][coverage]") {
    using namespace eidos::common;

    CHECK(is_semantic_attr_name("id"));
    CHECK(is_semantic_attr_name("src"));
    CHECK(is_semantic_attr_name("href"));
    CHECK(is_semantic_attr_name("role"));
    CHECK(is_semantic_attr_name("name"));
    CHECK(is_semantic_attr_name("content"));
    CHECK(is_semantic_attr_name("itemprop"));
    CHECK(is_semantic_attr_name("datetime"));
    CHECK(is_semantic_attr_name("aria-label"));
    CHECK(is_semantic_attr_name("data-testid"));
    CHECK_FALSE(is_semantic_attr_name("class"));
    CHECK_FALSE(is_semantic_attr_name("unknown-attr-name"));

    CHECK(is_stm_weight_attr("src"));
    CHECK(is_stm_weight_attr("href"));
    CHECK(is_stm_weight_attr("itemprop"));
    CHECK(is_stm_weight_attr("datetime"));
    CHECK_FALSE(is_stm_weight_attr("title"));

    CHECK(is_url_attr("src"));
    CHECK(is_url_attr("href"));
    CHECK(is_url_attr("srcset"));
    CHECK(is_url_attr("action"));
    CHECK_FALSE(is_url_attr("alt"));

    CHECK_FALSE(is_distill_kept_attr("id", ""));
    CHECK(is_distill_kept_attr("data-sku", "12345"));
    CHECK_FALSE(is_distill_kept_attr("data-big", std::string(65, 'x')));
    CHECK(is_distill_kept_attr("id", "main"));
    CHECK(is_distill_kept_attr("src", "a.png"));
    CHECK(is_distill_kept_attr("alt", "img"));
    CHECK(is_distill_kept_attr("href", "/x"));
    CHECK(is_distill_kept_attr("name", "q"));
    CHECK(is_distill_kept_attr("role", "main"));
    CHECK(is_distill_kept_attr("title", "tip"));
    CHECK(is_distill_kept_attr("datetime", "2026-01-01"));
    CHECK(is_distill_kept_attr("itemprop", "price"));
    CHECK(is_distill_kept_attr("aria-label", "close"));
    CHECK_FALSE(is_distill_kept_attr("style", "color:red"));
}

TEST_CASE("Common coverage: c_str_utils dup_cstr boundaries",
          "[common][c_str_utils][coverage]") {
    char *empty = eidos::common::dup_cstr("");
    REQUIRE(empty != nullptr);
    CHECK(std::strcmp(empty, "") == 0);
    std::free(empty);

    char *copy = eidos::common::dup_cstr("eidos-test");
    REQUIRE(copy != nullptr);
    CHECK(std::strcmp(copy, "eidos-test") == 0);
    std::free(copy);
}

TEST_CASE("Common coverage: utf8_text ASCII and non-ASCII boundaries",
          "[common][utf8][coverage]") {
    CHECK(eidos::common::is_ascii_only(""));
    CHECK(eidos::common::is_ascii_only("Hello, World! 123"));
    CHECK_FALSE(eidos::common::is_ascii_only("caf\xC3\xA9"));
    CHECK_FALSE(eidos::common::is_ascii_only(std::string_view("\xFF", 1)));

    CHECK(eidos::common::trim_ws("  \t\r\n hello \v\f ") == "hello");
    CHECK(eidos::common::trim_ws("   \t\n  ").empty());
    CHECK(eidos::common::normalize_nfc("abc") == "abc");
    CHECK(eidos::common::fold_case_utf8("ABC-123") == "abc-123");
    CHECK(eidos::common::contains_icase_utf8("Hello WORLD", "world"));
    CHECK_FALSE(eidos::common::contains_icase_utf8("Hello", "xyz"));
    CHECK(eidos::common::contains_word_icase_utf8("Add to Cart", "cart"));
    CHECK_FALSE(eidos::common::contains_word_icase_utf8("cartoon", "cart"));
}

TEST_CASE("Common coverage: portability helpers edge cases",
          "[common][portability][coverage]") {
    using namespace eidos::common;

    CHECK(ascii_tolower('A') == 'a');
    CHECK(ascii_tolower('Z') == 'z');
    CHECK(ascii_tolower('a') == 'a');
    CHECK(ascii_toupper('a') == 'A');
    CHECK(ascii_toupper('Z') == 'Z');
    CHECK(ascii_iequals("Eidos", "eIdOs"));
    CHECK_FALSE(ascii_iequals("Eidos", "Eido"));
    CHECK_FALSE(ascii_iequals("Eidos", "EidoX"));

    double v = 0.0;
    CHECK(parse_double_c("123.45", v));
    CHECK(v == 123.45);
    CHECK_FALSE(parse_double_c("", v));
    CHECK_FALSE(parse_double_c(" 12.3", v));
    CHECK_FALSE(parse_double_c("12.3abc", v));
    CHECK_FALSE(parse_double_c("NaN", v));
    CHECK_FALSE(parse_double_c("inf", v));

    std::string buf;
    append_fixed_4(buf, 3.5);
    CHECK(buf == "3.5000");

    buf.clear();
    append_double_c(buf, std::numeric_limits<double>::quiet_NaN());
    CHECK(buf == "0");
    buf.clear();
    append_double_c(buf, std::numeric_limits<double>::infinity());
    CHECK(buf == "0");
    buf.clear();
    append_double_c(buf, 42.25);
    CHECK(buf == "42.25");

    std::string contents;
    CHECK_FALSE(read_contained_regular_file("", "a.css", contents));
    CHECK_FALSE(read_contained_regular_file("/tmp", "", contents));
    CHECK_FALSE(read_contained_regular_file("/tmp", "https://example.com/a.css", contents));
    CHECK_FALSE(read_contained_regular_file("/tmp", "//example.com/a.css", contents));
    CHECK_FALSE(read_contained_regular_file("/tmp", "/etc/passwd", contents));
    CHECK_FALSE(read_contained_regular_file("/tmp", "?onlyquery", contents));
    CHECK_FALSE(read_contained_regular_file("/tmp/definitely_missing_eidos_dir_xyz", "a.css", contents));
}
