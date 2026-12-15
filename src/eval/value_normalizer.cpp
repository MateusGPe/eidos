#include "eval/value_normalizer.hpp"
#include "common/json_escape.hpp"
#include "common/portability.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace eidos::eval {
namespace {

using common::append_json_escaped;

constexpr bool is_ascii_digit(char c) noexcept {
    return c >= '0' && c <= '9';
}

constexpr bool is_ascii_upper(char c) noexcept {
    return c >= 'A' && c <= 'Z';
}

std::string_view trim_ascii_view(std::string_view s) noexcept {
    while (!s.empty() && common::ascii_isspace(static_cast<unsigned char>(s.front()))) {
        s.remove_prefix(1);
    }
    while (!s.empty() && common::ascii_isspace(static_cast<unsigned char>(s.back()))) {
        s.remove_suffix(1);
    }
    return s;
}

bool try_parse_number_clean(std::string_view s, std::string &clean_num) {
    s = trim_ascii_view(s);
    if (s.empty()) return false;

    clean_num.clear();
    size_t i = 0;
    if (s[i] == '+' || s[i] == '-') {
        if (s[i] == '-') clean_num.push_back('-');
        ++i;
    }

    bool seen_digit = false;
    bool seen_dot = false;
    for (; i < s.size(); ++i) {
        const char c = s[i];
        if (is_ascii_digit(c)) {
            seen_digit = true;
            clean_num.push_back(c);
        } else if (c == '.') {
            if (seen_dot) return false;
            seen_dot = true;
            clean_num.push_back('.');
        } else if (c == ',') {
            // Treat comma as thousands separator if followed by 3 digits, or decimal if 1-2 digits at end and no dot
            if (!seen_digit) return false;
            const size_t rem = s.size() - i - 1;
            if (!seen_dot && rem > 0 && rem <= 2 &&
                std::all_of(s.begin() + static_cast<ptrdiff_t>(i + 1), s.end(), is_ascii_digit)) {
                seen_dot = true;
                clean_num.push_back('.');
            }
            // Otherwise skip thousands separator
        } else {
            return false;
        }
    }
    if (!seen_digit) return false;

    double val = 0.0;
    return common::parse_double_c(clean_num, val);
}

struct CurrencySymbol {
    std::string_view sym;
    std::string_view code;
};

constexpr std::array<CurrencySymbol, 8> kCurrencySymbols{{
    {"R$", "BRL"},
    {"US$", "USD"},
    {"CA$", "CAD"},
    {"A$", "AUD"},
    {"$", "USD"},
    {"\xE2\x82\xAC", "EUR"}, // €
    {"\xC2\xA3", "GBP"},     // £
    {"\xC2\xA5", "JPY"},     // ¥
}};

bool try_parse_currency(std::string_view raw, std::string &clean_num, std::string_view &iso_code) {
    std::string_view s = trim_ascii_view(raw);
    if (s.empty()) return false;

    iso_code = "";
    for (const auto &cs : kCurrencySymbols) {
        if (s.starts_with(cs.sym)) {
            iso_code = cs.code;
            s.remove_prefix(cs.sym.size());
            break;
        }
    }
    if (iso_code.empty()) {
        // Check leading 3-letter uppercase ISO code (e.g. "USD 199.00")
        if (s.size() >= 4 && is_ascii_upper(s[0]) && is_ascii_upper(s[1]) &&
            is_ascii_upper(s[2]) && common::ascii_isspace(static_cast<unsigned char>(s[3]))) {
            iso_code = s.substr(0, 3);
            s.remove_prefix(4);
        } else if (s.size() >= 4 && is_ascii_upper(s[s.size() - 3]) &&
                   is_ascii_upper(s[s.size() - 2]) && is_ascii_upper(s[s.size() - 1]) &&
                   common::ascii_isspace(static_cast<unsigned char>(s[s.size() - 4]))) {
            iso_code = s.substr(s.size() - 3);
            s.remove_suffix(4);
        }
    }
    s = trim_ascii_view(s);
    if (!try_parse_number_clean(s, clean_num)) {
        return false;
    }
    return true;
}

bool try_normalize_iso_date(std::string_view raw, std::string &out_date) {
    const std::string_view s = trim_ascii_view(raw);
    if (s.size() < 10) return false;
    for (size_t i : {size_t{0}, size_t{1}, size_t{2}, size_t{3}, size_t{5}, size_t{6}, size_t{8}, size_t{9}}) {
        if (!is_ascii_digit(s[i])) return false;
    }
    if ((s[4] != '-' && s[4] != '/') || s[7] != s[4]) return false;
    out_date.assign(s);
    out_date[4] = '-';
    out_date[7] = '-';
    return true;
}

void resolve_url(std::string_view raw, std::string_view base_url, std::string &out) {
    const std::string_view u = trim_ascii_view(raw);
    out.clear();
    if (u.empty() || base_url.empty()) {
        out.assign(u);
        return;
    }
    // Already has scheme (e.g. http:, https:, mailto:)
    const size_t colon = u.find(':');
    const size_t slash = u.find('/');
    if (colon != std::string_view::npos && (slash == std::string_view::npos || colon < slash)) {
        out.assign(u);
        return;
    }
    const size_t scheme_end = base_url.find("://");
    if (scheme_end == std::string_view::npos) {
        out.assign(u);
        return;
    }
    const std::string_view scheme = base_url.substr(0, scheme_end);
    if (u.starts_with("//")) {
        out.append(scheme);
        out.push_back(':');
        out.append(u);
        return;
    }
    const size_t auth_start = scheme_end + 3;
    const size_t path_start = base_url.find('/', auth_start);
    const std::string_view origin = (path_start == std::string_view::npos)
        ? base_url
        : base_url.substr(0, path_start);

    if (u.starts_with("/")) {
        out.append(origin);
        out.append(u);
        return;
    }
    if (path_start == std::string_view::npos) {
        out.append(origin);
        out.push_back('/');
        out.append(u);
        return;
    }
    const std::string_view base_path = base_url.substr(path_start);
    const size_t last_slash = base_path.rfind('/');
    out.append(origin);
    out.append(base_path.substr(0, last_slash + 1));
    out.append(u);
}

void append_clean_json_number(std::string &out, std::string_view clean_num) {
    // Strip trailing ".00" / trailing fractional zeros only if desired? Keep exact parsed representation:
    // JSON requires leading digit before dot; std::from_chars already validated it.
    if (clean_num.find('.') != std::string_view::npos) {
        while (clean_num.size() > 1 && clean_num.back() == '0') {
            clean_num.remove_suffix(1);
        }
        if (clean_num.back() == '.') {
            clean_num.remove_suffix(1);
        }
    }
    out.append(clean_num);
}

} // namespace

