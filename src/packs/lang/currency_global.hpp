#pragma once

#include "packs/pack_types.hpp"

#include <array>
#include <string_view>

namespace eidos::packs {

struct CurrencyGlobalPack {
    static constexpr std::string_view id = "currency_global";
    static constexpr uint32_t bit = 1u << 2;

    // Ordered: glyphs first (common in DOM text), then ISO codes (common in
    // data-attrs / JSON-LD / aria labels). Keep glyphs and their ISO codes
    // adjacent so prefix scans hit early.
    static constexpr std::array<std::string_view, 73> kCurrencyPrefixes = {
        // --- Major glyphs ---
        "$", "\xE2\x82\xAC", "\xC2\xA3", "\xC2\xA5", "\xE2\x82\xB9",  // $ € £ ¥ ₹
        "\xE2\x82\xA9", "\xE2\x82\xBD", "\xE2\x82\xA6", "\xE2\x82\xBA", // ₩ ₽ ₦ ₺
        "\xE2\x82\xAA", "\xE2\x82\xAB", "\xE2\x82\xB4", "\xE2\x82\xB5", // ₪ ₫ ₴ ₵
        "\xE0\xB8\xBF", "\xE2\x82\xB1", "\xE2\x82\xB2",                 // ฿ ₱ ₲
        "\xE2\x82\xA8", "\xE2\x82\xAD",                                 // ₨ ₭
        "\xE3\x83\xBC",                                                 // ー (JPY katakana)
        "\xE5\x86\x86",                                                 // 円 (JPY han)

        // --- ISO 4217 codes (alphabetical) ---
        "AED", "ARS", "AUD", "BGN", "BRL", "CAD", "CHF", "CLP", "CNY",
        "COP", "CZK", "DKK", "EGP", "EUR", "GBP", "HKD", "HRK", "HUF",
        "IDR", "ILS", "INR", "ISK", "JPY", "KRW", "MAD", "MXN", "MYR",
        "NGN", "NOK", "NZD", "PEN", "PHP", "PKR", "PLN", "RON", "RUB",
        "SAR", "SEK", "SGD", "THB", "TRY", "TWD", "UAH", "USD", "VND",
        "ZAR",

        // --- Region-qualified glyph forms ---
        "R$", "C$", "A$", "HK$", "NT$", "S$", "NZ$",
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
