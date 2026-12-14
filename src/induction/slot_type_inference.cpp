#include "classifier.hpp"
#include "induction/slot_naming.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <vector>

namespace eidos {
namespace {

using induction::trim_ascii;

bool is_digit(unsigned char c) noexcept {
    return c >= '0' && c <= '9';
}

bool is_iso_date_val(std::string_view raw) noexcept {
    const std::string_view s = trim_ascii(raw);
    if (s.size() < 10) {
        return false;
    }
    for (size_t i : {0, 1, 2, 3, 5, 6, 8, 9}) {
        if (!is_digit(static_cast<unsigned char>(s[i]))) {
            return false;
        }
    }
    if (s[4] != '-' || s[7] != '-') {
        return false;
    }
    const int year = (s[0] - '0') * 1000 + (s[1] - '0') * 100 + (s[2] - '0') * 10 + (s[3] - '0');
    const int month = (s[5] - '0') * 10 + (s[6] - '0');
    const int day = (s[8] - '0') * 10 + (s[9] - '0');
    if (month < 1 || month > 12 || day < 1) {
        return false;
    }
    static constexpr std::array<int, 12> kDaysInMonth{
        31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31
    };
    int max_day = kDaysInMonth[static_cast<size_t>(month - 1)];
    if (month == 2 && ((year % 4 == 0 && year % 100 != 0) || (year % 400 == 0))) {
        max_day = 29;
    }
    if (day > max_day) {
        return false;
    }
    if (s.size() == 10) {
        return true;
    }
    return s[10] == 'T' || s[10] == 't' || s[10] == ' ';
}

bool is_url_val(std::string_view raw, std::string_view attr_name) noexcept {
    const std::string_view s = trim_ascii(raw);
    if (s.empty()) {
        return false;
    }
    if (attr_name == "href" || attr_name == "src" || attr_name == "srcset" || attr_name == "action") {
        return true;
    }
    return s.starts_with("http://") || s.starts_with("https://") ||
           s.starts_with("//") || s.starts_with("/") ||
           s.starts_with("./") || s.starts_with("../") ||
           s.starts_with("mailto:") || s.starts_with("tel:");
}

bool is_currency_val(std::string_view raw, const CompiledContext &ctx) noexcept {
    std::string_view s = trim_ascii(raw);
    if (s.empty()) {
        return false;
    }
    bool has_leading_sign = false;
    if (s.front() == '-' || s.front() == '+') {
        has_leading_sign = true;
        s.remove_prefix(1);
        s = trim_ascii(s);
        if (s.empty()) {
            return false;
        }
    }
    bool has_currency_marker = false;
    for (std::string_view p : ctx.currency_prefixes) {
        if (s.starts_with(p)) {
            s.remove_prefix(p.size());
            has_currency_marker = true;
            break;
        }
    }
    s = trim_ascii(s);
    if (!has_currency_marker) {
        for (std::string_view p : ctx.currency_prefixes) {
            if (s.ends_with(p)) {
                s.remove_suffix(p.size());
                has_currency_marker = true;
                break;
            }
        }
        s = trim_ascii(s);
    }
    if (!has_currency_marker || s.empty()) {
        return false;
    }
    bool has_digit = false;
    bool seen_inner_sign = false;
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (is_digit(c)) {
            has_digit = true;
        } else if (c == '-' || c == '+') {
            if (has_leading_sign || seen_inner_sign || i != 0) {
                return false;
            }
            seen_inner_sign = true;
        } else if (c != '.' && c != ',' && c != ' ') {
            return false;
        }
    }
    return has_digit;
}

bool is_number_val(std::string_view raw) noexcept {
    std::string_view s = trim_ascii(raw);
    if (s.empty()) {
        return false;
    }
    if (s.front() == '+' || s.front() == '-') {
        s.remove_prefix(1);
    }
    if (!s.empty() && s.back() == '%') {
        s.remove_suffix(1);
    }
    if (s.empty()) {
        return false;
    }
    bool has_digit = false;
    for (unsigned char c : s) {
        if (is_digit(c)) {
            has_digit = true;
        } else if (c != '.' && c != ',') {
            return false;
        }
    }
    return has_digit;
}

bool is_currency_prefix_token(std::string_view tok, const CompiledContext &ctx) noexcept {
    return CompiledContext::has_exact(ctx.currency_prefixes, tok);
}

struct TokenSpan {
    size_t start;
    size_t end;
    std::string_view text;
};

std::vector<TokenSpan> tokenize_ws(std::string_view s) {
    std::vector<TokenSpan> out;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) {
            ++i;
        }
        if (i >= s.size()) break;
        const size_t st = i;
        while (i < s.size() && !std::isspace(static_cast<unsigned char>(s[i]))) {
            ++i;
        }
        out.push_back({st, i, s.substr(st, i - st)});
    }
    return out;
}

} // namespace

float compute_normalized_entropy(std::span<const std::string> values) {
    const size_t n = values.size();
    if (n <= 1) {
        return 0.0f;
    }
    std::unordered_map<std::string_view, size_t> counts;
    counts.reserve(n);
    for (const auto &v : values) {
        counts[v] += 1;
    }
    if (counts.size() <= 1) {
        return 0.0f;
    }
    double h = 0.0;
    const double dn = static_cast<double>(n);
    for (const auto &[_, c] : counts) {
        const double p = static_cast<double>(c) / dn;
        h -= p * std::log2(p);
    }
    const double max_h = std::log2(dn);
    if (max_h <= 0.0) {
        return 0.0f;
    }
    return static_cast<float>(std::clamp(h / max_h, 0.0, 1.0));
}

