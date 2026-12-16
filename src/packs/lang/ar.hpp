#pragma once

#include "packs/pack_types.hpp"

#include <array>
#include <string_view>

namespace eidos::packs {

struct LangArPack {
    static constexpr std::string_view id = "ar";
    static constexpr uint32_t bit = 1u << 8;

    static constexpr std::array<std::string_view, 4> kCurrencyPrefixes = {
        "\xD8\xAC.\xD9\x85", // ج.م (EGP glyph)
        "SAR", "AED", "EGP"
    };

    static constexpr std::array<std::string_view, 4> kPurchaseCues = {
        "\xD8\xB4\xD8\xB1\xD8\xA7\xD8\xA1", // شراء
        "\xD8\xB3\xD9\x84\xD8\xA9",         // سلة
        "\xD8\xB3\xD8\xB9\xD8\xB1",         // سعر
        "\xD8\xB7\xD9\x84\xD8\xA8"          // طلب
    };

    static constexpr std::array<std::string_view, 3> kNonPriceNumberExclusions = {
        "\xD8\xAA\xD9\x82\xD9\x8A\xD9\x8A\xD9\x85", // تقييم
        "\xD8\xB9\xD8\xAF\xD8\xAF",                 // عدد
        "\xD9\x85\xD8\xAE\xD8\xB2\xD9\x88\xD9\x86"  // مخزون
    };

    static constexpr LanguagePack descriptor() noexcept {
        return LanguagePack{
            .id = id,
            .bit = bit,
            .currency_prefixes = kCurrencyPrefixes,
            .purchase_cues = kPurchaseCues,
            .non_price_number_exclusions = kNonPriceNumberExclusions,
        };
    }
};

} // namespace eidos::packs
