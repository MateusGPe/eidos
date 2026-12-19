#include "eval/value_normalizer.hpp"
#include "common/json_escape.hpp"
#include "common/phone_metadata.hpp"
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

bool iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (common::ascii_tolower(static_cast<unsigned char>(a[i])) !=
            common::ascii_tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

bool istarts_with(std::string_view s, std::string_view prefix) noexcept {
    return s.size() >= prefix.size() && iequals(s.substr(0, prefix.size()), prefix);
}

bool has_valid_thousands_grouping(std::string_view s, char sep) noexcept {
    size_t group_len = 0;
    bool first_group = true;
    bool seen_sep = false;
    for (char c : s) {
        if (c == sep) {
            if (group_len == 0 || (first_group ? (group_len > 3) : (group_len != 3))) {
                return false;
            }
            first_group = false;
            seen_sep = true;
            group_len = 0;
        } else if (is_ascii_digit(c)) {
            ++group_len;
        } else {
            return false;
        }
    }
    return seen_sep && group_len == 3;
}

bool try_parse_number_clean(
    std::string_view s,
    std::string &clean_num,
    const CompiledContext *ctx = nullptr) {
    s = trim_ascii_view(s);
    if (s.empty()) return false;

    // Split optional scientific exponent before mantissa separator parsing
    std::string_view exp_part;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == 'e' || s[i] == 'E') {
            exp_part = s.substr(i);
            s = s.substr(0, i);
            break;
        }
    }
    if (s.empty()) return false;

    clean_num.clear();
    size_t i = 0;
    if (s[i] == '+' || s[i] == '-') {
        if (s[i] == '-') clean_num.push_back('-');
        ++i;
    }
    const std::string_view mant = s.substr(i);
    if (mant.empty()) return false;

    char dec_sep = (ctx != nullptr) ? ctx->decimal_separator : '\0';
    char thou_sep = (ctx != nullptr) ? ctx->thousands_separator : '\0';

    if (dec_sep != '\0') {
        // Explicit locale context: if only a single '.' appears with !=3 trailing
        // digits (e.g. "1.23" under de-DE), treat it as a decimal point.
        if (thou_sep == '.' && mant.find(dec_sep) == std::string_view::npos) {
            const size_t dot_pos = mant.find('.');
            if (dot_pos != std::string_view::npos && mant.find('.', dot_pos + 1) == std::string_view::npos) {
                const size_t rem = mant.size() - dot_pos - 1;
                if (rem > 0 && rem != 3) {
                    dec_sep = '.';
                    thou_sep = '\0';
                }
            }
        }
    } else {
        size_t n_dot = 0;
        size_t n_comma = 0;
        size_t last_dot = 0;
        size_t last_comma = 0;
        for (size_t k = 0; k < mant.size(); ++k) {
            const char c = mant[k];
            if (c == '.') {
                ++n_dot;
                last_dot = k;
            } else if (c == ',') {
                ++n_comma;
                last_comma = k;
            } else if (!is_ascii_digit(c)) {
                return false;
            }
        }
        if (n_dot > 0 && n_comma > 0) {
            if (last_comma > last_dot) {
                dec_sep = ',';
                thou_sep = '.';
            } else {
                dec_sep = '.';
                thou_sep = ',';
            }
        } else if (n_dot > 1) {
            return false;
        } else if (n_comma > 1) {
            if (!has_valid_thousands_grouping(mant, ',')) return false;
            thou_sep = ',';
        } else if (n_dot == 1) {
            dec_sep = '.';
        } else if (n_comma == 1) {
            if (last_comma == 0) return false;
            const size_t rem = mant.size() - last_comma - 1;
            if (rem > 0 && rem <= 2) {
                dec_sep = ',';
            } else {
                thou_sep = ',';
            }
        }
    }

    bool seen_digit = false;
    bool seen_dot = false;
    for (char c : mant) {
        if (is_ascii_digit(c)) {
            seen_digit = true;
            clean_num.push_back(c);
        } else if (c == dec_sep && dec_sep != '\0') {
            if (seen_dot) return false;
            seen_dot = true;
            clean_num.push_back('.');
        } else if (c != thou_sep || thou_sep == '\0') {
            return false;
        }
    }
    if (!seen_digit) return false;

    if (!exp_part.empty()) {
        if (exp_part.size() < 2) return false;
        clean_num.push_back('e');
        size_t ei = 1;
        if (exp_part[ei] == '+' || exp_part[ei] == '-') {
            clean_num.push_back(exp_part[ei]);
            ++ei;
        }
        if (ei >= exp_part.size()) return false;
        for (; ei < exp_part.size(); ++ei) {
            if (!is_ascii_digit(exp_part[ei])) return false;
            clean_num.push_back(exp_part[ei]);
        }
    }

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