SlotType infer_slot_type(
    std::span<const std::string> values,
    std::string_view attr_name,
    const CompiledContext &ctx) {
    size_t non_empty = 0;
    size_t currency_cnt = 0;
    size_t date_cnt = 0;
    size_t url_cnt = 0;
    size_t num_cnt = 0;

    for (const auto &v : values) {
        const std::string_view t = trim_ascii(v);
        if (t.empty()) {
            continue;
        }
        ++non_empty;
        if (is_url_val(t, attr_name)) {
            ++url_cnt;
        } else if (is_iso_date_val(t)) {
            ++date_cnt;
        } else if (is_currency_val(t, ctx)) {
            ++currency_cnt;
        } else if (is_number_val(t)) {
            ++num_cnt;
        }
    }

    if (non_empty == 0) {
        return SlotType::TEXT;
    }
    auto meets = [&](size_t cnt) noexcept {
        return static_cast<double>(cnt) >=
               static_cast<double>(non_empty) * static_cast<double>(ctx.type_inference_min_ratio) - 1e-9;
    };
    if (meets(url_cnt)) return SlotType::URL;
    if (meets(date_cnt)) return SlotType::ISO_DATE;
    if (meets(currency_cnt)) return SlotType::CURRENCY;
    if (meets(num_cnt)) return SlotType::NUMBER;
    return SlotType::TEXT;
}

bool value_matches_slot_type(
    std::string_view value,
    SlotType expected_type,
    std::string_view attr_name,
    const CompiledContext &ctx) noexcept {
    const std::string_view t = trim_ascii(value);
    if (t.empty()) {
        return false;
    }
    switch (expected_type) {
        case SlotType::TEXT:
        case SlotType::CLASS_LIST:
            return true;
        case SlotType::URL:
            return is_url_val(t, attr_name);
        case SlotType::ISO_DATE:
            return is_iso_date_val(t);
        case SlotType::CURRENCY:
            return is_currency_val(t, ctx);
        case SlotType::NUMBER:
            return is_number_val(t);
    }
    return true;
}

std::pair<std::string, std::string> compute_token_lcs_affixes(
    std::span<const std::string> values,
    const CompiledContext &ctx) {
    if (values.size() < 2) {
        return {};
    }
    std::vector<std::vector<TokenSpan>> all_toks;
    all_toks.reserve(values.size());
    size_t min_tok_count = std::numeric_limits<size_t>::max();
    for (const auto &v : values) {
        auto toks = tokenize_ws(v);
        if (toks.size() < 2) {
            return {};
        }
        min_tok_count = std::min(min_tok_count, toks.size());
        all_toks.push_back(std::move(toks));
    }

    size_t prefix_toks = 0;
    while (prefix_toks + 1 < min_tok_count) {
        const std::string_view ref = all_toks[0][prefix_toks].text;
        bool all_eq = true;
        for (size_t i = 1; i < all_toks.size(); ++i) {
            if (all_toks[i][prefix_toks].text != ref) {
                all_eq = false;
                break;
            }
        }
        if (!all_eq) break;
        if (is_currency_prefix_token(ref, ctx)) break;
        ++prefix_toks;
    }

    size_t suffix_toks = 0;
    while (prefix_toks + suffix_toks + 1 < min_tok_count) {
        const std::string_view ref = all_toks[0][all_toks[0].size() - 1 - suffix_toks].text;
        bool all_eq = true;
        for (size_t i = 1; i < all_toks.size(); ++i) {
            const auto &tv = all_toks[i];
            if (tv[tv.size() - 1 - suffix_toks].text != ref) {
                all_eq = false;
                break;
            }
        }
        if (!all_eq) break;
        ++suffix_toks;
    }

    if (prefix_toks == 0 && suffix_toks == 0) {
        return {};
    }

    std::string prefix;
    if (prefix_toks > 0) {
        const size_t core_start = all_toks[0][prefix_toks].start;
        prefix = values[0].substr(0, core_start);
        for (size_t i = 1; i < values.size(); ++i) {
            if (std::string_view(values[i]).substr(0, prefix.size()) != prefix) {
                prefix.clear();
                break;
            }
        }
    }

    std::string suffix;
    if (suffix_toks > 0) {
        const size_t sfx_idx = all_toks[0].size() - suffix_toks;
        const size_t core_end = all_toks[0][sfx_idx - 1].end;
        suffix = values[0].substr(core_end);
        for (size_t i = 1; i < values.size(); ++i) {
            const std::string_view sv(values[i]);
            if (sv.size() < suffix.size() || sv.substr(sv.size() - suffix.size()) != suffix) {
                suffix.clear();
                break;
            }
        }
    }
    return {std::move(prefix), std::move(suffix)};
}

void strip_text_affixes(
    std::string &text,
    std::string_view prefix,
    std::string_view suffix) noexcept {
    if (!prefix.empty() && text.size() > prefix.size() &&
        std::string_view(text).starts_with(prefix)) {
        text.erase(0, prefix.size());
    }
    if (!suffix.empty() && text.size() > suffix.size() &&
        std::string_view(text).ends_with(suffix)) {
        text.erase(text.size() - suffix.size());
    }
}

std::string_view slot_type_name(SlotType t) noexcept {
    switch (t) {
        case SlotType::TEXT:       return "TEXT";
        case SlotType::NUMBER:     return "NUMBER";
        case SlotType::CURRENCY:   return "CURRENCY";
        case SlotType::URL:        return "URL";
        case SlotType::ISO_DATE:   return "ISO_DATE";
        case SlotType::CLASS_LIST: return "CLASS_LIST";
    }
    return "TEXT";
}

} // namespace eidos
