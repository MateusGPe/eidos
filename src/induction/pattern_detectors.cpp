#include "induction/pattern_detectors.hpp"
#include "common/html_attrs.hpp"
#include "common/phone_metadata.hpp"
#include "common/portability.hpp"
#include "common/utf8_text.hpp"

#include <algorithm>
#include <array>
#include <charconv>

namespace eidos::induction {
namespace {

using common::ascii_tolower;
using common::trim_ws;

constexpr bool is_digit(unsigned char c) noexcept {
    return c >= '0' && c <= '9';
}

constexpr bool is_hex(unsigned char c) noexcept {
    return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

constexpr bool is_alpha(unsigned char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (ascii_tolower(static_cast<unsigned char>(a[i])) !=
            ascii_tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

bool istarts_with(std::string_view s, std::string_view prefix) noexcept {
    return s.size() >= prefix.size() && iequals(s.substr(0, prefix.size()), prefix);
}

bool is_number_core(std::string_view s, const CompiledContext &ctx) noexcept {
    if (s.empty()) return false;
    if (s.front() == '+' || s.front() == '-') {
        s.remove_prefix(1);
    }
    if (s.empty()) return false;

    // Split optional scientific exponent: e/E[+-]?digits
    size_t exp_pos = std::string_view::npos;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == 'e' || s[i] == 'E') {
            exp_pos = i;
            break;
        }
    }
    if (exp_pos != std::string_view::npos) {
        std::string_view exp_part = s.substr(exp_pos + 1);
        s = s.substr(0, exp_pos);
        if (s.empty() || exp_part.empty()) return false;
        if (exp_part.front() == '+' || exp_part.front() == '-') {
            exp_part.remove_prefix(1);
        }
        if (exp_part.empty()) return false;
        for (unsigned char c : exp_part) {
            if (!is_digit(c)) return false;
        }
    }

    const char dec = ctx.decimal_separator;
    const char thou = ctx.thousands_separator;
    bool has_digit = false;
    bool seen_dec = false;
    for (unsigned char c : s) {
        if (is_digit(c)) {
            has_digit = true;
        } else if (dec != '\0') {
            if (static_cast<char>(c) == dec) {
                if (seen_dec) return false;
                seen_dec = true;
            } else if (static_cast<char>(c) != thou) {
                return false;
            }
        } else if (c != '.' && c != ',') {
            return false;
        }
    }
    return has_digit;
}

bool is_uuid_val(
    std::string_view s,
    std::string_view /*attr_name*/,
    const CompiledContext & /*ctx*/) noexcept {
    if (s.size() != 36) return false;
    for (size_t i = 0; i < 36; ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (s[i] != '-') return false;
        } else if (!is_hex(static_cast<unsigned char>(s[i]))) {
            return false;
        }
    }
    return true;
}

bool is_ipv4(std::string_view s) noexcept {
    int parts = 0;
    size_t i = 0;
    while (i < s.size()) {
        if (parts >= 4) return false;
        const size_t start = i;
        int val = 0;
        while (i < s.size() && s[i] != '.') {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            if (!is_digit(c)) return false;
            val = val * 10 + (c - '0');
            if (val > 255) return false;
            ++i;
        }
        const size_t len = i - start;
        if (len == 0 || len > 3) return false;
        if (len > 1 && s[start] == '0') return false;
        ++parts;
        if (i < s.size()) {
            if (s[i] != '.') return false;
            ++i;
            if (i == s.size()) return false; // trailing dot
        }
    }
    return parts == 4;
}

bool is_ipv6(std::string_view s) noexcept {
    if (s.size() < 2 || s.find(':') == std::string_view::npos) return false;
    bool seen_double_colon = false;
    int groups = 0;
    size_t i = 0;
    while (i < s.size()) {
        if (s[i] == ':') {
            if (i + 1 < s.size() && s[i + 1] == ':') {
                if (seen_double_colon) return false;
                seen_double_colon = true;
                i += 2;
                if (i == s.size()) break;
                continue;
            }
            if (i == 0) return false; // single leading ':'
            ++i;
            if (i == s.size()) return false; // single trailing ':'
            continue;
        }
        const size_t start = i;
        while (i < s.size() && s[i] != ':') {
            if (!is_hex(static_cast<unsigned char>(s[i]))) return false;
            ++i;
        }
        const size_t len = i - start;
        if (len == 0 || len > 4) return false;
        ++groups;
        if (groups > 8) return false;
    }
    return seen_double_colon ? (groups < 8) : (groups == 8);
}

bool is_ip_address_val(
    std::string_view s,
    std::string_view /*attr_name*/,
    const CompiledContext & /*ctx*/) noexcept {
    return is_ipv4(s) || is_ipv6(s);
}

bool parse_geo_coord_part(
    std::string_view s,
    double max_abs,
    char pos_hemi,
    char neg_hemi,
    bool &has_cue) noexcept {
    s = trim_ws(s);
    if (s.empty()) return false;

    int hemi_sign = 0;
    const unsigned char last_u = static_cast<unsigned char>(s.back());
    const unsigned char last_up = common::ascii_toupper(last_u);
    if (last_up == static_cast<unsigned char>(pos_hemi)) {
        hemi_sign = 1;
        has_cue = true;
        s.remove_suffix(1);
        s = trim_ws(s);
    } else if (last_up == static_cast<unsigned char>(neg_hemi)) {
        hemi_sign = -1;
        has_cue = true;
        s.remove_suffix(1);
        s = trim_ws(s);
    }

    // Strip UTF-8 degree sign U+00B0 (\xC2\xB0)
    if (s.ends_with("\xC2\xB0")) {
        has_cue = true;
        s.remove_suffix(2);
        s = trim_ws(s);
    }
    if (s.empty()) return false;
    if (s.find('.') != std::string_view::npos) {
        has_cue = true;
    }

    if (hemi_sign != 0 && (s.front() == '+' || s.front() == '-')) {
        return false; // don't mix sign and N/S/E/W
    }
    double val = 0.0;
    const char *begin = s.data();
    if (*begin == '+') ++begin;
    const char *end = s.data() + s.size();
    auto [ptr, ec] = std::from_chars(begin, end, val);
    if (ec != std::errc{} || ptr != end) return false;
    return val >= -max_abs && val <= max_abs;
}

bool is_geo_coords_val(
    std::string_view s,
    std::string_view /*attr_name*/,
    const CompiledContext & /*ctx*/) noexcept {
    const size_t comma = s.find(',');
    if (comma == std::string_view::npos) return false;
    if (s.find(',', comma + 1) != std::string_view::npos) return false;
    bool has_cue = false;
    const bool ok_lat = parse_geo_coord_part(s.substr(0, comma), 90.0, 'N', 'S', has_cue);
    const bool ok_lon = parse_geo_coord_part(s.substr(comma + 1), 180.0, 'E', 'W', has_cue);
    return ok_lat && ok_lon && has_cue;
}

bool is_email_val(
    std::string_view s,
    std::string_view /*attr_name*/,
    const CompiledContext & /*ctx*/) noexcept {
    if (istarts_with(s, "mailto:")) {
        s.remove_prefix(7);
        const size_t q = s.find('?');
        if (q != std::string_view::npos) s = s.substr(0, q);
        s = trim_ws(s);
    }
    const size_t at = s.find('@');
    if (at == std::string_view::npos || at == 0 || at + 3 >= s.size()) return false;
    if (s.find('@', at + 1) != std::string_view::npos) return false;

    const std::string_view local = s.substr(0, at);
    const std::string_view domain = s.substr(at + 1);
    for (unsigned char c : local) {
        if (c <= ' ' || c == '<' || c == '>' || c == ',' || c == ';') return false;
    }
    const size_t dot = domain.rfind('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 2 >= domain.size()) return false;
    for (size_t i = 0; i < domain.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(domain[i]);
        if (is_alpha(c) || is_digit(c) || c == '-' || c == '.') {
            if (c == '.' && (i == 0 || i + 1 == domain.size() || domain[i - 1] == '.')) {
                return false;
            }
        } else {
            return false;
        }
    }
    for (size_t i = dot + 1; i < domain.size(); ++i) {
        if (!is_alpha(static_cast<unsigned char>(domain[i]))) return false;
    }
    return true;
}

bool phone_length_matches_mask(uint32_t mask, size_t len) noexcept {
    return len < 32 && ((mask & (1u << len)) != 0);
}

bool is_phone_val(
    std::string_view s,
    std::string_view attr_name,
    const CompiledContext &ctx) noexcept {
    bool has_tel_cue = false;
    if (istarts_with(s, "tel:")) {
        s.remove_prefix(4);
        s = trim_ws(s);
        has_tel_cue = true;
    }
    if (s.empty()) return false;

    const bool has_tel_attr = iequals(attr_name, "tel") || iequals(attr_name, "phone");
    bool has_formatting_cue = has_tel_cue || has_tel_attr;
    bool has_plus = false;
    if (s.front() == '+') {
        has_plus = true;
        has_formatting_cue = true;
    } else if (s.front() != '(' && !is_digit(static_cast<unsigned char>(s.front()))) {
        return false;
    }

    char digits[20];
    size_t digit_count = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (is_digit(c)) {
            if (digit_count >= 16) return false;
            digits[digit_count++] = static_cast<char>(c);
        } else if (c == '+' && i == 0) {
            // handled
        } else if (c == ' ' || c == '-' || c == '(' || c == ')' || c == '.') {
            has_formatting_cue = true;
        } else {
            return false;
        }
    }

    if (!has_formatting_cue || digit_count < 7 || digit_count > 15) {
        return false;
    }

    if (has_plus) {
        // Try 1-, 2-, 3-digit calling codes against phone_metadata.hpp
        for (size_t cc_len = 1; cc_len <= 3 && cc_len < digit_count; ++cc_len) {
            uint16_t cc = 0;
            for (size_t j = 0; j < cc_len; ++j) {
                cc = static_cast<uint16_t>(cc * 10 + (digits[j] - '0'));
            }
            const auto span = common::phone_detail::find_countries_by_calling_code(cc);
            if (!span.empty()) {
                const size_t nat_len = digit_count - cc_len;
                for (const auto &idx : span) {
                    const auto &meta = common::phone_detail::kCountriesByRegion[idx.country_index];
                    if (phone_length_matches_mask(meta.length_bitmask, nat_len)) {
                        return true;
                    }
                }
            }
        }
        return false;
    }

    const auto *meta = common::phone_detail::find_country_by_region(ctx.default_phone_country);
    if (meta != nullptr) {
        if (phone_length_matches_mask(meta->length_bitmask, digit_count)) {
            return true;
        }
        if (!meta->national_prefix.empty() &&
            std::string_view(digits, digit_count).starts_with(meta->national_prefix)) {
            const size_t stripped_len = digit_count - meta->national_prefix.size();
            if (phone_length_matches_mask(meta->length_bitmask, stripped_len)) {
                return true;
            }
        }
        return false;
    }
    return true;
}

bool is_iso_date_val(
    std::string_view s,
    std::string_view /*attr_name*/,
    const CompiledContext & /*ctx*/) noexcept {
    if (s.size() < 10) return false;
    for (size_t i : {size_t{0}, size_t{1}, size_t{2}, size_t{3}, size_t{5}, size_t{6}, size_t{8}, size_t{9}}) {
        if (!is_digit(static_cast<unsigned char>(s[i]))) return false;
    }
    if (s[4] != '-' || s[7] != '-') return false;
    const int year = (s[0] - '0') * 1000 + (s[1] - '0') * 100 + (s[2] - '0') * 10 + (s[3] - '0');
    const int month = (s[5] - '0') * 10 + (s[6] - '0');
    const int day = (s[8] - '0') * 10 + (s[9] - '0');
    if (month < 1 || month > 12 || day < 1) return false;
    static constexpr std::array<int, 12> kDaysInMonth{
        31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31
    };
    int max_day = kDaysInMonth[static_cast<size_t>(month - 1)];
    if (month == 2 && ((year % 4 == 0 && year % 100 != 0) || (year % 400 == 0))) {
        max_day = 29;
    }
    if (day > max_day) return false;
    if (s.size() == 10) return true;
    return s[10] == 'T' || s[10] == 't' || s[10] == ' ';
}

bool is_url_val(
    std::string_view s,
    std::string_view attr_name,
    const CompiledContext & /*ctx*/) noexcept {
    if (s.empty()) return false;
    if (common::is_url_attr(attr_name)) return true;
    return s.starts_with("http://") || s.starts_with("https://") ||
           s.starts_with("//") || s.starts_with("/") ||
           s.starts_with("./") || s.starts_with("../");
}

bool is_currency_val(
    std::string_view s,
    std::string_view /*attr_name*/,
    const CompiledContext &ctx) noexcept {
    if (s.empty()) return false;
    bool has_leading_sign = false;
    if (s.front() == '-' || s.front() == '+') {
        has_leading_sign = true;
        s.remove_prefix(1);
        s = trim_ws(s);
        if (s.empty()) return false;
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
    if (!has_currency_marker || s.empty()) return false;
    bool has_digit = false;
    bool seen_inner_sign = false;
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (is_digit(c)) {
            has_digit = true;
        } else if (c == '-' || c == '+') {
            if (has_leading_sign || seen_inner_sign || i != 0) return false;
            seen_inner_sign = true;
        } else if (c != '.' && c != ',' && c != ' ') {
            return false;
        }
    }
    return has_digit;
}

bool is_percentage_val(
    std::string_view s,
    std::string_view /*attr_name*/,
    const CompiledContext &ctx) noexcept {
    if (s.size() < 2 || s.back() != '%') return false;
    s.remove_suffix(1);
    s = trim_ws(s);
    return is_number_core(s, ctx);
}

bool is_clock_duration(std::string_view s) noexcept {
    int parts[3]{0, 0, 0};
    int count = 0;
    size_t i = 0;
    while (i < s.size()) {
        if (count >= 3) return false;
        const size_t start = i;
        int val = 0;
        while (i < s.size() && is_digit(static_cast<unsigned char>(s[i]))) {
            val = val * 10 + (s[i] - '0');
            if (val > 9999) return false;
            ++i;
        }
        if (i == start) return false;
        parts[count++] = val;
        if (i < s.size() && s[i] == '.' && count == 2 + (s.find(':', s.find(':') + 1) != std::string_view::npos ? 1 : 0)) {
            ++i;
            const size_t fstart = i;
            while (i < s.size() && is_digit(static_cast<unsigned char>(s[i]))) ++i;
            if (i == fstart) return false;
        }
        if (i < s.size()) {
            if (s[i] != ':') return false;
            ++i;
            if (i == s.size()) return false;
        }
    }
    if (count < 2) return false;
    if (count == 2) return parts[1] < 60;
    return parts[1] < 60 && parts[2] < 60;
}

bool is_duration_unit(std::string_view u, bool allow_bare_m) noexcept {
    if (u == "m") return allow_bare_m;
    if (u == "s" || u == "h" || u == "d" || u == "w") return true;
    return iequals(u, "ms") || iequals(u, "sec") || iequals(u, "secs") ||
           iequals(u, "second") || iequals(u, "seconds") ||
           iequals(u, "min") || iequals(u, "mins") || iequals(u, "minute") || iequals(u, "minutes") ||
           iequals(u, "hr") || iequals(u, "hrs") || iequals(u, "hour") || iequals(u, "hours") ||
           iequals(u, "day") || iequals(u, "days") ||
           iequals(u, "wk") || iequals(u, "wks") || iequals(u, "week") || iequals(u, "weeks");
}

bool is_duration_val(
    std::string_view s,
    std::string_view /*attr_name*/,
    const CompiledContext &ctx) noexcept {
    if (is_clock_duration(s)) return true;

    // Parse 1+ "<number>[ ]<unit>" components
    int tokens = 0;
    bool has_non_m_unit = false;
    bool has_bare_m = false;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && s[i] == ' ') ++i;
        if (i >= s.size()) break;
        const size_t num_start = i;
        while (i < s.size() && (is_digit(static_cast<unsigned char>(s[i])) || s[i] == '.' || s[i] == ',')) {
            ++i;
        }
        if (i == num_start || !is_number_core(s.substr(num_start, i - num_start), ctx)) {
            return false;
        }
        while (i < s.size() && s[i] == ' ') ++i;
        const size_t unit_start = i;
        while (i < s.size() && is_alpha(static_cast<unsigned char>(s[i]))) {
            ++i;
        }
        if (i == unit_start) return false;
        const std::string_view u = s.substr(unit_start, i - unit_start);
        if (!is_duration_unit(u, true)) return false;
        if (u == "m") has_bare_m = true;
        else has_non_m_unit = true;
        ++tokens;
    }
    if (tokens == 0) return false;
    // Standalone "10m" / "10 m" is QUANTITY (meters), not DURATION.
    return !(has_bare_m && !has_non_m_unit && tokens == 1);
}

