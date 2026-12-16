#pragma once

#include <array>
#include <string_view>

namespace eidos::packs {

struct AntdFramework {
    static constexpr std::array<std::string_view, 20> kGenericClasses = {
        "ant-row", "ant-col", "ant-flex", "ant-space", "ant-space-item",
        "ant-layout", "ant-layout-content", "ant-layout-header",
        "ant-layout-sider", "ant-layout-footer",
        "ant-card", "ant-card-body", "ant-card-head", "ant-card-head-wrapper",
        "ant-list", "ant-list-item", "ant-list-items",
        "ant-spin-container", "ant-spin-nested-loading", "ant-divider"
    };

    static constexpr std::array<std::string_view, 4> kUtilityClassPrefixes = {
        "ant-col-", "ant-row-", "ant-space-", "ant-flex-"
    };

    static constexpr std::array<std::string_view, 2> kNonSemanticClassPrefixes = {
        "ant-wave", "ant-motion-"
    };

    static constexpr std::array<std::string_view, 12> kTransientStateClasses = {
        "ant-menu-item-selected", "ant-menu-item-active", "ant-tabs-tab-active",
        "ant-dropdown-open", "ant-select-open", "ant-select-focused",
        "ant-btn-loading", "ant-spin-blur", "ant-collapse-item-active",
        "ant-checkbox-checked", "ant-switch-checked", "ant-table-row-selected"
    };

    static constexpr std::array<std::string_view, 1> kTransientStateClassPrefixes = {
        "ant-motion-"
    };

    static constexpr std::array<std::string_view, 1> kCssSemanticPrefixes = {
        "ant-"
    };

    static constexpr std::array<std::string_view, 1> kCssHashPrefixes = {
        "css-dev-only-do-not-override-"
    };

    static inline std::string_view strip_variants(std::string_view cls) noexcept {
        return cls;
    }

    static inline bool is_utility_class(std::string_view lower_cls) noexcept {
        return lower_cls.starts_with("ant-col-") ||
               lower_cls.starts_with("ant-row-") ||
               lower_cls.starts_with("ant-space-") ||
               lower_cls.starts_with("ant-flex-") ||
               lower_cls.starts_with("ant-layout-");
    }

    static inline bool is_known_hash(std::string_view cls) noexcept {
        return cls.starts_with("css-dev-only-do-not-override-");
    }
};

} // namespace eidos::packs
