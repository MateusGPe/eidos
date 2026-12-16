#include "classifier.hpp"
#include "common/portability.hpp"
#include "common/utf8_text.hpp"
#include "induction/pattern_detectors.hpp"
#include "induction/slot_naming.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <vector>

namespace eidos {
namespace {

using common::trim_ws;

bool is_currency_prefix_token(std::string_view tok, const CompiledContext &ctx) noexcept {
    return ctx.currency_prefixes_set.contains(tok);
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
        while (i < s.size() && common::ascii_isspace(static_cast<unsigned char>(s[i]))) {
            ++i;
        }
        if (i >= s.size()) break;
        const size_t st = i;
        while (i < s.size() && !common::ascii_isspace(static_cast<unsigned char>(s[i]))) {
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
    std::vector<size_t> freqs;
    freqs.reserve(counts.size());
    for (const auto &[_, c] : counts) {
        freqs.push_back(c);
    }
    std::sort(freqs.begin(), freqs.end());
    double h = 0.0;
    const double dn = static_cast<double>(n);
    for (size_t c : freqs) {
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
    std::array<size_t, kSlotTypeCount> counts{};

    for (const auto &v : values) {
        const std::string_view t = trim_ws(v);
        if (t.empty()) {
            continue;
        }
        ++non_empty;
        const SlotType st = induction::classify_value_type(t, attr_name, ctx);
        const size_t idx = static_cast<size_t>(st);
        if (idx < counts.size()) {
            counts[idx] += 1;
        }
    }

    if (non_empty == 0) {
        return SlotType::TEXT;
    }
    auto meets = [&](SlotType st) noexcept {
        return static_cast<double>(counts[static_cast<size_t>(st)]) >=
               static_cast<double>(non_empty) * static_cast<double>(ctx.type_inference_min_ratio) - 1e-9;
    };
    static constexpr std::array<SlotType, 13> kInferenceOrder{{
        SlotType::UUID,
        SlotType::IP_ADDRESS,
        SlotType::GEO_COORDS,
        SlotType::EMAIL,
        SlotType::PHONE,
        SlotType::URL,
        SlotType::ISO_DATE,
        SlotType::CURRENCY,
        SlotType::PERCENTAGE,
        SlotType::DURATION,
        SlotType::QUANTITY,
        SlotType::BOOLEAN,
        SlotType::NUMBER,
    }};
    for (SlotType st : kInferenceOrder) {
        if (meets(st)) {
            return st;
        }
    }
    return SlotType::TEXT;
}

bool value_matches_slot_type(
    std::string_view value,
    SlotType expected_type,
    std::string_view attr_name,
    const CompiledContext &ctx) noexcept {
    const std::string_view t = trim_ws(value);
    if (t.empty()) {
        return false;
    }
    if (expected_type == SlotType::TEXT || expected_type == SlotType::CLASS_LIST) {
        return true;
    }
    return induction::matches_type_pattern(t, expected_type, attr_name, ctx);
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
        case SlotType::PHONE:      return "PHONE";
        case SlotType::EMAIL:      return "EMAIL";
        case SlotType::QUANTITY:   return "QUANTITY";
        case SlotType::DURATION:   return "DURATION";
        case SlotType::BOOLEAN:    return "BOOLEAN";
        case SlotType::PERCENTAGE: return "PERCENTAGE";
        case SlotType::IP_ADDRESS: return "IP_ADDRESS";
        case SlotType::UUID:       return "UUID";
        case SlotType::GEO_COORDS: return "GEO_COORDS";
    }
    return "TEXT";
}

} // namespace eidos