void append_normalized_json_value(
    std::string &out,
    std::string_view raw,
    SlotType slot_type,
    std::string_view base_url) {
#if !EIDOS_HAS_VALUE_NORMALIZATION
    (void)slot_type;
    (void)base_url;
    append_json_escaped(out, raw);
#else
    std::string scratch;
    switch (slot_type) {
    case SlotType::NUMBER:
        if (try_parse_number_clean(raw, scratch)) {
            append_clean_json_number(out, scratch);
            return;
        }
        break;
    case SlotType::CURRENCY: {
        std::string_view iso;
        if (try_parse_currency(raw, scratch, iso)) {
            out.append("{\"amount\":");
            append_clean_json_number(out, scratch);
            out.append(",\"currency\":");
            if (iso.empty()) {
                out.append("null");
            } else {
                append_json_escaped(out, iso);
            }
            out.push_back('}');
            return;
        }
        break;
    }
    case SlotType::ISO_DATE:
        if (try_normalize_iso_date(raw, scratch)) {
            append_json_escaped(out, scratch);
            return;
        }
        break;
    case SlotType::URL:
        resolve_url(raw, base_url, scratch);
        append_json_escaped(out, scratch);
        return;
    case SlotType::CLASS_LIST: {
        out.push_back('[');
        bool first = true;
        size_t i = 0;
        while (i < raw.size()) {
            while (i < raw.size() && common::ascii_isspace(static_cast<unsigned char>(raw[i]))) ++i;
            const size_t start = i;
            while (i < raw.size() && !common::ascii_isspace(static_cast<unsigned char>(raw[i]))) ++i;
            if (i > start) {
                if (!first) out.push_back(',');
                first = false;
                append_json_escaped(out, raw.substr(start, i - start));
            }
        }
        out.push_back(']');
        return;
    }
    case SlotType::TEXT:
        break;
    }
    append_json_escaped(out, raw);
#endif
}

} // namespace eidos::eval
