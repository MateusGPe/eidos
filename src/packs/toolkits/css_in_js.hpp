#pragma once

#include "packs/pack_types.hpp"

#include <array>
#include <string_view>

namespace eidos::packs {

struct CssInJsPack {
    static constexpr std::string_view id = "css_in_js";
    static constexpr uint32_t bit = 1u << 1;

    static constexpr std::array<std::string_view, 10> kCssHashPrefixes = {
        "css-", "sc-", "jsx-", "emotion-", "styled-",
        "svelte-", "astro-", "jss", "makeStyles-", "data-v-"
    };

    static constexpr ToolkitPack descriptor() noexcept {
        return ToolkitPack{
            .id = id,
            .bit = bit,
            .css_hash_prefixes = kCssHashPrefixes,
        };
    }

    static inline std::string_view strip_variants(std::string_view cls) noexcept {
        return cls;
    }

    static inline bool is_utility_class(std::string_view /*lower_cls*/) noexcept {
        return false;
    }

    static inline bool is_known_hash(std::string_view cls) noexcept {
        auto is_digit = [](char c) noexcept { return c >= '0' && c <= '9'; };
        auto is_lower = [](char c) noexcept { return c >= 'a' && c <= 'z'; };
        auto is_upper = [](char c) noexcept { return c >= 'A' && c <= 'Z'; };
        auto is_base36_or_64 = [&](char c) noexcept {
            return is_lower(c) || is_upper(c) || is_digit(c) || c == '_' || c == '-';
        };

        auto looks_like_hash_suffix = [&](std::string_view s, size_t min_len) noexcept {
            if (s.size() < min_len) return false;
            bool has_digit = false;
            bool has_lower = false;
            bool has_upper = false;
            for (char c : s) {
                if (!is_base36_or_64(c)) return false;
                has_digit |= is_digit(c);
                has_lower |= is_lower(c);
                has_upper |= is_upper(c);
            }
            return has_digit || (has_lower && has_upper);
        };

        auto is_base36_with_digit = [&](std::string_view s) noexcept {
            bool has_digit = false;
            for (char c : s) {
                if (!is_digit(c) && !is_lower(c)) return false;
                has_digit |= is_digit(c);
            }
            return has_digit;
        };

        auto is_lowercase_word_with_trailing_digits = [&](std::string_view s) noexcept {
            size_t i = 0;
            while (i < s.size() && is_lower(s[i])) ++i;
            if (i == 0 || i == s.size()) return false;
            while (i < s.size() && is_digit(s[i])) ++i;
            return i == s.size();
        };

        // Styled-Components v5/v6 display-name pattern: Button-sc-1q142cx-0
        if (cls.size() >= 9) {
            if (const size_t sc_pos = cls.find("-sc-");
                sc_pos != std::string_view::npos && sc_pos > 0 &&
                looks_like_hash_suffix(cls.substr(sc_pos + 4), 4)) {
                return true;
            }
        }

        // CSS Modules / Vanilla Extract double or triple underscore: Card_root__a7B2c
        if (cls.size() >= 7) {
            if (const size_t dunder = cls.rfind("__");
                dunder != std::string_view::npos && dunder > 0) {
                std::string_view suffix = cls.substr(dunder + 2);
                if (!suffix.empty() && suffix[0] == '_') {
                    suffix.remove_prefix(1);
                }
                if (looks_like_hash_suffix(suffix, 4) &&
                    !is_lowercase_word_with_trailing_digits(suffix)) {
                    return true;
                }
            }
        }

        // Leading underscore hash token e.g. _1x9a2bc, _3xK9zQ
        if (cls.size() >= 6 && cls[0] == '_' && cls[1] != '_' &&
            looks_like_hash_suffix(cls.substr(1), 5)) {
            return true;
        }

        // Atomic Meta StyleX / Griffel: x/f + 6-8 [0-9a-z] with at least one digit
        if (cls.size() >= 7 && cls.size() <= 9 && (cls[0] == 'x' || cls[0] == 'f') &&
            is_base36_with_digit(cls.substr(1))) {
            return true;
        }

        // Stitches: sx + 5-8 [0-9a-z] with at least one digit
        if (cls.size() >= 7 && cls.size() <= 10 && cls.starts_with("sx") &&
            is_base36_with_digit(cls.substr(2))) {
            return true;
        }

        return false;
    }
};

} // namespace eidos::packs