bool try_parse_currency(
    std::string_view raw,
    std::string &clean_num,
    std::string_view &iso_code,
    const CompiledContext *ctx) {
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
    return try_parse_number_clean(s, clean_num, ctx);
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
    if (clean_num.find('.') != std::string_view::npos &&
        clean_num.find('e') == std::string_view::npos &&
        clean_num.find('E') == std::string_view::npos) {
        while (clean_num.size() > 1 && clean_num.back() == '0') {
            clean_num.remove_suffix(1);
        }
        if (clean_num.back() == '.') {
            clean_num.remove_suffix(1);
        }
    }
    out.append(clean_num);
}

void append_double_json(std::string &out, double val) {
    common::append_double_c(out, val);
}

bool try_normalize_phone(std::string_view raw, const CompiledContext *ctx, std::string &out) {
    std::string_view s = trim_ascii_view(raw);
    if (istarts_with(s, "tel:")) {
        s.remove_prefix(4);
        s = trim_ascii_view(s);
    }
    if (s.empty()) return false;
    const bool has_plus = (s.front() == '+');
    std::string digits;
    digits.reserve(16);
    for (char c : s) {
        if (is_ascii_digit(c)) {
            digits.push_back(c);
        }
    }
    if (digits.size() < 7 || digits.size() > 15) return false;
    if (has_plus) {
        out.clear();
        out.push_back('+');
        out.append(digits);
        return true;
    }
    const std::string_view region = (ctx != nullptr && !ctx->default_phone_country.empty())
        ? ctx->default_phone_country
        : std::string_view("US");
    const auto *meta = common::phone_detail::find_country_by_region(region);
    if (meta != nullptr) {
        std::string_view nat = digits;
        if (!meta->national_prefix.empty() && nat.starts_with(meta->national_prefix)) {
            const size_t stripped = nat.size() - meta->national_prefix.size();
            if (stripped < 32 && (meta->length_bitmask & (1u << stripped)) != 0) {
                nat.remove_prefix(meta->national_prefix.size());
            }
        }
        out.clear();
        out.push_back('+');
        out.append(std::to_string(meta->calling_code));
        out.append(nat);
        return true;
    }
    return false;
}

bool try_normalize_email(std::string_view raw, std::string &out) {
    std::string_view s = trim_ascii_view(raw);
    if (istarts_with(s, "mailto:")) {
        s.remove_prefix(7);
        const size_t q = s.find('?');
        if (q != std::string_view::npos) s = s.substr(0, q);
        s = trim_ascii_view(s);
    }
    if (s.find('@') == std::string_view::npos) return false;
    out.clear();
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(common::ascii_tolower(c)));
    }
    return true;
}

bool try_normalize_uuid(std::string_view raw, std::string &out) {
    const std::string_view s = trim_ascii_view(raw);
    if (s.size() != 36) return false;
    out.clear();
    out.reserve(36);
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(common::ascii_tolower(c)));
    }
    return true;
}

bool try_normalize_boolean(std::string_view raw, bool &val) noexcept {
    const std::string_view s = trim_ascii_view(raw);
    if (iequals(s, "true") || iequals(s, "yes") || iequals(s, "on")) {
        val = true;
        return true;
    }
    if (iequals(s, "false") || iequals(s, "no") || iequals(s, "off")) {
        val = false;
        return true;
    }
    return false;
}

