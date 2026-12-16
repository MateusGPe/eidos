#pragma once

#include "packs/pack_types.hpp"

#include <array>
#include <string_view>

namespace eidos::packs {

struct LangZhPack {
    static constexpr std::string_view id = "zh";
    static constexpr uint32_t bit = 1u << 7;

    static constexpr std::array<std::string_view, 3> kCurrencyPrefixes = {
        "\xC2\xA5", "\xEF\xBF\xA5", "CNY" // ¥ ￥ CNY
    };

    static constexpr std::array<std::string_view, 4> kPurchaseCues = {
        "\xE8\xB4\xAD\xE4\xB9\xB0",             // 购买
        "\xE8\xB4\xAD\xE7\x89\xA9\xE8\xBD\xA6", // 购物车
        "\xE4\xBB\xB7\xE6\xA0\xBC",             // 价格
        "\xE4\xB8\x8B\xE5\x8D\x95"              // 下单
    };

    static constexpr std::array<std::string_view, 3> kNonPriceNumberExclusions = {
        "\xE8\xAF\x84\xE4\xBB\xB7", // 评价
        "\xE6\x95\xB0\xE9\x87\x8F", // 数量
        "\xE5\xBA\x93\xE5\xAD\x98"  // 库存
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
