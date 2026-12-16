#pragma once

#include "packs/pack_types.hpp"

#include <array>
#include <string_view>

namespace eidos::packs {

struct LangDePack {
    static constexpr std::string_view id = "de";
    static constexpr uint32_t bit = 1u << 5;

    static constexpr std::array<std::string_view, 2> kCurrencyPrefixes = {
        "\xE2\x82\xAC", "EUR" // € EUR
    };

    static constexpr std::array<std::string_view, 5> kPurchaseCues = {
        "kaufen", "warenkorb", "preis", "in den warenkorb", "shop"
    };

    static constexpr std::array<std::string_view, 5> kNonPriceNumberExclusions = {
        "bewertung", "sterne", "rezension", "menge", "lager"
    };

    static constexpr std::array<std::pair<std::string_view, std::string_view>, 8> kTagSlotNames = {{
        {"h1", "titel"}, {"h2", "titel"}, {"h3", "titel"},
        {"a", "link"}, {"img", "bild"}, {"time", "datum"},
        {"li", "eintrag"}, {"p", "beschreibung"}
    }};

    static constexpr LanguagePack descriptor() noexcept {
        return LanguagePack{
            .id = id,
            .bit = bit,
            .currency_prefixes = kCurrencyPrefixes,
            .purchase_cues = kPurchaseCues,
            .non_price_number_exclusions = kNonPriceNumberExclusions,
            .tag_slot_names = kTagSlotNames,
        };
    }
};

} // namespace eidos::packs