bool try_normalize_percentage(
    std::string_view raw,
    std::string &clean_num,
    const CompiledContext *ctx) {
    std::string_view s = trim_ascii_view(raw);
    if (s.size() < 2 || s.back() != '%') return false;
    s.remove_suffix(1);
    return try_parse_number_clean(s, clean_num, ctx);
}

bool try_normalize_quantity(
    std::string_view raw,
    std::string &clean_num,
    std::string_view &unit,
    const CompiledContext *ctx) {
    const std::string_view s = trim_ascii_view(raw);
    size_t i = 0;
    if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
    bool has_digit = false;
    while (i < s.size()) {
        const char c = s[i];
        if (is_ascii_digit(c)) {
            has_digit = true;
            ++i;
        } else if (c == '.' || c == ',') {
            ++i;
        } else if ((c == 'e' || c == 'E') && has_digit && i + 1 < s.size() &&
                   (is_ascii_digit(s[i + 1]) || s[i + 1] == '+' || s[i + 1] == '-')) {
            ++i;
            if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
        } else {
            break;
        }
    }
    if (!has_digit || i == 0 || i >= s.size()) return false;
    unit = trim_ascii_view(s.substr(i));
    if (unit.empty()) return false;
    return try_parse_number_clean(s.substr(0, i), clean_num, ctx);
}

double duration_unit_multiplier(std::string_view u) noexcept {
    if (iequals(u, "ms")) return 0.001;
    if (iequals(u, "s") || iequals(u, "sec") || iequals(u, "secs") ||
        iequals(u, "second") || iequals(u, "seconds")) return 1.0;
    if (u == "m" || iequals(u, "min") || iequals(u, "mins") ||
        iequals(u, "minute") || iequals(u, "minutes")) return 60.0;
    if (iequals(u, "h") || iequals(u, "hr") || iequals(u, "hrs") ||
        iequals(u, "hour") || iequals(u, "hours")) return 3600.0;
    if (iequals(u, "d") || iequals(u, "day") || iequals(u, "days")) return 86400.0;
    if (iequals(u, "w") || iequals(u, "wk") || iequals(u, "wks") ||
        iequals(u, "week") || iequals(u, "weeks")) return 604800.0;
    return -1.0;
}

