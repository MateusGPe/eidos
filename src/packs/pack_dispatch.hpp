#pragma once

#ifndef EIDOS_PACK_TAILWIND
#define EIDOS_PACK_TAILWIND 1
#endif
#ifndef EIDOS_PACK_CSS_IN_JS
#define EIDOS_PACK_CSS_IN_JS 1
#endif
#ifndef EIDOS_PACK_CORE_WEB
#define EIDOS_PACK_CORE_WEB 1
#endif

#if EIDOS_PACK_TAILWIND
#include "packs/toolkits/tailwind.hpp"
#endif
#if EIDOS_PACK_CSS_IN_JS
#include "packs/toolkits/css_in_js.hpp"
#endif
#if EIDOS_PACK_CORE_WEB
#include "packs/toolkits/core_web.hpp"
#endif

#include <cstdint>
#include <string_view>

namespace eidos::packs {

template <typename... Packs>
struct ToolkitDispatcher {
    static inline std::string_view strip_variants(uint32_t mask, std::string_view cls) noexcept {
        (((mask & Packs::bit) != 0 ? (cls = Packs::strip_variants(cls), void()) : void()), ...);
        return cls;
    }

    static inline bool is_utility_class(uint32_t mask, std::string_view lower_cls) noexcept {
        return (((mask & Packs::bit) != 0 && Packs::is_utility_class(lower_cls)) || ...);
    }

    static inline bool is_known_hash(uint32_t mask, std::string_view cls) noexcept {
        return (((mask & Packs::bit) != 0 && Packs::is_known_hash(cls)) || ...);
    }
};

template <>
struct ToolkitDispatcher<> {
    static inline std::string_view strip_variants(uint32_t, std::string_view cls) noexcept {
        return cls;
    }
    static inline bool is_utility_class(uint32_t, std::string_view) noexcept {
        return false;
    }
    static inline bool is_known_hash(uint32_t, std::string_view) noexcept {
        return false;
    }
};

using ActiveToolkitDispatcher = ToolkitDispatcher<
#if EIDOS_PACK_TAILWIND
    TailwindPack
#if EIDOS_PACK_CSS_IN_JS || EIDOS_PACK_CORE_WEB
    ,
#endif
#endif
#if EIDOS_PACK_CSS_IN_JS
    CssInJsPack
#if EIDOS_PACK_CORE_WEB
    ,
#endif
#endif
#if EIDOS_PACK_CORE_WEB
    CoreWebPack
#endif
>;

} // namespace eidos::packs