bool is_known_quantity_unit(std::string_view u) noexcept {
    // Sorted ASCII exact table of common SI base/derived, digital, rate, and imperial units.
    static constexpr std::array<std::string_view, 86> kExactUnits{{
        "A", "B", "Bq", "C", "F", "GB", "GHz", "Gbps", "GiB", "Gy", "H", "Hz",
        "J", "K", "KB", "Kbps", "KiB", "L", "MB", "MHz", "Mbps", "MiB", "N",
        "PB", "Pa", "PiB", "S", "Sv", "T", "TB", "THz", "Tbps", "TiB", "V",
        "VA", "W", "Wb", "Wh", "b", "bps", "cal", "cd", "cl", "cm", "dB",
        "dBm", "dL", "dl", "dm", "dpi", "eV", "em", "fl oz", "fps", "ft", "g",
        "gal", "in", "kHz", "kJ", "kN", "kPa", "kV", "kW", "kWh", "kat",
        "kcal", "kg", "km", "km/h", "kph", "lb", "lbs", "lm", "lx", "m",
        "m/s", "m2", "m3", "mA", "mL", "mV", "mW", "mg", "mi", "ml"
    }};
    static constexpr std::array<std::string_view, 18> kExtraUnits{{
        "mm", "mol", "mph", "nm", "ns", "ohm", "oz", "pF", "pm", "ppi", "pt",
        "px", "qt", "rem", "rpm", "uF", "ug", "um"
    }};
    if (u == "us" || u == "yd" || u == "uL" ||
        u == "\xC2\xB0" "C" || u == "\xC2\xB0" "F" ||
        u == "\xC2\xB5" "L" || u == "\xC2\xB5" "g" || u == "\xC2\xB5" "m" || u == "\xC2\xB5" "s" ||
        u == "\xCE\xA9" || u == "m\xC2\xB2" || u == "m\xC2\xB3" || u == "m/s\xC2\xB2") {
        return true;
    }
    if (std::binary_search(kExactUnits.begin(), kExactUnits.end(), u)) {
        return true;
    }
    return std::find(kExtraUnits.begin(), kExtraUnits.end(), u) != kExtraUnits.end();
}

