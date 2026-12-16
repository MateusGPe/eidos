#pragma once

#include "packs/pack_types.hpp"

#include <array>
#include <string_view>

namespace eidos::packs {

struct LangFrPack {
    static constexpr std::string_view id = "fr";
    static constexpr uint32_t bit = 1u << 4;

    static constexpr std::array<std::string_view, 2> kCurrencyPrefixes = {
        "\xE2\x82\xAC", "EUR" // € EUR
    };

    static constexpr std::array<std::string_view, 5> kPurchaseCues = {
        "acheter", "panier", "prix", "ajouter au panier", "boutique"
    };

    static constexpr std::array<std::string_view, 5> kNonPriceNumberExclusions = {
        "avis", "\xC3\xA9toiles", "note", "quantit\xC3\xA9", "stock"
    };

    static constexpr std::array<std::pair<std::string_view, std::string_view>, 8> kTagSlotNames = {{
        {"h1", "titre"}, {"h2", "titre"}, {"h3", "titre"},
        {"a", "lien"}, {"img", "image"}, {"time", "date"},
        {"li", "element"}, {"p", "description"}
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
