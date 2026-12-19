#include <catch2/catch_test_macros.hpp>

#include "context/runtime_context.hpp"
#include "css/class_classifier.hpp"
#include "induction/slot_naming.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace {

std::shared_ptr<const eidos::CompiledContext> make_pack_only_ctx() {
    eidos::RuntimeContext rctx;
    const std::string json = R"({
        "toolkits": ["css_frameworks", "css_in_js"],
        "generic_classes": [],
        "utility_class_prefixes": [],
        "non_semantic_class_prefixes": [],
        "non_semantic_exact_classes": [],
        "non_semantic_class_regexes": [],
        "transient_state_classes": [],
        "transient_state_class_prefixes": [],
        "transient_state_class_substrings": [],
        "transient_state_class_regexes": [],
        "css_hash_prefixes": [],
        "hashed_class_regexes": []
    })";
    REQUIRE(rctx.load_json(json, /*merge=*/false));
    return rctx.snapshot();
}

bool is_skipped_by_slot_naming(std::string_view cls, const eidos::CompiledContext &ctx) {
    eidos::SchemaNode node;
    node.tag_name = "span";
    // Put a sentinel semantic class first; semantic_base_name scans in reverse,
    // so it returns "sentinel_name" iff `cls` is recognized as generic/utility.
    node.static_classes.push_back("sentinel_name");
    node.static_classes.push_back(std::string(cls));
    const std::string name =
        eidos::induction::semantic_base_name(node, nullptr, eidos::SlotType::TEXT, ctx);
    return name == "sentinel_name";
}

bool is_obfuscated_class(std::string_view cls, const eidos::CompiledContext &ctx) {
    eidos::css_heuristics::ClassifierConfig cfg;
    return eidos::css_heuristics::classify_class_name(cls, cfg, 0, ctx).is_obfuscated;
}

bool is_known_bundler_hash(std::string_view cls, const eidos::CompiledContext &ctx) {
    eidos::css_heuristics::ClassifierConfig cfg;
    const auto res = eidos::css_heuristics::classify_class_name(cls, cfg, 0, ctx);
    return res.is_obfuscated && std::string_view(res.reason) == "known_bundler_signature";
}

} // namespace

TEST_CASE("CSS Packs coverage: Bulma utility classification via slot_naming",
          "[packs][bulma][coverage]") {
    const auto ctx_ptr = make_pack_only_ctx();
    const auto &ctx = *ctx_ptr;

    // has-text-*, has-background-*
    CHECK(is_skipped_by_slot_naming("has-text-primary", ctx));
    CHECK(is_skipped_by_slot_naming("has-background-dark", ctx));

    // is- edge cases
    CHECK_FALSE(is_skipped_by_slot_naming("is-", ctx));
    CHECK_FALSE(is_skipped_by_slot_naming("is-custom-card-label", ctx));

    // is- prefixes
    for (std::string_view cls : {
             "is-size-4",
             "is-flex",
             "is-flex-wrap-wrap",
             "is-justify-content-center",
             "is-align-items-center",
             "is-align-content-start",
             "is-align-self-end",
             "is-offset-2",
             "is-one-third",
             "is-two-fifths",
             "is-three-quarters",
             "is-four-fifths",
             "is-fullwidth",
         }) {
        CAPTURE(cls);
        CHECK(is_skipped_by_slot_naming(cls, ctx));
    }

    // is- exact tokens
    for (std::string_view cls : {
             "is-half",
             "is-narrow",
             "is-block",
             "is-inline",
             "is-multiline",
             "is-centered",
             "is-vcentered",
             "is-mobile",
             "is-tablet",
             "is-desktop",
             "is-widescreen",
             "is-fullhd",
         }) {
        CAPTURE(cls);
        CHECK(is_skipped_by_slot_naming(cls, ctx));
    }

    // is-1 .. is-12 column widths + boundary rejections
    for (std::string_view cls : {"is-1", "is-5", "is-9", "is-10", "is-11", "is-12"}) {
        CAPTURE(cls);
        CHECK(is_skipped_by_slot_naming(cls, ctx));
    }
    for (std::string_view cls : {"is-0", "is-13", "is-20", "is-100", "is-product"}) {
        CAPTURE(cls);
        CHECK_FALSE(is_skipped_by_slot_naming(cls, ctx));
    }
}

