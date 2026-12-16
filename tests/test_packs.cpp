#include <catch2/catch_test_macros.hpp>

#include "context/runtime_context.hpp"
#include "css/class_classifier.hpp"
#include "eidos.h"
#include "induction/slot_naming.hpp"
#include "packs/pack_dispatch.hpp"
#include "packs/pack_registry.hpp"
#include "packs/toolkits/css_frameworks.hpp"

#include <array>
#include <string>
#include <vector>

namespace {

struct UniqueCtx {
    eidos_context_t *ptr = nullptr;
    explicit UniqueCtx(eidos_context_t *p = nullptr) : ptr(p) {}
    ~UniqueCtx() { eidos_context_free(ptr); }
    UniqueCtx(const UniqueCtx &) = delete;
    UniqueCtx &operator=(const UniqueCtx &) = delete;
};

} // namespace

TEST_CASE("Pack registry exposes built-in toolkits and languages", "[packs]") {
    const auto toolkits = eidos::packs::default_toolkit_ids();
    REQUIRE(!toolkits.empty());
    REQUIRE(eidos::packs::find_toolkit_pack("css_frameworks") != nullptr);
    REQUIRE(eidos::packs::find_toolkit_pack("tailwind") == nullptr);
    REQUIRE(eidos::packs::find_toolkit_pack("css_in_js") != nullptr);
    REQUIRE(eidos::packs::find_toolkit_pack("core_web") != nullptr);
    REQUIRE(eidos::packs::find_toolkit_pack("nonexistent_pack") == nullptr);

    const auto langs = eidos::packs::default_language_ids();
    REQUIRE(!langs.empty());
    REQUIRE(eidos::packs::find_language_pack("en") != nullptr);
    REQUIRE(eidos::packs::find_language_pack("pt") != nullptr);
    REQUIRE(eidos::packs::find_language_pack("currency_global") != nullptr);
    REQUIRE(eidos::packs::find_language_pack("es") != nullptr);
    REQUIRE(eidos::packs::find_language_pack("fr") != nullptr);
    REQUIRE(eidos::packs::find_language_pack("de") != nullptr);
    REQUIRE(eidos::packs::find_language_pack("ja") != nullptr);
    REQUIRE(eidos::packs::find_language_pack("zh") != nullptr);
    REQUIRE(eidos::packs::find_language_pack("ar") != nullptr);
    REQUIRE(eidos::packs::find_language_pack("xx_unknown") == nullptr);

    // Default active languages remain unchanged so default behavior doesn't regress
    REQUIRE(langs.size() == 3);
}

TEST_CASE("Toolkit pack toggling controls Tailwind and CSS-in-JS heuristics", "[packs]") {
    UniqueCtx ctx(eidos_context_create());
    REQUIRE(ctx.ptr != nullptr);

    // Default context has tailwind and css_in_js enabled
    {
        const auto snap = ctx.ptr->impl.snapshot();
        const eidos::css_heuristics::ClassifierConfig cfg;
        // Tailwind arbitrary value & variant stripping
        const auto tw_arb = eidos::css_heuristics::classify_class_name("w-[120px]", cfg, 1, *snap);
        REQUIRE(tw_arb.is_obfuscated);

        const auto tw_var = eidos::css_heuristics::classify_class_name("hover:p-4", cfg, 1, *snap);
        REQUIRE(!tw_var.is_obfuscated);

        // CSS-in-JS StyleX / Styled-Components
        const auto sx = eidos::css_heuristics::classify_class_name("x1lliihq", cfg, 1, *snap);
        REQUIRE(sx.is_obfuscated);

        // Tailwind slot_naming utility filtering: "text-xs" and "font-bold" are skipped, "price" wins
        eidos::SchemaNode node;
        node.tag_name = "span";
        node.static_classes = {"price", "text-xs", "font-bold"};
        REQUIRE(eidos::induction::semantic_base_name(node, nullptr, eidos::SlotType::TEXT, *snap) == "price");
    }

    // Disable tailwind and css_in_js, keep only core_web
    const std::string only_core = R"({"toolkits": ["core_web"]})";
    REQUIRE(eidos_context_load_json(ctx.ptr, only_core.data(), only_core.size(), true));
    {
        const auto snap = ctx.ptr->impl.snapshot();
        const eidos::css_heuristics::ClassifierConfig cfg;

        // With tailwind disabled, w-[120px] is NOT treated as known_bundler_signature
        const auto tw_arb = eidos::css_heuristics::classify_class_name("w-[120px]", cfg, 1, *snap);
        REQUIRE(std::string(tw_arb.reason) != "known_bundler_signature");

        // With css_in_js disabled, x1lliihq is NOT treated as known_bundler_signature
        const auto sx = eidos::css_heuristics::classify_class_name("x1lliihq", cfg, 1, *snap);
        REQUIRE(std::string(sx.reason) != "known_bundler_signature");

        // With tailwind disabled, "font-bold" is NOT filtered as a Tailwind utility in slot_naming
        eidos::SchemaNode node;
        node.tag_name = "span";
        node.static_classes = {"price", "font-bold"};
        REQUIRE(eidos::induction::semantic_base_name(node, nullptr, eidos::SlotType::TEXT, *snap) == "font_bold");
    }
}

