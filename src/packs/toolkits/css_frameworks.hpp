#pragma once

#include "packs/pack_types.hpp"
#include "packs/toolkits/frameworks/antd.hpp"
#include "packs/toolkits/frameworks/atomic_css.hpp"
#include "packs/toolkits/frameworks/bootstrap.hpp"
#include "packs/toolkits/frameworks/bulma.hpp"
#include "packs/toolkits/frameworks/ecommerce_cms.hpp"
#include "packs/toolkits/frameworks/mui.hpp"
#include "packs/toolkits/frameworks/tailwind.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace eidos::packs {
namespace detail {

template <std::size_t... Ns>
constexpr auto concat_sv_arrays(const std::array<std::string_view, Ns>&... arrays) noexcept {
    std::array<std::string_view, (Ns + ...)> out{};
    std::size_t offset = 0;
    auto copy_one = [&](const auto& arr) noexcept {
        for (std::size_t i = 0; i < arr.size(); ++i) {
            out[offset + i] = arr[i];
        }
        offset += arr.size();
    };
    (copy_one(arrays), ...);
    return out;
}

} // namespace detail

struct CssFrameworksPack {
    static constexpr std::string_view id = "css_frameworks";
    static constexpr uint32_t bit = 1u << 0;

    static constexpr auto kGenericClasses = detail::concat_sv_arrays(
        TailwindFramework::kGenericClasses,
        BootstrapFramework::kGenericClasses,
        MuiFramework::kGenericClasses,
        AntdFramework::kGenericClasses,
        BulmaFramework::kGenericClasses,
        EcommerceCmsFramework::kGenericClasses,
        AtomicCssFramework::kGenericClasses);

    static constexpr auto kUtilityClassPrefixes = detail::concat_sv_arrays(
        TailwindFramework::kUtilityClassPrefixes,
        BootstrapFramework::kUtilityClassPrefixes,
        MuiFramework::kUtilityClassPrefixes,
        AntdFramework::kUtilityClassPrefixes,
        BulmaFramework::kUtilityClassPrefixes,
        EcommerceCmsFramework::kUtilityClassPrefixes,
        AtomicCssFramework::kUtilityClassPrefixes);

    static constexpr auto kNonSemanticClassPrefixes = detail::concat_sv_arrays(
        MuiFramework::kNonSemanticClassPrefixes,
        AntdFramework::kNonSemanticClassPrefixes,
        EcommerceCmsFramework::kNonSemanticClassPrefixes);

    static constexpr auto kNonSemanticExactClasses =
        EcommerceCmsFramework::kNonSemanticExactClasses;

    static constexpr auto kTransientStateClasses = detail::concat_sv_arrays(
        BootstrapFramework::kTransientStateClasses,
        MuiFramework::kTransientStateClasses,
        AntdFramework::kTransientStateClasses,
        BulmaFramework::kTransientStateClasses,
        EcommerceCmsFramework::kTransientStateClasses);

    static constexpr auto kTransientStateClassPrefixes = detail::concat_sv_arrays(
        MuiFramework::kTransientStateClassPrefixes,
        AntdFramework::kTransientStateClassPrefixes);

    static constexpr auto kCssShortSemanticTokens =
        BootstrapFramework::kCssShortSemanticTokens;

    static constexpr auto kCssSemanticPrefixes = detail::concat_sv_arrays(
        TailwindFramework::kCssSemanticPrefixes,
        BootstrapFramework::kCssSemanticPrefixes,
        MuiFramework::kCssSemanticPrefixes,
        AntdFramework::kCssSemanticPrefixes,
        BulmaFramework::kCssSemanticPrefixes);

    static constexpr auto kCssHashPrefixes = detail::concat_sv_arrays(
        MuiFramework::kCssHashPrefixes,
        AntdFramework::kCssHashPrefixes,
        AtomicCssFramework::kCssHashPrefixes);

    static constexpr auto kAnalyticsAttrPrefixes =
        EcommerceCmsFramework::kAnalyticsAttrPrefixes;

    static constexpr ToolkitPack descriptor() noexcept {
        return ToolkitPack{
            .id = id,
            .bit = bit,
            .generic_classes = kGenericClasses,
            .utility_class_prefixes = kUtilityClassPrefixes,
            .non_semantic_class_prefixes = kNonSemanticClassPrefixes,
            .non_semantic_exact_classes = kNonSemanticExactClasses,
            .transient_state_classes = kTransientStateClasses,
            .transient_state_class_prefixes = kTransientStateClassPrefixes,
            .css_short_semantic_tokens = kCssShortSemanticTokens,
            .css_semantic_prefixes = kCssSemanticPrefixes,
            .css_hash_prefixes = kCssHashPrefixes,
            .analytics_attr_prefixes = kAnalyticsAttrPrefixes,
        };
    }

    static inline std::string_view strip_variants(std::string_view cls) noexcept {
        return TailwindFramework::strip_variants(cls);
    }

    static inline bool is_utility_class(std::string_view lower_cls) noexcept {
        return TailwindFramework::is_utility_class(lower_cls) ||
               BootstrapFramework::is_utility_class(lower_cls) ||
               MuiFramework::is_utility_class(lower_cls) ||
               AntdFramework::is_utility_class(lower_cls) ||
               BulmaFramework::is_utility_class(lower_cls) ||
               EcommerceCmsFramework::is_utility_class(lower_cls) ||
               AtomicCssFramework::is_utility_class(lower_cls);
    }

    static inline bool is_known_hash(std::string_view cls) noexcept {
        return TailwindFramework::is_known_hash(cls) ||
               MuiFramework::is_known_hash(cls) ||
               AntdFramework::is_known_hash(cls) ||
               EcommerceCmsFramework::is_known_hash(cls) ||
               AtomicCssFramework::is_known_hash(cls);
    }
};

} // namespace eidos::packs