TEST_CASE("CSS Packs coverage: Bootstrap utility classification via slot_naming",
          "[packs][bootstrap][coverage]") {
    const auto ctx_ptr = make_pack_only_ctx();
    const auto &ctx = *ctx_ptr;

    // Too short (< 3)
    CHECK_FALSE(is_skipped_by_slot_naming("a", ctx));
    CHECK_FALSE(is_skipped_by_slot_naming("ab", ctx));

    // Switch branches a..w
    for (std::string_view cls : {
             "align-items-center",
             "align-self-start",
             "align-content-between",
             "bg-primary",
             "border-0",
             "col-md-6",
             "container-lg",
             "d-flex",
             "flex-column",
             "fs-4",
             "fw-bold",
             "float-end",
             "g-3",
             "gx-2",
             "gy-4",
             "gap-3",
             "h-100",
             "justify-content-between",
             "lh-base",
             "m-2",
             "mt-3",
             "mb-4",
             "ms-1",
             "me-1",
             "mx-auto",
             "my-0",
             "order-1",
             "offset-md-2",
             "opacity-75",
             "overflow-auto",
             "p-3",
             "pt-2",
             "pb-2",
             "ps-2",
             "pe-2",
             "px-2",
             "py-2",
             "position-relative",
             "row-cols-2",
             "rounded-pill",
             "ratio-16x9",
             "shadow-sm",
             "w-100",
         }) {
        CAPTURE(cls);
        CHECK(is_skipped_by_slot_naming(cls, ctx));
    }

    // Bootstrap text-* exhaustive branch check
    for (std::string_view cls : {
             "text-start",
             "text-end",
             "text-center",
             "text-left",
             "text-right",
             "text-primary",
             "text-secondary",
             "text-success",
             "text-danger",
             "text-warning",
             "text-info",
             "text-light",
             "text-dark",
             "text-muted",
             "text-white",
             "text-black",
             "text-reset",
             "text-wrap",
             "text-nowrap",
             "text-truncate",
             "text-break",
             "text-lowercase",
             "text-uppercase",
             "text-capitalize",
             "text-bg-primary",
         }) {
        CAPTURE(cls);
        CHECK(is_skipped_by_slot_naming(cls, ctx));
    }

    // Non-utility classes in same switch letters
    for (std::string_view cls : {
             "article-heading",
             "banner-title",
             "caption-body",
             "details-panel",
             "excerpt-copy",
             "gallery-strip",
             "headline-main",
             "journal-entry",
             "label-field",
             "meta-author",
             "offer-tag",
             "price-amount",
             "review-score",
             "summary-line",
             "title-main",
             "text-headline",
             "widget-box",
             "zoom-view",
         }) {
        CAPTURE(cls);
        CHECK_FALSE(is_skipped_by_slot_naming(cls, ctx));
    }
}

