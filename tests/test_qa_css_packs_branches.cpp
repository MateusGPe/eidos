#include <Document.h>
#include <catch2/catch_test_macros.hpp>

#include "css/class_classifier.hpp"
#include "css/css_parser.hpp"
#include "css/css_value_norm.hpp"
#include "eidos_css.h"
#include "eidos_css.hpp"
#include "induction/slot_naming.hpp"

#include <cstring>
#include <string>

using namespace eidos;

TEST_CASE("QA class_classifier: short utilities, base64/hex hashes, case transitions, and digit-alpha mix",
          "[qa][css][classifier]") {
    const auto &snap = RuntimeContext::default_snapshot();
    css_heuristics::ClassifierConfig cfg;
    cfg.min_hash_length = 6;
    cfg.max_utility_length = 4;
    cfg.detect_minified = true;
    cfg.stylesheet_looks_minified = true;

    // Very short single-char alnum utility: minified when detect_minified=true, utility when false
    auto r_short = css_heuristics::classify_class_name("a", cfg, 0, snap);
    CHECK(r_short.is_obfuscated);
    CHECK(std::string_view(r_short.reason) == "minified_short");
    css_heuristics::ClassifierConfig cfg_no_min = cfg;
    cfg_no_min.detect_minified = false;
    auto r_short_no_min = css_heuristics::classify_class_name("a", cfg_no_min, 0, snap);
    CHECK_FALSE(r_short_no_min.is_obfuscated);
    CHECK(std::string_view(r_short_no_min.reason) == "short_utility");
    auto r_sym = css_heuristics::classify_class_name("_x", cfg, 0, snap);
    CHECK(r_sym.reason != nullptr);

    // Minified 2-char lowercase when stylesheet_looks_minified=true
    auto r_min2 = css_heuristics::classify_class_name("ab", cfg, 0, snap);
    CHECK(r_min2.reason != nullptr);

    // Pure hex >= min_hash_length
    auto r_hex = css_heuristics::classify_class_name("a1b2c3d4", cfg, 0, snap);
    CHECK(r_hex.is_obfuscated);

    // Short hex (< min_hash_length)
    auto r_short_hex = css_heuristics::classify_class_name("abc1", cfg, 0, snap);
    CHECK_FALSE(r_short_hex.is_obfuscated);

    // Case transitions >= 3 with no semantic bigrams, length <= 14
    auto r_camel = css_heuristics::classify_class_name("xYzAbCdEf", cfg, 0, snap);
    CHECK(r_camel.score > 0.0f);

    // Digit-alpha transition without separator or semantic bigrams
    auto r_dig = css_heuristics::classify_class_name("xq9zk", cfg, 0, snap);
    CHECK(r_dig.score > 0.0f);

    // Semantic short token with hyphen is NOT obfuscated
    auto r_sem = css_heuristics::classify_class_name("x-y", cfg, 0, snap);
    CHECK_FALSE(r_sem.is_obfuscated);
}

TEST_CASE("QA css_value_norm: quotes, escaped chars, zero units, uppercase hex, calc(), and boundaries",
          "[qa][css][norm]") {
    // Single-quoted string containing escaped single quote and unescaped double quote
    CHECK(css::detail::normalize_css_value("'a\\'b\"c'") == "\"a'b\\\"c\"");
    // Escaped backslash inside double-quoted string
    CHECK(css::detail::normalize_css_value("\"a\\\\b\"") == "\"a\\\\b\"");
    // Uppercase hex color
    CHECK(css::detail::normalize_css_value("#AABBCC") == "#aabbcc");
    // Zero with various units (px, em, rem, %)
    CHECK(css::detail::normalize_css_value("0px 0em 0rem 0%") == "0 0 0 0");
    // Leading zeros before unit
    CHECK(css::detail::normalize_css_value("000px") == "0");
    // Calc expression preserves inner expression
    CHECK(css::detail::normalize_css_value("calc(100% - 0px)").find("calc(") != std::string::npos);
    // Token boundaries with ',', '(', ':', '/', ')', ';'
    CHECK(css::detail::normalize_css_value("linear-gradient(0deg,#FFF,rgb(0,0,0))").find("#ffffff") != std::string::npos);
    // Value with uppercase unit e.g. 0PX
    CHECK(css::detail::normalize_css_value("0PX") == "0");
    // Unmatched non-zero unit stays intact
    CHECK(css::detail::normalize_css_value("12PX").find("12") != std::string::npos);
}