bool try_normalize_duration(std::string_view raw, double &out_seconds, const CompiledContext *ctx) {
    const std::string_view s = trim_ascii_view(raw);
    if (s.empty()) return false;

    if (s.find(':') != std::string_view::npos) {
        double parts[3]{0.0, 0.0, 0.0};
        int count = 0;
        size_t i = 0;
        while (i < s.size()) {
            if (count >= 3) return false;
            const size_t colon = s.find(':', i);
            const std::string_view seg = (colon == std::string_view::npos) ? s.substr(i) : s.substr(i, colon - i);
            double v = 0.0;
            if (!common::parse_double_c(seg, v) || v < 0.0) return false;
            parts[count++] = v;
            if (colon == std::string_view::npos) break;
            i = colon + 1;
        }
        if (count == 2) {
            out_seconds = parts[0] * 60.0 + parts[1];
            return true;
        }
        if (count == 3) {
            out_seconds = parts[0] * 3600.0 + parts[1] * 60.0 + parts[2];
            return true;
        }
        return false;
    }

    double total = 0.0;
    int tokens = 0;
    size_t i = 0;
    std::string clean_num;
    while (i < s.size()) {
        while (i < s.size() && s[i] == ' ') ++i;
        if (i >= s.size()) break;
        const size_t nstart = i;
        while (i < s.size() && (is_ascii_digit(s[i]) || s[i] == '.' || s[i] == ',')) ++i;
        if (i == nstart || !try_parse_number_clean(s.substr(nstart, i - nstart), clean_num, ctx)) {
            return false;
        }
        double num_val = 0.0;
        if (!common::parse_double_c(clean_num, num_val)) return false;
        while (i < s.size() && s[i] == ' ') ++i;
        const size_t ustart = i;
        while (i < s.size() && ((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z'))) ++i;
        const double mult = duration_unit_multiplier(s.substr(ustart, i - ustart));
        if (mult < 0.0) return false;
        total += num_val * mult;
        ++tokens;
    }
    if (tokens == 0) return false;
    out_seconds = total;
    return true;
}

bool parse_geo_component(std::string_view s, char pos_hemi, char neg_hemi, double &out_val) {
    s = trim_ascii_view(s);
    if (s.empty()) return false;
    double sign = 1.0;
    const unsigned char last_up = common::ascii_toupper(static_cast<unsigned char>(s.back()));
    if (last_up == static_cast<unsigned char>(pos_hemi)) {
        s.remove_suffix(1);
        s = trim_ascii_view(s);
    } else if (last_up == static_cast<unsigned char>(neg_hemi)) {
        sign = -1.0;
        s.remove_suffix(1);
        s = trim_ascii_view(s);
    }
    if (s.ends_with("\xC2\xB0")) {
        s.remove_suffix(2);
        s = trim_ascii_view(s);
    }
    double val = 0.0;
    if (!common::parse_double_c(s, val)) return false;
    out_val = (sign < 0.0 && val >= 0.0) ? -val : val;
    return true;
}

bool try_normalize_geo_coords(std::string_view raw, double &lat, double &lon) {
    const std::string_view s = trim_ascii_view(raw);
    const size_t comma = s.find(',');
    if (comma == std::string_view::npos) return false;
    return parse_geo_component(s.substr(0, comma), 'N', 'S', lat) &&
           parse_geo_component(s.substr(comma + 1), 'E', 'W', lon);
}

} // namespace

void append_normalized_json_value(
    std::string &out,
    std::string_view raw,
    SlotType slot_type,
    std::string_view base_url,
    const CompiledContext *ctx) {
#if !EIDOS_HAS_VALUE_NORMALIZATION
    (void)slot_type;
    (void)base_url;
    (void)ctx;
    append_json_escaped(out, raw);
#else
    std::string scratch;
    switch (slot_type) {
    case SlotType::NUMBER:
        if (try_parse_number_clean(raw, scratch, ctx)) {
            append_clean_json_number(out, scratch);
            return;
        }
        break;
    case SlotType::CURRENCY: {
        std::string_view iso;
        if (try_parse_currency(raw, scratch, iso, ctx)) {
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
    case SlotType::PHONE:
        if (try_normalize_phone(raw, ctx, scratch)) {
            append_json_escaped(out, scratch);
            return;
        }
        break;
    case SlotType::EMAIL:
        if (try_normalize_email(raw, scratch)) {
            append_json_escaped(out, scratch);
            return;
        }
        break;
    case SlotType::QUANTITY: {
        std::string_view unit;
        if (try_normalize_quantity(raw, scratch, unit, ctx)) {
            out.append("{\"value\":");
            append_clean_json_number(out, scratch);
            out.append(",\"unit\":");
            append_json_escaped(out, unit);
            out.push_back('}');
            return;
        }
        break;
    }
    case SlotType::DURATION: {
        double secs = 0.0;
        if (try_normalize_duration(raw, secs, ctx)) {
            append_double_json(out, secs);
            return;
        }
        break;
    }
    case SlotType::BOOLEAN: {
        bool b = false;
        if (try_normalize_boolean(raw, b)) {
            out.append(b ? "true" : "false");
            return;
        }
        break;
    }
    case SlotType::PERCENTAGE:
        if (try_normalize_percentage(raw, scratch, ctx)) {
            append_clean_json_number(out, scratch);
            return;
        }
        break;
    case SlotType::IP_ADDRESS:
        append_json_escaped(out, trim_ascii_view(raw));
        return;
    case SlotType::UUID:
        if (try_normalize_uuid(raw, scratch)) {
            append_json_escaped(out, scratch);
            return;
        }
        break;
    case SlotType::GEO_COORDS: {
        double lat = 0.0;
        double lon = 0.0;
        if (try_normalize_geo_coords(raw, lat, lon)) {
            out.append("{\"lat\":");
            append_double_json(out, lat);
            out.append(",\"lon\":");
            append_double_json(out, lon);
            out.push_back('}');
            return;
        }
        break;
    }
    case SlotType::TEXT:
        break;
    }
    append_json_escaped(out, raw);
#endif
}

} // namespace eidos::eval