TEST_CASE("Language pack toggling controls purchase cues and currencies", "[packs]") {
    UniqueCtx ctx(eidos_context_create());
    REQUIRE(ctx.ptr != nullptr);

    const std::string pt_only = R"({"languages": ["pt"]})";
    REQUIRE(eidos_context_load_json(ctx.ptr, pt_only.data(), pt_only.size(), true));
    {
        const auto snap = ctx.ptr->impl.snapshot();
        REQUIRE(snap->purchase_cue_matcher.matches("comprar agora"));
        REQUIRE_FALSE(snap->purchase_cue_matcher.matches("add to bag"));
        REQUIRE(snap->currency_prefixes_set.contains("R$"));
        REQUIRE_FALSE(snap->currency_prefixes_set.contains("USD"));
    }

    const std::string en_only = R"({"languages": ["en"]})";
    REQUIRE(eidos_context_load_json(ctx.ptr, en_only.data(), en_only.size(), true));
    {
        const auto snap = ctx.ptr->impl.snapshot();
        REQUIRE(snap->purchase_cue_matcher.matches("add to bag"));
        REQUIRE_FALSE(snap->purchase_cue_matcher.matches("comprar agora"));
    }
}

TEST_CASE("SortedExactSet and BucketedPrefixSet handle edge cases deterministically", "[packs]") {
    eidos::SortedExactSet exact;
    exact.build({"alpha", "beta", "alpha", ""});
    REQUIRE_FALSE(exact.contains(""));
    REQUIRE(exact.contains("alpha"));
    REQUIRE(exact.contains("beta"));
    REQUIRE_FALSE(exact.contains("gamma"));
    REQUIRE_FALSE(exact.contains("\xFF\xFE"));

    eidos::BucketedPrefixSet prefixes;
    prefixes.build({"p-", "px-", "bg-", "p-"});
    REQUIRE_FALSE(prefixes.matches(""));
    REQUIRE(prefixes.matches("p-4"));
    REQUIRE(prefixes.matches("px-2"));
    REQUIRE(prefixes.matches("bg-red-500"));
    REQUIRE_FALSE(prefixes.matches("product-title"));
    REQUIRE_FALSE(prefixes.matches("\x80\x81"));
}

