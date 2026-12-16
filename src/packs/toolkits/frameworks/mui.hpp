#pragma once

#include <array>
#include <string_view>

namespace eidos::packs {

struct MuiFramework {
    static constexpr std::array<std::string_view, 20> kGenericClasses = {
        "MuiBox-root", "MuiStack-root", "MuiGrid-root", "MuiGrid2-root",
        "MuiContainer-root", "MuiPaper-root", "MuiCard-root", "MuiCardContent-root",
        "MuiCardActions-root", "MuiCardHeader-root", "MuiList-root", "MuiListItem-root",
        "MuiTypography-root", "MuiButtonBase-root", "MuiTouchRipple-root",
        "JoyBox-root", "JoyStack-root", "JoyGrid-root", "JoySheet-root", "JoyCard-root"
    };

    static constexpr std::array<std::string_view, 7> kUtilityClassPrefixes = {
        "MuiGrid-grid-", "MuiGrid-spacing-", "MuiGrid-direction-",
        "MuiGrid2-grid-", "MuiPaper-elevation", "MuiContainer-maxWidth",
        "MuiTypography-gutterBottom"
    };

    static constexpr std::array<std::string_view, 3> kNonSemanticClassPrefixes = {
        "MuiTouchRipple-", "tss-", "makeStyles-"
    };

    static constexpr std::array<std::string_view, 15> kTransientStateClasses = {
        "Mui-selected", "Mui-disabled", "Mui-focusVisible", "Mui-focused",
        "Mui-expanded", "Mui-checked", "Mui-active", "Mui-error",
        "Mui-completed", "Mui-readOnly", "Mui-required",
        "Joy-selected", "Joy-disabled", "Joy-focusVisible", "Joy-expanded"
    };

    static constexpr std::array<std::string_view, 2> kTransientStateClassPrefixes = {
        "Mui-", "Joy-"
    };

    static constexpr std::array<std::string_view, 2> kCssSemanticPrefixes = {
        "Mui", "Joy"
    };

    static constexpr std::array<std::string_view, 3> kCssHashPrefixes = {
        "tss-", "makeStyles-", "jss"
    };

    static inline std::string_view strip_variants(std::string_view cls) noexcept {
        return cls;
    }

    static inline bool is_utility_class(std::string_view lower_cls) noexcept {
        if (lower_cls.size() < 7) {
            return false;
        }
        if (lower_cls.starts_with("muigrid-") || lower_cls.starts_with("muigrid2-") ||
            lower_cls.starts_with("muibox-") || lower_cls.starts_with("muistack-") ||
            lower_cls.starts_with("muipaper-elevation") ||
            lower_cls.starts_with("muicontainer-maxwidth") ||
            lower_cls.starts_with("muitouchripple-")) {
            return true;
        }
        return lower_cls.starts_with("joybox-") || lower_cls.starts_with("joystack-") ||
               lower_cls.starts_with("joygrid-");
    }

    static inline bool is_known_hash(std::string_view cls) noexcept {
        if (cls.starts_with("tss-") || cls.starts_with("makeStyles-")) {
            return true;
        }
        if (cls.size() >= 4 && cls.starts_with("jss")) {
            for (size_t i = 3; i < cls.size(); ++i) {
                if (cls[i] < '0' || cls[i] > '9') {
                    return false;
                }
            }
            return true;
        }
        return false;
    }
};

} // namespace eidos::packs