TEST_CASE("CSS Packs coverage: Atomic CSS (Tachyons/StyleX/Griffel)",
          "[packs][atomic][coverage]") {
    const auto ctx_ptr = make_pack_only_ctx();
    const auto &ctx = *ctx_ptr;

    // Tachyons spacing: (p|m)(a|h|v|t|b|l|r)[0-7]
    for (std::string_view cls : {
             "pa0", "ph3", "pv4", "pt1", "pb2", "pl5", "pr7",
             "ma0", "mh3", "mv4", "mt1", "mb2", "ml5", "mr6",
         }) {
        CAPTURE(cls);
        CHECK(is_skipped_by_slot_naming(cls, ctx));
    }
    CHECK_FALSE(is_skipped_by_slot_naming("pa8", ctx));
    CHECK_FALSE(is_skipped_by_slot_naming("pz3", ctx));

    // Font scale f1..f7, border radius br0..br4, border width bw0..bw5
    for (std::string_view cls : {"f1", "f4", "f7", "br0", "br4", "bw0", "bw5"}) {
        CAPTURE(cls);
        CHECK(is_skipped_by_slot_naming(cls, ctx));
    }
    CHECK_FALSE(is_skipped_by_slot_naming("f8", ctx));
    CHECK_FALSE(is_skipped_by_slot_naming("br5", ctx));
    CHECK_FALSE(is_skipped_by_slot_naming("bw6", ctx));
    CHECK_FALSE(is_skipped_by_slot_naming("bx2", ctx));

    // Prefixes
    for (std::string_view cls : {"w-50", "h-100", "mw-100", "mh-100", "lh-copy", "b--black", "o-80"}) {
        CAPTURE(cls);
        CHECK(is_skipped_by_slot_naming(cls, ctx));
    }

    // Griffel hashes: ___ + 7 alnum chars
    CHECK(is_obfuscated_class("___1a2b3C4", ctx));
    CHECK_FALSE(is_obfuscated_class("___1a2b3!4", ctx));
    CHECK_FALSE(is_obfuscated_class("___1a2", ctx));

    // Meta StyleX hashes: x + 6 or 7 lowercase base36 chars with >= 1 digit
    CHECK(is_obfuscated_class("x1a2b3c", ctx));
    CHECK(is_obfuscated_class("x9abcdef", ctx));
    CHECK_FALSE(is_obfuscated_class("xabcdef", ctx));   // no digit
    CHECK_FALSE(is_known_bundler_hash("x1a2b3!", ctx));   // invalid char
}

TEST_CASE("CSS Packs coverage: MUI & Joy UI classification",
          "[packs][mui][coverage]") {
    const auto ctx_ptr = make_pack_only_ctx();
    const auto &ctx = *ctx_ptr;

    for (std::string_view cls : {
             "MuiGrid-item",
             "MuiGrid2-container",
             "MuiBox-root",
             "MuiStack-root",
             "MuiPaper-elevation4",
             "MuiContainer-maxWidthLg",
             "MuiTouchRipple-child",
             "JoyBox-root",
             "JoyStack-root",
             "JoyGrid-container",
         }) {
        CAPTURE(cls);
        CHECK(is_skipped_by_slot_naming(cls, ctx));
    }
    CHECK_FALSE(is_skipped_by_slot_naming("MuiBtn", ctx)); // len < 7

    // MUI hashes
    CHECK(is_obfuscated_class("tss-1abc2d-root", ctx));
    CHECK(is_obfuscated_class("makeStyles-card-12", ctx));
    CHECK(is_obfuscated_class("jss1234", ctx));
    CHECK_FALSE(is_known_bundler_hash("jss12a4", ctx));
}

TEST_CASE("CSS Packs coverage: Tailwind variants, utilities & arbitrary values",
          "[packs][tailwind][coverage]") {
    const auto ctx_ptr = make_pack_only_ctx();
    const auto &ctx = *ctx_ptr;

    // Variant stripping + ! important + brackets containing colon
    CHECK(is_obfuscated_class("hover:sm:!w-[120px]", ctx));
    CHECK(is_obfuscated_class("data-[state=open]:bg-[#1a2b3c]", ctx));
    CHECK_FALSE(is_obfuscated_class("!product-price", ctx));

    // Utility branches
    for (std::string_view cls : {
             "text-xs",
             "text-sm",
             "text-base",
             "text-lg",
             "text-xl",
             "text-2xl",
             "text-3xl",
             "text-center",
             "text-left",
             "text-right",
             "text-slate-500",
             "font-bold",
             "flex-wrap",
             "items-center",
             "justify-between",
             "grid-cols-3",
             "col-span-2",
             "leading-tight",
             "rounded-lg",
             "border-gray-200",
             "shadow-md",
         }) {
        CAPTURE(cls);
        CHECK(is_skipped_by_slot_naming(cls, ctx));
    }
    CHECK_FALSE(is_skipped_by_slot_naming("text", ctx));        // len < 5
    CHECK_FALSE(is_skipped_by_slot_naming("text-title", ctx));
}