bool is_quantity_val(
    std::string_view s,
    std::string_view /*attr_name*/,
    const CompiledContext &ctx) noexcept {
    if (s.size() < 2) return false;
    // Find split between numeric prefix and unit suffix
    size_t i = 0;
    if (s[i] == '+' || s[i] == '-') ++i;
    bool has_digit = false;
    while (i < s.size()) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (is_digit(c)) {
            has_digit = true;
            ++i;
        } else if (c == '.' || c == ',') {
            ++i;
        } else if ((c == 'e' || c == 'E') && has_digit && i + 1 < s.size() &&
                   (is_digit(static_cast<unsigned char>(s[i + 1])) || s[i + 1] == '+' || s[i + 1] == '-')) {
            ++i;
            if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
        } else {
            break;
        }
    }
    if (!has_digit || i == 0 || i >= s.size()) return false;
    const std::string_view num_part = trim_ws(s.substr(0, i));
    const std::string_view unit_part = trim_ws(s.substr(i));
    if (unit_part.empty() || !is_number_core(num_part, ctx)) return false;
    return is_known_quantity_unit(unit_part);
}

bool is_boolean_val(
    std::string_view s,
    std::string_view /*attr_name*/,
    const CompiledContext & /*ctx*/) noexcept {
    return iequals(s, "true") || iequals(s, "false") ||
           iequals(s, "yes") || iequals(s, "no") ||
           iequals(s, "on") || iequals(s, "off");
}

bool is_number_val(
    std::string_view s,
    std::string_view /*attr_name*/,
    const CompiledContext &ctx) noexcept {
    return is_number_core(s, ctx);
}

constexpr std::array<PatternDetectorEntry, 13> kDetectors{{
    {SlotType::UUID, "uuid", &is_uuid_val},
    {SlotType::IP_ADDRESS, "ip_address", &is_ip_address_val},
    {SlotType::GEO_COORDS, "geo_coords", &is_geo_coords_val},
    {SlotType::EMAIL, "email", &is_email_val},
    {SlotType::PHONE, "phone", &is_phone_val},
    {SlotType::URL, "url", &is_url_val},
    {SlotType::ISO_DATE, "iso_date", &is_iso_date_val},
    {SlotType::CURRENCY, "currency", &is_currency_val},
    {SlotType::PERCENTAGE, "percentage", &is_percentage_val},
    {SlotType::DURATION, "duration", &is_duration_val},
    {SlotType::QUANTITY, "quantity", &is_quantity_val},
    {SlotType::BOOLEAN, "boolean", &is_boolean_val},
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
