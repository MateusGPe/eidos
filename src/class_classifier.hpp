#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace eidos::css_heuristics {

struct ClassificationResult {
    float score = 0.0f;          // 0.0 (semantic) -> 1.0 (obfuscated)
    bool is_obfuscated = false;  // score >= threshold
    const char *reason = "semantic";
};

struct ClassifierConfig {
    float obfuscation_threshold = 0.70f;
    size_t min_hash_length = 5;
    size_t max_utility_length = 4; // Short tokens like "p-4", "flex", "btn"
    bool detect_minified = false;
    bool stylesheet_looks_minified = false;
};

namespace detail {

constexpr bool is_ascii_digit(char c) noexcept {
    return c >= '0' && c <= '9';
}

constexpr bool is_ascii_lower(char c) noexcept {
    return c >= 'a' && c <= 'z';
}

constexpr bool is_ascii_upper(char c) noexcept {
    return c >= 'A' && c <= 'Z';
}

constexpr bool is_ascii_alpha(char c) noexcept {
    return is_ascii_lower(c) || is_ascii_upper(c);
}

constexpr bool is_ascii_alnum(char c) noexcept {
    return is_ascii_alpha(c) || is_ascii_digit(c);
}

constexpr bool is_vowel(char c) noexcept {
    switch (c | 0x20) {
        case 'a':
        case 'e':
        case 'i':
        case 'o':
        case 'u':
        case 'y':
            return true;
        default:
            return false;
    }
}

constexpr bool is_hex_char(char c) noexcept {
    return is_ascii_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

constexpr bool is_base36_or_64_char(char c) noexcept {
    return is_ascii_alnum(c) || c == '_' || c == '-';
}

enum class CharClass : uint8_t { Lower, Upper, Digit, Separator, Other };

constexpr CharClass classify_char(char c) noexcept {
    if (is_ascii_lower(c)) return CharClass::Lower;
    if (is_ascii_upper(c)) return CharClass::Upper;
    if (is_ascii_digit(c)) return CharClass::Digit;
    if (c == '-' || c == '_') return CharClass::Separator;
    return CharClass::Other;
}

inline bool looks_like_hash_suffix(std::string_view s, size_t min_len) noexcept {
    if (s.size() < min_len) {
        return false;
    }
    bool has_digit = false;
    bool has_lower = false;
    bool has_upper = false;
    for (char c : s) {
        if (!is_base36_or_64_char(c)) {
            return false;
        }
        has_digit |= is_ascii_digit(c);
        has_lower |= is_ascii_lower(c);
        has_upper |= is_ascii_upper(c);
    }
    return has_digit || (has_lower && has_upper);
}

inline bool is_lowercase_word_with_trailing_digits(std::string_view s) noexcept {
    size_t i = 0;
    while (i < s.size() && is_ascii_lower(s[i])) {
        ++i;
    }
    if (i == 0 || i == s.size()) {
        return false;
    }
    while (i < s.size() && is_ascii_digit(s[i])) {
        ++i;
    }
    return i == s.size();
}

constexpr std::array<std::string_view, 30> kCommonShortSemanticTokens = {
    "row", "col", "btn", "nav", "box", "img", "hdr", "ftr",
    "tag", "tab", "bar", "top", "sub", "cta", "ico", "svg",
    "msg", "err", "ok", "id", "ui", "hd", "bd", "ft",
    "h1", "h2", "h3", "h4", "h5", "h6"
};

inline bool is_common_short_semantic(std::string_view token) noexcept {
    for (std::string_view s : kCommonShortSemanticTokens) {
        if (token == s) {
            return true;
        }
    }
    return false;
}

constexpr std::array<std::string_view, 31> kSemanticPrefixes = {
    "btn", "nav", "col-", "row", "grid", "flex", "text-", "bg-",
    "border-", "p-", "px-", "py-", "pt-", "pb-", "pl-", "pr-",
    "m-", "mx-", "my-", "mt-", "mb-", "ml-", "mr-", "w-", "h-",
    "icon", "card", "modal", "header", "footer", "sidebar"
};

inline bool is_semantic_prefix(std::string_view token) noexcept {
    for (std::string_view prefix : kSemanticPrefixes) {
        if (prefix.back() == '-') {
            if (token.starts_with(prefix)) {
                return true;
            }
        } else {
            if (token == prefix ||
                (token.starts_with(prefix) && token.size() > prefix.size() &&
                 token[prefix.size()] == '-')) {
                return true;
            }
        }
    }
    return false;
}

constexpr std::array<std::string_view, 10> kHashPrefixes = {
    "css-", "sc-", "jsx-", "emotion-", "styled-",
    "svelte-", "astro-", "jss", "makeStyles-", "data-v-"
};

// O(1) 26x26 bitmask of common English & CSS/UI semantic bigrams.
constexpr std::array<uint32_t, 26> build_bigram_mask() noexcept {
    std::array<uint32_t, 26> mask{};
    constexpr std::array<const char *, 56> kBigrams = {
        "th", "he", "in", "er", "an", "re", "on", "at",
        "en", "nd", "ti", "es", "or", "te", "of", "ed",
        "is", "it", "al", "ar", "st", "to", "nt", "ng",
        "se", "ha", "as", "ou", "io", "le", "co", "de",
        "bo", "rd", "fl", "ex", "gr", "id", "bt", "tn",
        "na", "av", "ca", "ad", "fo", "ot", "pr", "ro",
        "od", "uc", "ct", "em", "wr", "ra", "ap", "li"
    };
    for (const char *bg : kBigrams) {
        const size_t i = static_cast<size_t>(bg[0] - 'a');
        const size_t j = static_cast<size_t>(bg[1] - 'a');
        mask[i] |= (1u << j);
    }
    return mask;
}

constexpr std::array<uint32_t, 26> kBigramMask = build_bigram_mask();

constexpr bool is_common_bigram(char a, char b) noexcept {
    if (!is_ascii_lower(a) || !is_ascii_lower(b)) {
        return false;
    }
    return (kBigramMask[static_cast<size_t>(a - 'a')] &
            (1u << static_cast<size_t>(b - 'a'))) != 0;
}

inline bool has_known_hash_structure(std::string_view cls) noexcept {
    // Tailwind arbitrary value syntax e.g. w-[120px], bg-[#1a2b3c]
    const size_t lbr = cls.find('[');
    const size_t rbr = cls.rfind(']');
    if (lbr != std::string_view::npos && rbr != std::string_view::npos && lbr < rbr) {
        return true;
    }

    // Known CSS-in-JS / Bundler prefixes validated with hash suffix
    for (std::string_view prefix : kHashPrefixes) {
        if (cls.starts_with(prefix) &&
            looks_like_hash_suffix(cls.substr(prefix.size()), 4)) {
            return true;
        }
    }

    // Styled-Components v5/v6 display-name pattern: Button-sc-1q142cx-0
    if (const size_t sc_pos = cls.find("-sc-");
        sc_pos != std::string_view::npos && sc_pos > 0 &&
        looks_like_hash_suffix(cls.substr(sc_pos + 4), 4)) {
        return true;
    }

    // CSS Modules / Vanilla Extract double or triple underscore: Card_root__a7B2c, Block__Elem___Hash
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

    // Leading underscore hash token e.g. _1x9a2bc, _3xK9zQ
    if (cls[0] == '_' && looks_like_hash_suffix(cls.substr(1), 5)) {
        return true;
    }

    // Atomic Meta StyleX / Griffel: x/f + 6-8 [0-9a-z] with at least one digit (e.g. x1lliihq, f1ofq0jl)
    if (cls.size() >= 7 && cls.size() <= 9 && (cls[0] == 'x' || cls[0] == 'f')) {
        bool all_base36 = true;
        bool has_digit = false;
        for (size_t i = 1; i < cls.size(); ++i) {
            const char c = cls[i];
            if (!is_ascii_digit(c) && !is_ascii_lower(c)) {
                all_base36 = false;
                break;
            }
            has_digit |= is_ascii_digit(c);
        }
        if (all_base36 && has_digit) {
            return true;
        }
    }

    // Stitches: sx + 5-8 [0-9a-z] with at least one digit (e.g. sxrb1g9)
    if (cls.size() >= 7 && cls.size() <= 10 && cls[0] == 's' && cls[1] == 'x') {
        bool all_base36 = true;
        bool has_digit = false;
        for (size_t i = 2; i < cls.size(); ++i) {
            const char c = cls[i];
            if (!is_ascii_digit(c) && !is_ascii_lower(c)) {
                all_base36 = false;
                break;
            }
            has_digit |= is_ascii_digit(c);
        }
        if (all_base36 && has_digit) {
            return true;
        }
    }

    return false;
}

inline std::string_view strip_tailwind_variants(std::string_view cls) noexcept {
    // Strip leading variant prefixes like "hover:", "sm:", "dark:" outside brackets.
    size_t last_colon = std::string_view::npos;
    int bracket_depth = 0;
    for (size_t i = 0; i < cls.size(); ++i) {
        if (cls[i] == '[') {
            ++bracket_depth;
        } else if (cls[i] == ']' && bracket_depth > 0) {
            --bracket_depth;
        } else if (cls[i] == ':' && bracket_depth == 0) {
            last_colon = i;
        }
    }
    if (last_colon != std::string_view::npos && last_colon + 1 < cls.size()) {
        cls = cls.substr(last_colon + 1);
    }
    if (!cls.empty() && cls[0] == '!') {
        cls.remove_prefix(1);
    }
    return cls;
}

inline ClassificationResult classify_short_token(
    std::string_view cls,
    const ClassifierConfig &cfg) noexcept {
    if (!cfg.detect_minified) {
        return {0.0f, false, "short_utility"};
    }
    if (cls.size() == 1) {
        if (is_ascii_alnum(cls[0])) {
            return {0.85f, true, "minified_short"};
        }
        return {0.0f, false, "short_utility"};
    }
    if (cls.size() <= 3) {
        if (is_common_short_semantic(cls) || cls.find('-') != std::string_view::npos) {
            return {0.0f, false, "short_utility"};
        }
        bool has_digit = false;
        bool has_upper = false;
        bool has_lower = false;
        for (char c : cls) {
            has_digit |= is_ascii_digit(c);
            has_upper |= is_ascii_upper(c);
            has_lower |= is_ascii_lower(c);
        }
        if (cls[0] == '_' || has_digit || (has_upper && has_lower) ||
            (cfg.stylesheet_looks_minified && cls.size() == 2 && has_lower && !has_upper)) {
            return {0.85f, true, "minified_short"};
        }
    }
    return {0.0f, false, "short_utility"};
}

} // namespace detail

[[nodiscard]] inline ClassificationResult classify_class_name(
    std::string_view cls,
    const ClassifierConfig &cfg = {},
    uint32_t dom_occurrence_count = 0) noexcept {
    using namespace detail;

    if (cls.empty()) {
        return {0.0f, false, "empty"};
    }

    // Reject non-ASCII / raw binary tokens safely without UB in char classification.
    for (char c : cls) {
        if (static_cast<unsigned char>(c) >= 0x80) {
            return {0.0f, false, "non_ascii"};
        }
    }

    // 1. Short utility / minified token handling
    if (cls.size() <= cfg.max_utility_length) {
        return classify_short_token(cls, cfg);
    }

    // 2. Deterministic CSS-in-JS / Bundler / Structural signatures
    if (has_known_hash_structure(cls)) {
        return {0.95f, true, "known_bundler_signature"};
    }

    // Strip Tailwind modifier prefixes (e.g., "hover:", "sm:") for semantic & lexical analysis
    const std::string_view core = strip_tailwind_variants(cls);
    if (core.size() <= cfg.max_utility_length) {
        return classify_short_token(core, cfg);
    }

    // 3. Semantic prefix allow-list
    if (is_semantic_prefix(core)) {
        return {0.05f, false, "semantic_prefix"};
    }

    // 4. Single-pass lexical & statistical scan
    std::array<uint16_t, 128> freq{};
    size_t alpha_count = 0;
    size_t vowel_count = 0;
    size_t digit_count = 0;
    size_t hex_count = 0;
    size_t separator_count = 0;
    size_t digit_alpha_transitions = 0;
    size_t case_transitions = 0;
    size_t bigram_hits = 0;
    size_t max_consonant_run = 0;
    size_t current_consonant_run = 0;

    CharClass prev_type = classify_char(core[0]);
    char prev_lower = 0;

    for (size_t i = 0; i < core.size(); ++i) {
        const char c = core[i];
        freq[static_cast<uint8_t>(c)]++;

        if (is_hex_char(c)) {
            hex_count++;
        }

        const CharClass cur_type = classify_char(c);
        if (i > 0 && cur_type != prev_type &&
            cur_type != CharClass::Separator && prev_type != CharClass::Separator) {
            if (cur_type == CharClass::Digit || prev_type == CharClass::Digit) {
                digit_alpha_transitions++;
            } else {
                case_transitions++;
            }
        }
        prev_type = cur_type;

        if (cur_type == CharClass::Lower || cur_type == CharClass::Upper) {
            alpha_count++;
            const char lower_c = static_cast<char>(c | 0x20);
            if (is_vowel(lower_c)) {
                vowel_count++;
                current_consonant_run = 0;
            } else {
                current_consonant_run++;
                max_consonant_run = std::max(max_consonant_run, current_consonant_run);
            }

            if (prev_lower != 0 && is_common_bigram(prev_lower, lower_c)) {
                bigram_hits++;
            }
            prev_lower = lower_c;
        } else {
            if (cur_type == CharClass::Digit) digit_count++;
            if (cur_type == CharClass::Separator) separator_count++;
            current_consonant_run = 0;
            prev_lower = 0;
        }
    }

    // 5. Compute Shannon Entropy & Normalized Entropy
    float entropy = 0.0f;
    const float inv_len = 1.0f / static_cast<float>(core.size());
    for (uint16_t count : freq) {
        if (count > 0) {
            const float p = static_cast<float>(count) * inv_len;
            entropy -= p * std::log2(p);
        }
    }
    const float max_possible_entropy = std::log2(static_cast<float>(core.size()));
    const float norm_entropy = (max_possible_entropy > 0.0f) ? (entropy / max_possible_entropy) : 0.0f;

    // 6. Weighted Heuristic Scoring
    float score = 0.0f;

    // Pure hex hash (e.g., "a8f92c1b")
    if (hex_count == core.size() && core.size() >= cfg.min_hash_length) {
        score += 0.65f;
    }

    // High character diversity / Base62 randomness (length-normalized for 6-7 char hashes)
    if (core.size() >= 6 && separator_count == 0 && entropy >= 2.35f && norm_entropy > 0.88f) {
        score += 0.35f;
    }

    // Erratic transitions: digit-alpha interleaving or non-linguistic case shifts
    if (digit_alpha_transitions >= 2 && separator_count == 0) {
        score += 0.35f;
    } else if (case_transitions >= 3 && bigram_hits == 0 && core.size() <= 14) {
        score += 0.35f;
    } else if (digit_alpha_transitions >= 1 && digit_count > 0 && separator_count == 0 && bigram_hits == 0) {
        score += 0.20f;
    }

    // Vowel starvation or unnatural consonant clusters
    if (alpha_count >= 5) {
        const float vowel_ratio = static_cast<float>(vowel_count) / static_cast<float>(alpha_count);
        if (vowel_ratio < 0.15f || max_consonant_run >= 5) {
            score += 0.25f;
        }
        if (bigram_hits == 0) {
            score += 0.20f;
        }
    }

    // Semantic separators (BEM / kebab-case / snake_case) reduce likelihood
    if (separator_count >= 2 && digit_alpha_transitions == 0) {
        score -= 0.25f;
    }

    // Optional DOM frequency signal: singleton classes skew higher, repeated classes lower
    if (dom_occurrence_count == 1 && score >= 0.45f) {
        score += 0.15f;
    } else if (dom_occurrence_count >= 5) {
        score -= 0.15f;
    }

    score = std::clamp(score, 0.0f, 1.0f);
    return {
        score,
        score >= cfg.obfuscation_threshold,
        score >= cfg.obfuscation_threshold ? "statistical_hash_match" : "semantic"
    };
}

} // namespace eidos::css_heuristics