TEST_CASE("QA css_clustering: empty docs/css, inline styles, @layer/@supports/@scope, and null entries",
          "[qa][css][cluster]") {
    // Empty inputs & helper edge cases
    css::CssAnalyzeConfig cfg{};
    css::CssSignatureStore empty_store = css::analyze_css_and_html({}, {}, nullptr, cfg);
    CHECK(empty_store.groups.empty());
    CHECK(css::compute_property_signature_hash({}) == 0);
    CHECK(css::compute_property_jaccard({}, {}) == 1.0f);
    CHECK(css::compute_property_jaccard({}, {{"color", "red", false}}) == 0.0f);
    CHECK_FALSE(css::is_random_or_minified_class("card"));
    CHECK(css::is_random_or_minified_class("a1b2c3d4"));

    // Null buffer entries inside CSS C API
    const char *css_arr[2] = {nullptr, ".box { color: red; } @layer base { .a { margin: 0px; } } @supports (display: grid) { .b { display: grid; } } @scope (.root) { .c { padding: 0; } }"};
    const size_t css_len[2] = {0, std::strlen(css_arr[1])};
    const char *html_arr[2] = {nullptr, "<div class='box a b c' style=''><span>hi</span></div>"};
    const size_t html_len[2] = {0, std::strlen(html_arr[1])};

    eidos_css_store_t *s =
        eidos_css_analyze(css_arr, css_len, 2, html_arr, html_len, 2, nullptr, nullptr);
    REQUIRE(s != nullptr);
    char *json = eidos_css_export_json(s);
    REQUIRE(json != nullptr);
    CHECK(std::strstr(json, "box") != nullptr);
    eidos_css_free_string(json);
    eidos_css_store_free(s);
}

