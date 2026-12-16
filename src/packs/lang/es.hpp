#pragma once

#include "packs/pack_types.hpp"

#include <array>
#include <string_view>

namespace eidos::packs {

struct LangEsPack {
    static constexpr std::string_view id = "es";
    static constexpr uint32_t bit = 1u << 3;

    static constexpr std::array<std::string_view, 2> kCurrencyPrefixes = {
        "\xE2\x82\xAC", "EUR" // € EUR — ES uses euro; LatAm handled by currency_global
    };

    static constexpr std::array<std::string_view, 5> kPurchaseCues = {
        "comprar", "carrito", "precio", "a\xC3\xB1" "adir al carrito", "tienda"
    };

    static constexpr std::array<std::string_view, 5> kNonPriceNumberExclusions = {
        "valoraci\xC3\xB3n", "estrellas", "rese\xC3\xB1" "a", "cantidad", "stock"
    };

    static constexpr std::array<std::pair<std::string_view, std::string_view>, 8> kTagSlotNames = {{
        {"h1", "titulo"}, {"h2", "titulo"}, {"h3", "titulo"},
        {"a", "enlace"}, {"img", "imagen"}, {"time", "fecha"},
        {"li", "elemento"}, {"p", "descripcion"}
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
