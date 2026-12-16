#pragma once

#include "packs/pack_types.hpp"

#include <array>
#include <string_view>

namespace eidos::packs {

struct LangPtPack {
    static constexpr std::string_view id = "pt";
    static constexpr uint32_t bit = 1u << 1;

    static constexpr std::array<std::string_view, 2> kCurrencyPrefixes = {
        "R$", "BRL"
    };

    static constexpr std::array<std::string_view, 1> kPurchaseCues = {
        "comprar"
    };

    static constexpr LanguagePack descriptor() noexcept {
        return LanguagePack{
            .id = id,
            .bit = bit,
            .currency_prefixes = kCurrencyPrefixes,
            .purchase_cues = kPurchaseCues,
        };
    }
};

} // namespace eidos::packs