TEST_CASE("QA css_packs: bootstrap, bulma, tailwind, mui, atomic_css, ecommerce_cms coverage",
          "[qa][css][packs]") {
    const auto &snap = RuntimeContext::default_snapshot();
    css_heuristics::ClassifierConfig cfg;

    // Exercise every framework utility branch through classify_class_name (records into libeidos)
    const char *utility_tokens[] = {
        // Tailwind
        "text-xs", "text-sm", "text-base", "text-lg", "text-xl", "text-2xl", "text-3xl",
        "text-center", "text-left", "text-right", "text-blue-500", "text-custom",
        "font-bold", "flex-row", "items-center", "justify-between", "grid-cols-3",
        "col-span-2", "leading-tight", "rounded-lg", "border-gray-200", "shadow-md",
        "sm:p-2", "md:!flex-col", "hover:bg-blue-500", "w-[120px]", "zz-unknown", "ta",
        // Bootstrap
        "align-items-center", "align-self-start", "align-content-between",
        "bg-light", "border-0", "col-md-6", "container-fluid", "d-flex",
        "flex-wrap", "fs-5", "fw-bold", "float-end",
        "g-3", "gx-2", "gy-1", "gap-4", "h-100", "justify-content-between", "lh-lg",
        "m-0", "mt-3", "mb-0", "ms-2", "me-1", "mx-auto", "my-4",
        "order-1", "offset-md-2", "opacity-50", "overflow-hidden",
        "p-3", "pt-1", "pb-2", "ps-3", "pe-4", "px-4", "py-5", "position-relative",
        "row-cols-3", "rounded-pill", "ratio-16x9", "shadow-sm",
        "text-start", "text-end", "text-primary", "text-secondary", "text-success",
        "text-danger", "text-warning", "text-info", "text-dark", "text-muted",
        "text-white", "text-black", "text-reset", "text-wrap", "text-nowrap",
        "text-truncate", "text-break", "text-lowercase", "text-uppercase",
        "text-capitalize", "text-body-secondary", "text-nope", "txyz", "w-100",
        // MUI & Joy
        "muigrid-item", "muigrid2-root", "muibox-root", "muistack-root",
        "muipaper-elevation1", "muicontainer-maxwidthlg", "muitouchripple-root",
        "joybox-root", "joystack-root", "joygrid-root", "muino", "tss-abc123",
        "makeStyles-btn-1", "jss42", "jss42x",
        // Antd
        "ant-col-12", "ant-row-middle", "ant-space-item", "ant-flex-wrap",
        "ant-layout-header", "ant-unknown", "css-dev-only-do-not-override-abc",
        // Bulma
        "has-text-centered", "has-background-light",
        "is-", "is-size-4", "is-flex", "is-justify-content-center", "is-align-items-center",
        "is-offset-2", "is-one-third", "is-two-thirds", "is-three-quarters", "is-four-fifths",
        "is-fullwidth", "is-half", "is-narrow", "is-block", "is-inline", "is-multiline",
        "is-centered", "is-vcentered", "is-mobile", "is-tablet", "is-desktop",
        "is-widescreen", "is-fullhd", "is-1", "is-9", "is-10", "is-12", "is-13", "is-0",
        // E-commerce / CMS
        "wp-block-group", "vtex-flex-layout-0-x", "shopify-section-header",
        "shopify-section-template--123", "product_cat-shoes", "product_tag-sale",
        "product_type-simple", "pa_color", "post-12345", "post-abc", "post-",
        "product-987", "item-42", "item-card",
        // Atomic CSS (Tachyons, StyleX, Griffel)
        "pa0", "ph1", "pv2", "pt3", "pb4", "pl5", "pr6",
        "ma7", "mh0", "mv1", "mt2", "mb3", "ml4", "mr5", "px9", "pz3",
        "f1", "f7", "f0", "f8",
        "br0", "br4", "br5", "bw0", "bw5", "bw6", "bx1",
        "w-50", "h-50", "mw-100", "mh-100", "lh-copy", "b--solid", "o-50",
        "___abc1234", "___abc!234", "x1a2b3c", "x1a2b3c4", "xabcdef", "x1a2_3c",
        "plain-semantic-card",
    };

    // Exercise every framework utility branch through both classify_class_name and semantic_base_name.
    // Use a context with empty utility_class_prefixes so ActiveToolkitDispatcher::is_utility_class
    // is reached directly inside libeidos instead of short-circuiting on prefix lists.
    RuntimeContext pack_ctx;
    REQUIRE(pack_ctx.load_json(
        R"({"toolkits":["core_web","css_in_js","css_frameworks"],"utility_class_prefixes":[],"generic_classes":[]})",
        true));
    const auto pack_snap_ptr = pack_ctx.snapshot();
    const CompiledContext &pack_snap = *pack_snap_ptr;

    for (const char *tok : utility_tokens) {
        auto res = css_heuristics::classify_class_name(tok, cfg, 0, snap);
        REQUIRE(res.reason != nullptr);
        CHECK(std::strlen(res.reason) > 0);

        SchemaNode node;
        node.tag_name = "div";
        node.static_classes = {"semantic-host", tok};
        const std::string name = induction::semantic_base_name(node, nullptr, SlotType::TEXT, pack_snap);
        CHECK_FALSE(name.empty());
    }

    // Specific contract checks on utility vs semantic class filtering in slot_naming:
    // when a utility class follows a semantic class, slot_naming skips the utility class.
    SchemaNode mixed_node;
    mixed_node.tag_name = "div";
    mixed_node.static_classes = {"product-title", "align-items-center"};
    CHECK(induction::semantic_base_name(mixed_node, nullptr, SlotType::TEXT, pack_snap) == "product_title");

    SchemaNode sem_node;
    sem_node.tag_name = "div";
    sem_node.static_classes = {"plain-semantic-card"};
    CHECK(induction::semantic_base_name(sem_node, nullptr, SlotType::TEXT, pack_snap) == "plain_semantic_card");

    // Specific contract checks on semantic vs utility/hash classification
    CHECK_FALSE(css_heuristics::classify_class_name("plain-semantic-card", cfg, 0, snap).is_obfuscated);
    CHECK(css_heuristics::classify_class_name("css-dev-only-do-not-override-abc", cfg, 0, snap).is_obfuscated);
}
