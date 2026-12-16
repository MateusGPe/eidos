#include "packs/pack_registry.hpp"
#include "eidos.h"

#ifndef EIDOS_PACK_CSS_FRAMEWORKS
#define EIDOS_PACK_CSS_FRAMEWORKS 1
#endif
#ifndef EIDOS_PACK_CSS_IN_JS
#define EIDOS_PACK_CSS_IN_JS 1
#endif
#ifndef EIDOS_PACK_CORE_WEB
#define EIDOS_PACK_CORE_WEB 1
#endif
#ifndef EIDOS_PACK_LANG_EN
#define EIDOS_PACK_LANG_EN 1
#endif
#ifndef EIDOS_PACK_LANG_PT
#define EIDOS_PACK_LANG_PT 1
#endif
#ifndef EIDOS_PACK_CURRENCY_GLOBAL
#define EIDOS_PACK_CURRENCY_GLOBAL 1
#endif
#ifndef EIDOS_PACK_LANG_ES
#define EIDOS_PACK_LANG_ES 1
#endif
#ifndef EIDOS_PACK_LANG_FR
#define EIDOS_PACK_LANG_FR 1
#endif
#ifndef EIDOS_PACK_LANG_DE
#define EIDOS_PACK_LANG_DE 1
#endif
#ifndef EIDOS_PACK_LANG_JA
#define EIDOS_PACK_LANG_JA 1
#endif
#ifndef EIDOS_PACK_LANG_ZH
#define EIDOS_PACK_LANG_ZH 1
#endif
#ifndef EIDOS_PACK_LANG_AR
#define EIDOS_PACK_LANG_AR 1
#endif

#if EIDOS_PACK_CSS_FRAMEWORKS
#include "packs/toolkits/css_frameworks.hpp"
#endif
#if EIDOS_PACK_CSS_IN_JS
#include "packs/toolkits/css_in_js.hpp"
#endif
#if EIDOS_PACK_CORE_WEB
#include "packs/toolkits/core_web.hpp"
#endif
#if EIDOS_PACK_LANG_EN
#include "packs/lang/en.hpp"
#endif
#if EIDOS_PACK_LANG_PT
#include "packs/lang/pt.hpp"
#endif
#if EIDOS_PACK_CURRENCY_GLOBAL
#include "packs/lang/currency_global.hpp"
#endif
#if EIDOS_PACK_LANG_ES
#include "packs/lang/es.hpp"
#endif
#if EIDOS_PACK_LANG_FR
#include "packs/lang/fr.hpp"
#endif
#if EIDOS_PACK_LANG_DE
#include "packs/lang/de.hpp"
#endif
#if EIDOS_PACK_LANG_JA
#include "packs/lang/ja.hpp"
#endif
#if EIDOS_PACK_LANG_ZH
#include "packs/lang/zh.hpp"
#endif
#if EIDOS_PACK_LANG_AR
#include "packs/lang/ar.hpp"
#endif

#include <array>

namespace eidos::packs {
namespace {

constexpr std::array kToolkits = {
#if EIDOS_PACK_CSS_FRAMEWORKS
    CssFrameworksPack::descriptor(),
#endif
#if EIDOS_PACK_CSS_IN_JS
    CssInJsPack::descriptor(),
#endif
#if EIDOS_PACK_CORE_WEB
    CoreWebPack::descriptor(),
#endif
};

constexpr std::array kDefaultToolkitIds = {
#if EIDOS_PACK_CSS_FRAMEWORKS
    CssFrameworksPack::id,
#endif
#if EIDOS_PACK_CSS_IN_JS
    CssInJsPack::id,
#endif
#if EIDOS_PACK_CORE_WEB
    CoreWebPack::id,
#endif
};

constexpr std::array kLanguages = {
#if EIDOS_PACK_LANG_EN
    LangEnPack::descriptor(),
#endif
#if EIDOS_PACK_LANG_PT
    LangPtPack::descriptor(),
#endif
#if EIDOS_PACK_CURRENCY_GLOBAL
    CurrencyGlobalPack::descriptor(),
#endif
#if EIDOS_PACK_LANG_ES
    LangEsPack::descriptor(),
#endif
#if EIDOS_PACK_LANG_FR
    LangFrPack::descriptor(),
#endif
#if EIDOS_PACK_LANG_DE
    LangDePack::descriptor(),
#endif
#if EIDOS_PACK_LANG_JA
    LangJaPack::descriptor(),
#endif
#if EIDOS_PACK_LANG_ZH
    LangZhPack::descriptor(),
#endif
#if EIDOS_PACK_LANG_AR
    LangArPack::descriptor(),
#endif
};

constexpr std::array kDefaultLanguageIds = {
#if EIDOS_PACK_LANG_EN
    LangEnPack::id,
#endif
#if EIDOS_PACK_LANG_PT
    LangPtPack::id,
#endif
#if EIDOS_PACK_CURRENCY_GLOBAL
    CurrencyGlobalPack::id,
#endif
};

} // namespace

const ToolkitPack *find_toolkit_pack(std::string_view id) noexcept {
    for (const auto &p : kToolkits) {
        if (p.id == id) return &p;
    }
    return nullptr;
}

const LanguagePack *find_language_pack(std::string_view id) noexcept {
    for (const auto &p : kLanguages) {
        if (p.id == id) return &p;
    }
    return nullptr;
}

std::span<const std::string_view> default_toolkit_ids() noexcept {
    return kDefaultToolkitIds;
}

std::span<const std::string_view> default_language_ids() noexcept {
    return kDefaultLanguageIds;
}

uint32_t compute_toolkit_mask(std::span<const std::string_view> ids) noexcept {
    uint32_t mask = 0;
    for (std::string_view id : ids) {
        if (const auto *p = find_toolkit_pack(id)) {
            mask |= p->bit;
        }
    }
    return mask;
}

uint32_t compute_language_mask(std::span<const std::string_view> ids) noexcept {
    uint32_t mask = 0;
    for (std::string_view id : ids) {
        if (const auto *p = find_language_pack(id)) {
            mask |= p->bit;
        }
    }
    return mask;
}

} // namespace eidos::packs

extern "C" {

size_t eidos_pack_toolkit_count(void) {
    return eidos::packs::kDefaultToolkitIds.size();
}

const char *eidos_pack_toolkit_id(size_t index) {
    if (index >= eidos::packs::kDefaultToolkitIds.size()) {
        return nullptr;
    }
    return eidos::packs::kDefaultToolkitIds[index].data();
}

size_t eidos_pack_language_count(void) {
    return eidos::packs::kLanguages.size();
}

const char *eidos_pack_language_id(size_t index) {
    if (index >= eidos::packs::kLanguages.size()) {
        return nullptr;
    }
    return eidos::packs::kLanguages[index].id.data();
}

} // extern "C"