TEST_CASE("Pack updates preserve user additions and CoreWeb owns HTML plumbing attrs", "[packs]") {
    UniqueCtx ctx(eidos_context_create());
    REQUIRE(ctx.ptr != nullptr);

    // Add a custom currency, then switch languages to "pt": user addition "XAF" must survive.
    REQUIRE(eidos_context_add_list_item(ctx.ptr, "currency_prefixes", "XAF"));
    const char *langs[] = {"pt"};
    REQUIRE(eidos_context_set_list(ctx.ptr, "languages", langs, 1));
    {
        const auto snap = ctx.ptr->impl.snapshot();
        REQUIRE(snap->currency_prefixes_set.contains("XAF"));
        REQUIRE(snap->currency_prefixes_set.contains("R$"));
        REQUIRE_FALSE(snap->currency_prefixes_set.contains("USD"));

        // With languages=["pt"] and default toolkits (including core_web),
        // HTML plumbing & analytics attributes must still be filtered.
        REQUIRE(snap->plumbing_exact_attrs_set.contains("id"));
        REQUIRE(snap->plumbing_exact_attrs_set.contains("class"));
        REQUIRE(snap->analytics_attr_prefixes_set.matches("data-gtm"));
    }
}

TEST_CASE("CssFrameworksPack & CSS-in-JS utility/hash matching handles edge cases", "[packs]") {
    using eidos::packs::CssFrameworksPack;
    // Tailwind
    REQUIRE(CssFrameworksPack::is_utility_class("text-xs"));
    REQUIRE(CssFrameworksPack::is_utility_class("text-red-500"));
    REQUIRE(CssFrameworksPack::is_utility_class("font-bold"));
    REQUIRE_FALSE(CssFrameworksPack::is_utility_class("text-title"));
    REQUIRE_FALSE(CssFrameworksPack::is_utility_class("product-card"));

    // Bootstrap
    REQUIRE(CssFrameworksPack::is_utility_class("d-flex"));
    REQUIRE(CssFrameworksPack::is_utility_class("justify-content-between"));
    REQUIRE(CssFrameworksPack::is_utility_class("col-md-6"));

    // MUI / Joy UI
    REQUIRE(CssFrameworksPack::is_utility_class("muigrid-grid-xs-12"));
    REQUIRE(CssFrameworksPack::is_utility_class("joybox-root"));
    REQUIRE(CssFrameworksPack::is_known_hash("tss-1abc23"));
    REQUIRE(CssFrameworksPack::is_known_hash("makeStyles-root-1"));
    REQUIRE(CssFrameworksPack::is_known_hash("jss123"));
    REQUIRE_FALSE(CssFrameworksPack::is_known_hash("jssabc"));

    // Ant Design
    REQUIRE(CssFrameworksPack::is_utility_class("ant-col-12"));
    REQUIRE(CssFrameworksPack::is_utility_class("ant-layout-header"));
    REQUIRE(CssFrameworksPack::is_known_hash("css-dev-only-do-not-override-123abc"));

    // Bulma
    REQUIRE(CssFrameworksPack::is_utility_class("is-half"));
    REQUIRE(CssFrameworksPack::is_utility_class("is-12"));
    REQUIRE(CssFrameworksPack::is_utility_class("has-text-centered"));
    REQUIRE_FALSE(CssFrameworksPack::is_utility_class("is-13"));

    // E-Commerce CMS
    REQUIRE(CssFrameworksPack::is_utility_class("wp-block-group"));
    REQUIRE(CssFrameworksPack::is_utility_class("post-12345"));
    REQUIRE(CssFrameworksPack::is_utility_class("product-987"));
    REQUIRE_FALSE(CssFrameworksPack::is_utility_class("product-card"));
    REQUIRE(CssFrameworksPack::is_known_hash("shopify-section-template--12345"));

    // Atomic CSS (Tachyons / Griffel / StyleX)
    REQUIRE(CssFrameworksPack::is_utility_class("pa3"));
    REQUIRE(CssFrameworksPack::is_utility_class("f2"));
    REQUIRE(CssFrameworksPack::is_utility_class("br2"));
    REQUIRE_FALSE(CssFrameworksPack::is_utility_class("page"));
    REQUIRE_FALSE(CssFrameworksPack::is_utility_class("panel"));
    REQUIRE_FALSE(CssFrameworksPack::is_utility_class("footer"));
    REQUIRE(CssFrameworksPack::is_known_hash("___1a2b3c4"));
    REQUIRE(CssFrameworksPack::is_known_hash("x1lliihq"));

    // CSS-in-JS
    REQUIRE(eidos::packs::CssInJsPack::is_known_hash("Button-sc-1q142cx-0"));
    REQUIRE(eidos::packs::CssInJsPack::is_known_hash("Card_root__a7B2c"));
    REQUIRE(eidos::packs::CssInJsPack::is_known_hash("x1lliihq"));
    REQUIRE_FALSE(eidos::packs::CssInJsPack::is_known_hash("product-price"));
    REQUIRE_FALSE(eidos::packs::CssInJsPack::is_known_hash("card_item__2"));
}