TEST_CASE("CSS Packs coverage: Ecommerce/CMS utilities & hashes",
          "[packs][ecommerce][coverage]") {
    const auto ctx_ptr = make_pack_only_ctx();
    const auto &ctx = *ctx_ptr;

    for (std::string_view cls : {
             "wp-block-group",
             "vtex-flex-layout-0-x-flexRow",
             "shopify-section-header",
             "product_cat-shoes",
             "product_tag-sale",
             "product_type-simple",
             "pa_color",
             "post-12345",
             "product-987",
             "item-42",
         }) {
        CAPTURE(cls);
        CHECK(is_skipped_by_slot_naming(cls, ctx));
    }
    // Non-numeric suffix must NOT be skipped as numeric ID class
    CHECK_FALSE(is_skipped_by_slot_naming("post-featured", ctx));
    CHECK_FALSE(is_skipped_by_slot_naming("product-card", ctx));
    CHECK_FALSE(is_skipped_by_slot_naming("item-title", ctx));
    CHECK_FALSE(is_skipped_by_slot_naming("post-", ctx));

    CHECK(is_obfuscated_class("shopify-section-template--123456__main", ctx));
}

TEST_CASE("CSS Packs coverage: CSS-in-JS hashes & negative boundaries",
          "[packs][css_in_js][coverage]") {
    const auto ctx_ptr = make_pack_only_ctx();
    const auto &ctx = *ctx_ptr;

    // Styled-Components v5/v6 display-name pattern
    CHECK(is_obfuscated_class("Button-sc-1q142cx-0", ctx));
    CHECK(is_obfuscated_class("Card-sc-AbCdEf", ctx));
    CHECK_FALSE(is_obfuscated_class("Card-sc-abc", ctx));        // too short
    CHECK_FALSE(is_obfuscated_class("Card-sc-abcdef", ctx));     // no digit/mixed case

    // CSS Modules / Vanilla Extract double & triple underscore
    CHECK(is_obfuscated_class("Card_root__a7B2c", ctx));
    CHECK(is_obfuscated_class("Card_root___a7B2c", ctx));
    CHECK_FALSE(is_obfuscated_class("Card__item2", ctx));        // word + trailing digits
    CHECK_FALSE(is_obfuscated_class("Card__bad!hash", ctx));     // non-base64 char

    // Leading underscore hash
    CHECK(is_obfuscated_class("_1x9a2bc", ctx));
    CHECK(is_obfuscated_class("_AbCdEf", ctx));
    CHECK_FALSE(is_obfuscated_class("_abc1", ctx));              // too short

    // StyleX / Griffel atomic f/x + 6-8 base36 with digit
    CHECK(is_obfuscated_class("f1a2b3c", ctx));
    CHECK(is_obfuscated_class("x1a2b3c4d", ctx));
    CHECK_FALSE(is_known_bundler_hash("f1a2b!c", ctx));
    CHECK_FALSE(is_known_bundler_hash("fabcdef", ctx));

    // Stitches: sx + 5-8 base36 with digit
    CHECK(is_obfuscated_class("sx1a2b3", ctx));
    CHECK(is_obfuscated_class("sx12345678", ctx));
    CHECK_FALSE(is_obfuscated_class("sxabcde", ctx));
    CHECK_FALSE(is_known_bundler_hash("sx12a!b", ctx));
}
