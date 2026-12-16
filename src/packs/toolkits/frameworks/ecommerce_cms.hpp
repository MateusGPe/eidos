#pragma once

#include <array>
#include <string_view>

namespace eidos::packs {

struct EcommerceCmsFramework {
    static constexpr std::array<std::string_view, 20> kGenericClasses = {
        "shopify-section", "grid__item", "product-grid",
        "wp-block-group", "wp-block-columns", "wp-block-column",
        "woocommerce", "products", "product", "type-product",
        "status-publish", "has-post-thumbnail", "hentry",
        "product-item", "product-items", "products-grid",
        "vtex-flex-layout-0-x-flexRow", "vtex-flex-layout-0-x-flexRowContent",
        "vtex-flex-layout-0-x-flexCol", "vtex-flex-layout-0-x-flexColChild"
    };

    static constexpr std::array<std::string_view, 3> kUtilityClassPrefixes = {
        "wp-block-", "vtex-flex-layout-", "shopify-section-"
    };

    static constexpr std::array<std::string_view, 10> kNonSemanticClassPrefixes = {
        "post-", "product_cat-", "product_tag-", "product_type-",
        "pa_", "category-", "tag-", "term-", "tax-",
        "vtex-store-components-"
    };

    static constexpr std::array<std::string_view, 13> kNonSemanticExactClasses = {
        "instock", "outofstock", "onbackorder", "purchasable",
        "shipping-taxable", "taxable", "sale", "featured",
        "first", "last", "downloadable", "virtual", "hentry"
    };

    static constexpr std::array<std::string_view, 8> kTransientStateClasses = {
        "instock", "outofstock", "onbackorder", "sold-out",
        "on-sale", "is-loading", "added", "loading"
    };

    static constexpr std::array<std::string_view, 6> kAnalyticsAttrPrefixes = {
        "data-product_id", "data-product_sku", "data-shopify",
        "data-vtex-", "data-mage-", "data-wc-"
    };

    static inline std::string_view strip_variants(std::string_view cls) noexcept {
        return cls;
    }

    static inline bool is_utility_class(std::string_view lower_cls) noexcept {
        if (lower_cls.starts_with("wp-block-") ||
            lower_cls.starts_with("vtex-flex-layout-") ||
            lower_cls.starts_with("shopify-section-") ||
            lower_cls.starts_with("product_cat-") ||
            lower_cls.starts_with("product_tag-") ||
            lower_cls.starts_with("product_type-") ||
            lower_cls.starts_with("pa_")) {
            return true;
        }
        // Per-record numeric ID classes (e.g. post-12345, product-987)
        auto has_numeric_suffix = [](std::string_view s, std::string_view prefix) noexcept {
            if (s.size() <= prefix.size() || !s.starts_with(prefix)) {
                return false;
            }
            for (size_t i = prefix.size(); i < s.size(); ++i) {
                if (s[i] < '0' || s[i] > '9') {
                    return false;
                }
            }
            return true;
        };
        return has_numeric_suffix(lower_cls, "post-") ||
               has_numeric_suffix(lower_cls, "product-") ||
               has_numeric_suffix(lower_cls, "item-");
    }

    static inline bool is_known_hash(std::string_view cls) noexcept {
        return cls.starts_with("shopify-section-template--");
    }
};

} // namespace eidos::packs
