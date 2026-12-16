#pragma once

#include <array>
#include <string_view>

namespace eidos::packs {

struct AtomicCssFramework {
    static constexpr std::array<std::string_view, 32> kGenericClasses = {
        "db", "di", "dib", "dn", "dt", "dtc", "df",
        "fl", "fr", "fn", "cf",
        "relative", "absolute", "fixed", "static",
        "overflow-hidden", "truncate",
        "ttu", "ttl", "ttc", "tc", "tl", "tr", "tj",
        "fw1", "fw2", "fw3", "fw4", "fw5", "fw6", "fw7", "fw8"
    };

    static constexpr std::array<std::string_view, 8> kUtilityClassPrefixes = {
        "w-", "h-", "mw-", "mh-", "lh-", "bg-", "b--", "o-"
    };

    static constexpr std::array<std::string_view, 1> kCssHashPrefixes = {
        "___"
    };

    static inline std::string_view strip_variants(std::string_view cls) noexcept {
        return cls;
    }

    static inline bool is_utility_class(std::string_view lower_cls) noexcept {
        // Tachyons spacing: (p|m)(a|h|v|t|b|l|r)[0-7]
        if (lower_cls.size() == 3 &&
            (lower_cls[0] == 'p' || lower_cls[0] == 'm') &&
            (lower_cls[2] >= '0' && lower_cls[2] <= '7')) {
            const char dir = lower_cls[1];
            if (dir == 'a' || dir == 'h' || dir == 'v' ||
                dir == 't' || dir == 'b' || dir == 'l' || dir == 'r') {
                return true;
            }
        }
        // Tachyons font scale f1..f7, border radius br0..br4, border width bw0..bw5
        if (lower_cls.size() == 2 && lower_cls[0] == 'f' &&
            lower_cls[1] >= '1' && lower_cls[1] <= '7') {
            return true;
        }
        if (lower_cls.size() == 3 && lower_cls[0] == 'b') {
            if (lower_cls[1] == 'r' && lower_cls[2] >= '0' && lower_cls[2] <= '4') {
                return true;
            }
            if (lower_cls[1] == 'w' && lower_cls[2] >= '0' && lower_cls[2] <= '5') {
                return true;
            }
        }
        return lower_cls.starts_with("w-") || lower_cls.starts_with("h-") ||
               lower_cls.starts_with("mw-") || lower_cls.starts_with("mh-") ||
               lower_cls.starts_with("lh-") || lower_cls.starts_with("b--") ||
               lower_cls.starts_with("o-");
    }

    /// Matches Meta StyleX (x[a-z0-9]{6,7} with >=1 digit) and Fluent Griffel (___[a-zA-Z0-9]{7}).
    static inline bool is_known_hash(std::string_view cls) noexcept {
        // Fluent UI Griffel: ___ + 7 alphanumeric chars
        if (cls.size() == 10 && cls.starts_with("___")) {
            for (size_t i = 3; i < 10; ++i) {
                const char c = cls[i];
                const bool is_alnum = (c >= 'a' && c <= 'z') ||
                                      (c >= 'A' && c <= 'Z') ||
                                      (c >= '0' && c <= '9');
                if (!is_alnum) {
                    return false;
                }
            }
            return true;
        }
        // Meta StyleX: x + 6 or 7 lowercase base36 chars containing at least one digit
        if ((cls.size() == 7 || cls.size() == 8) && cls[0] == 'x') {
            bool has_digit = false;
            for (size_t i = 1; i < cls.size(); ++i) {
                const char c = cls[i];
                if (c >= '0' && c <= '9') {
                    has_digit = true;
                } else if (c < 'a' || c > 'z') {
                    return false;
                }
            }
            return has_digit;
        }
        return false;
    }
};

} // namespace eidos::packs