TEST_CASE("currency_global includes major ISO codes and glyphs", "[packs]") {
    const auto *pack = eidos::packs::find_language_pack("currency_global");
    REQUIRE(pack != nullptr);
    for (std::string_view s : {"$", "EUR", "GBP", "JPY", "INR", "BRL", "CNY", "KRW",
                               "CHF", "AUD", "R$", "\xE2\x82\xAC", "\xE2\x82\xB9",
                               "\xE5\x86\x86", "\xE3\x83\xBC"}) {
        bool found = false;
        for (std::string_view p : pack->currency_prefixes) {
            if (p == s) {
                found = true;
                break;
            }
        }
        INFO("Expected currency prefix: " << s);
        REQUIRE(found);
    }
}

TEST_CASE("New language packs are discoverable, mergeable, and preserve user additions", "[packs]") {
    const std::array<std::string_view, 6> new_langs = {"es", "fr", "de", "ja", "zh", "ar"};
    uint32_t combined_mask = 0;
    for (std::string_view id : new_langs) {
        const auto *pack = eidos::packs::find_language_pack(id);
        REQUIRE(pack != nullptr);
        REQUIRE((combined_mask & pack->bit) == 0);
        combined_mask |= pack->bit;
    }

    UniqueCtx ctx(eidos_context_create());
    REQUIRE(ctx.ptr != nullptr);
    REQUIRE(eidos_context_add_list_item(ctx.ptr, "currency_prefixes", "XAF"));
    const char *langs[] = {"es", "ja"};
    REQUIRE(eidos_context_set_list(ctx.ptr, "languages", langs, 2));
    {
        const auto snap = ctx.ptr->impl.snapshot();
        REQUIRE(snap->currency_prefixes_set.contains("XAF"));
        REQUIRE(snap->currency_prefixes_set.contains("EUR"));
        REQUIRE(snap->currency_prefixes_set.contains("JPY"));
        REQUIRE(snap->purchase_cue_matcher.matches("añadir al carrito"));
        REQUIRE(snap->purchase_cue_matcher.matches("\xE3\x82\xAB\xE3\x83\xBC\xE3\x83\x88"));
    }
}

TEST_CASE("Pack registry lookup, defaults, and bitmask helpers handle known and unknown IDs", "[packs]") {
    REQUIRE(eidos::packs::find_toolkit_pack("does-not-exist") == nullptr);
    REQUIRE(eidos::packs::find_language_pack("zz") == nullptr);
    REQUIRE(eidos::packs::find_toolkit_pack("core_web") != nullptr);
    REQUIRE(eidos::packs::find_language_pack("en") != nullptr);

    const auto def_tk = eidos::packs::default_toolkit_ids();
    const auto def_lg = eidos::packs::default_language_ids();
    REQUIRE_FALSE(def_tk.empty());
    REQUIRE_FALSE(def_lg.empty());

    const std::array<std::string_view, 2> tk_ids = {"core_web", "unknown_tk"};
    const std::array<std::string_view, 2> lg_ids = {"en", "unknown_lg"};
    REQUIRE(eidos::packs::compute_toolkit_mask(tk_ids) ==
            eidos::packs::find_toolkit_pack("core_web")->bit);
    REQUIRE(eidos::packs::compute_language_mask(lg_ids) ==
            eidos::packs::find_language_pack("en")->bit);
}
