#pragma once

#include "packs/pack_types.hpp"

#include <array>
#include <string_view>

namespace eidos::packs {

struct LangJaPack {
    static constexpr std::string_view id = "ja";
    static constexpr uint32_t bit = 1u << 6;

    static constexpr std::array<std::string_view, 4> kCurrencyPrefixes = {
        "\xC2\xA5", "\xEF\xBF\xA5", "JPY", "\xE5\x86\x86" // ¥ ￥ JPY 円
    };

    static constexpr std::array<std::string_view, 4> kPurchaseCues = {
        "\xE8\xB3\xBC\xE5\x85\xA5",             // 購入
        "\xE3\x82\xAB\xE3\x83\xBC\xE3\x83\x88", // カート
        "\xE6\xB3\xA8\xE6\x96\x87",             // 注文
        "\xE4\xBE\xA1\xE6\xA0\xBC"              // 価格
    };

    static constexpr std::array<std::string_view, 4> kNonPriceNumberExclusions = {
        "\xE3\x83\xAC\xE3\x83\x93\xE3\x83\xA5\xE3\x83\xBC", // レビュー
        "\xE8\xA9\x95\xE4\xBE\xA1",                         // 評価
        "\xE4\xBB\xB6",                                     // 件
        "\xE7\x82\xB9"                                      // 点
    };

    static constexpr std::array<std::pair<std::string_view, std::string_view>, 6> kTagSlotNames = {{
        {"h1", "title"}, {"h2", "title"}, {"h3", "title"},
        {"a", "link"}, {"img", "image"}, {"p", "description"}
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
