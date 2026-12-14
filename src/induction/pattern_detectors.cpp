#include "induction/pattern_detectors.hpp"
#include "common/utf8_text.hpp"

#include <array>

namespace eidos::induction {
namespace {

using common::trim_ws;

constexpr bool is_digit(unsigned char c) noexcept {
    return c >= '0' && c <= '9';
}

bool is_iso_date_val(
    std::string_view s,
    std::string_view /*attr_name*/,
    const CompiledContext & /*ctx*/) noexcept {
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

bool is_url_val(
    std::string_view s,
    std::string_view attr_name,
    const CompiledContext & /*ctx*/) noexcept {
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

bool is_currency_val(
    std::string_view s,
    std::string_view /*attr_name*/,
    const CompiledContext &ctx) noexcept {
    if (s.empty()) {
        return false;
    }
    bool has_leading_sign = false;
    if (s.front() == '-' || s.front() == '+') {
        has_leading_sign = true;
        s.remove_prefix(1);
        s = trim_ws(s);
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
    s = trim_ws(s);
    if (!has_currency_marker) {
        for (std::string_view p : ctx.currency_prefixes) {
            if (s.ends_with(p)) {
                s.remove_suffix(p.size());
                has_currency_marker = true;
                break;
            }
        }
        s = trim_ws(s);
    }
    if (!has_currency_marker || s.empty()) {
        return false;
    }
    bool has_digit = false;
    bool seen_inner_sign = false;
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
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

bool is_number_val(
    std::string_view s,
    std::string_view /*attr_name*/,
    const CompiledContext & /*ctx*/) noexcept {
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

constexpr std::array<PatternDetectorEntry, 4> kDetectors{{
    {SlotType::URL, "url", &is_url_val},
    {SlotType::ISO_DATE, "iso_date", &is_iso_date_val},
    {SlotType::CURRENCY, "currency", &is_currency_val},
    {SlotType::NUMBER, "number", &is_number_val},
}};

} // namespace

bool matches_type_pattern(
    std::string_view trimmed_val,
    SlotType type,
    std::string_view attr_name,
    const CompiledContext &ctx) noexcept {
    if (trimmed_val.empty()) {
        return false;
    }
    for (const auto &entry : kDetectors) {
        if (entry.type == type && entry.builtin_fn(trimmed_val, attr_name, ctx)) {
            return true;
        }
    }
    const size_t idx = static_cast<size_t>(type);
    if (idx < ctx.type_pattern_matchers.size()) {
        return ctx.type_pattern_matchers[idx].matches(trimmed_val);
    }
    return false;
}

SlotType classify_value_type(
    std::string_view raw,
    std::string_view attr_name,
    const CompiledContext &ctx) noexcept {
    const std::string_view t = trim_ws(raw);
    if (t.empty()) {
        return SlotType::TEXT;
    }
    for (const auto &entry : kDetectors) {
        if (matches_type_pattern(t, entry.type, attr_name, ctx)) {
            return entry.type;
        }
    }
    return SlotType::TEXT;
}

} // namespace eidos::induction
