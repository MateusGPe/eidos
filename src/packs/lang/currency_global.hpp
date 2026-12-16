#pragma once

#include "packs/pack_types.hpp"

#include <array>
#include <string_view>

namespace eidos::packs {

struct CurrencyGlobalPack {
    static constexpr std::string_view id = "currency_global";
    static constexpr uint32_t bit = 1u << 2;

    static constexpr std::array<std::string_view, 10> kCurrencyPrefixes = {
        "$", "\xE2\x82\xAC", "\xC2\xA3", "\xC2\xA5", "\xE2\x82\xB9",
        "USD", "EUR", "GBP", "JPY", "CAD"
    };

    static constexpr LanguagePack descriptor() noexcept {
        return LanguagePack{
            .id = id,
            .bit = bit,
            .currency_prefixes = kCurrencyPrefixes,
        };
    }
};

} // namespace eidos::packs
