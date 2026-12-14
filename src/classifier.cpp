#include "classifier.hpp"
#include "fingerprint.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <map>
#include <unordered_map>
#include <unordered_set>

namespace eidos {
namespace {

std::string_view trim_ascii(std::string_view s) noexcept {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) {
        s.remove_prefix(1);
    }
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
        s.remove_suffix(1);
    }
    return s;
}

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

bool is_currency_val(std::string_view raw) noexcept {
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
    constexpr std::array<std::string_view, 12> kPrefixes{
        "R$", "$", "\xE2\x82\xAC", "\xC2\xA3", "\xC2\xA5", "\xE2\x82\xB9",
        "USD", "EUR", "GBP", "BRL", "JPY", "CAD"
    };
    for (std::string_view p : kPrefixes) {
        if (s.starts_with(p)) {
            s.remove_prefix(p.size());
            has_currency_marker = true;
            break;
        }
    }
    s = trim_ascii(s);
    if (!has_currency_marker) {
        for (std::string_view p : kPrefixes) {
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

bool matches_any_seed(std::span<const std::string> values,
                      std::span<const std::string> seeds) noexcept {
    if (seeds.empty()) {
        return false;
    }
    for (const auto &v : values) {
        for (const auto &seed : seeds) {
            if (!seed.empty() && v.find(seed) != std::string::npos) {
                return true;
            }
        }
    }
    return false;
}

bool is_generic_or_utility_class(std::string_view cls) noexcept {
    constexpr std::array<std::string_view, 22> kGeneric{
        "card", "item", "row", "col", "wrapper", "container", "box", "inner",
        "flex", "grid", "block", "inline", "list", "entry", "post", "product",
        "rounded", "shadow", "border", "relative", "absolute", "hidden"
    };
    for (std::string_view g : kGeneric) {
        if (cls == g) {
            return true;
        }
    }
    // Common Tailwind spacing / sizing / color utility prefixes
    constexpr std::array<std::string_view, 18> kUtilityPrefixes{
        "p-", "px-", "py-", "pt-", "pb-", "pl-", "pr-",
        "m-", "mx-", "my-", "mt-", "mb-", "ml-", "mr-",
        "w-", "h-", "gap-", "bg-"
    };
    for (std::string_view p : kUtilityPrefixes) {
        if (cls.starts_with(p)) {
            return true;
        }
    }
    if (cls.starts_with("text-")) {
        const std::string_view rest = cls.substr(5);
        if (rest == "xs" || rest == "sm" || rest == "base" || rest == "lg" ||
            rest == "xl" || rest == "2xl" || rest == "3xl" || rest == "center" ||
            rest == "left" || rest == "right" || rest.find('-') != std::string_view::npos) {
            return true;
        }
    }
    if (cls.starts_with("font-") || cls.starts_with("items-") ||
        cls.starts_with("justify-") || cls.starts_with("flex-") ||
        cls.starts_with("grid-") || cls.starts_with("col-") ||
        cls.starts_with("leading-") || cls.starts_with("rounded-") ||
        cls.starts_with("border-") || cls.starts_with("shadow-")) {
        return true;
    }
    return false;
}

bool is_currency_prefix_token(std::string_view tok) noexcept {
    constexpr std::array<std::string_view, 12> kPrefixes{
        "R$", "$", "\xE2\x82\xAC", "\xC2\xA3", "\xC2\xA5", "\xE2\x82\xB9",
        "USD", "EUR", "GBP", "BRL", "JPY", "CAD"
    };
    for (std::string_view p : kPrefixes) {
        if (tok == p) return true;
    }
    return false;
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

std::string sanitize_identifier(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    bool prev_underscore = false;
    for (unsigned char c : raw) {
        if (c >= 'A' && c <= 'Z') {
            out.push_back(static_cast<char>(c + 32));
            prev_underscore = false;
        } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            out.push_back(static_cast<char>(c));
            prev_underscore = false;
        } else if (!prev_underscore && !out.empty()) {
            out.push_back('_');
            prev_underscore = true;
        }
    }
    while (!out.empty() && out.back() == '_') {
        out.pop_back();
    }
    if (out.empty()) {
        return "slot";
    }
    if (out.front() >= '0' && out.front() <= '9') {
        out.insert(out.begin(), 's');
        out.insert(out.begin() + 1, '_');
    }
    return out;
}

std::string semantic_base_name(const SchemaNode &node,
                               const SchemaNode *parent,
                               SlotType inferred_type) {
    // 1. Most specific non-generic invariant class
    for (auto it = node.static_classes.rbegin(); it != node.static_classes.rend(); ++it) {
        if (!is_generic_or_utility_class(*it)) {
            return sanitize_identifier(*it);
        }
    }

    // 1b. If repeating child has no specific class (e.g. <ul class="tags"><li>...</li></ul>),
    // inherit parent's specific class name.
    if (node.is_repeating && parent != nullptr) {
        for (auto it = parent->static_classes.rbegin(); it != parent->static_classes.rend(); ++it) {
            if (!is_generic_or_utility_class(*it)) {
                return sanitize_identifier(*it);
            }
        }
    }

    // 2. Semantic HTML tag
    const std::string_view tag = node.tag_name;
    if (tag == "h1" || tag == "h2" || tag == "h3" || tag == "h4" || tag == "h5" || tag == "h6") {
        return "heading";
    }
    if (tag == "a") return "link";
    if (tag == "img") return "image";
    if (tag == "time") return "date";
    if (tag == "dt") return "term";
    if (tag == "dd") return "detail";
    if (tag == "th" || tag == "td") return "cell";
    if (tag == "li") return "item";
    if (tag == "p") return "description";

    // 3. Inferred type
    switch (inferred_type) {
        case SlotType::CURRENCY: return "price";
        case SlotType::URL: return "url";
        case SlotType::ISO_DATE: return "date";
        case SlotType::NUMBER: return "number";
        default: break;
    }

    // 4. Fallback to first static class or tag name
    if (!node.static_classes.empty()) {
        return sanitize_identifier(node.static_classes.front());
    }
    if (!node.tag_name.empty() && node.tag_name != "span" && node.tag_name != "div") {
        return sanitize_identifier(node.tag_name);
    }
    return "slot";
}

std::string allocate_unique_name(std::string base, std::unordered_set<std::string> &used) {
    base = sanitize_identifier(base);
    if (used.insert(base).second) {
        return base;
    }
    for (uint32_t idx = 2;; ++idx) {
        std::string cand = base + "_" + std::to_string(idx);
        if (used.insert(cand).second) {
            return cand;
        }
    }
}

void classify_node_recursive(
    SchemaNode &node,
    const SchemaNode *parent,
    const StringInterner &interner,
    const ClassifierConfig &cfg,
    std::span<const std::string> all_seeds,
    uint32_t total_records,
    std::vector<SlotMetrics> &slots,
    std::vector<std::vector<std::string>> &slot_values,
    std::unordered_set<std::string> &used_names) {
    if (node.is_virtual_record) {
        for (auto &ch : node.children) {
            classify_node_recursive(
                ch, &node, interner, cfg, all_seeds, total_records, slots, slot_values, used_names);
        }
        return;
    }

    const uint32_t hits = node.obs.instance_hits;
    const float coverage = (total_records > 0)
        ? std::min(1.0f, static_cast<float>(hits) / static_cast<float>(total_records))
        : 0.0f;

    // 1. CSS class token DF analysis
    node.static_classes.clear();
    node.has_dynamic_classes = false;
    node.class_slot_id = -1;

    if (hits > 0 && !node.obs.observed_class_sets.empty()) {
        std::vector<uint32_t> ordered_tokens;
        std::unordered_map<uint32_t, uint32_t> token_df;
        for (const auto &cset : node.obs.observed_class_sets) {
            std::unordered_set<uint32_t> uniq_in_instance;
            for (uint32_t cid : cset) {
                const std::string_view tok = interner.resolve(cid);
                if (tok.empty()) continue;
                if (cfg.ignore_hashed_classes && is_hashed_class(tok)) continue;
                if (uniq_in_instance.insert(cid).second) {
                    if (token_df.find(cid) == token_df.end()) {
                        ordered_tokens.push_back(cid);
                    }
                    token_df[cid] += 1;
                }
            }
        }

        std::unordered_set<uint32_t> static_ids;
        for (uint32_t cid : ordered_tokens) {
            const uint32_t df = token_df[cid];
            if (df == hits) {
                node.static_classes.emplace_back(interner.resolve(cid));
                static_ids.insert(cid);
            } else if (df > 0) {
                node.has_dynamic_classes = true;
            }
        }

        if (node.has_dynamic_classes) {
            std::vector<std::string> dyn_diffs;
            dyn_diffs.reserve(node.obs.observed_class_sets.size());
            for (const auto &cset : node.obs.observed_class_sets) {
                std::string diff;
                for (uint32_t cid : cset) {
                    const std::string_view tok = interner.resolve(cid);
                    if (tok.empty()) continue;
                    if (cfg.ignore_hashed_classes && is_hashed_class(tok)) continue;
                    if (static_ids.find(cid) != static_ids.end()) continue;
                    if (!diff.empty()) diff.push_back(' ');
                    diff.append(tok);
                }
                dyn_diffs.push_back(std::move(diff));
            }
            const float cls_entropy = compute_normalized_entropy(dyn_diffs);
            if (cls_entropy >= cfg.min_slot_entropy || dyn_diffs.size() > 1) {
                const uint32_t sid = static_cast<uint32_t>(slots.size());
                std::string base = semantic_base_name(node, parent, SlotType::CLASS_LIST);
                if (base == "slot" && !node.tag_name.empty()) {
                    base = node.tag_name;
                }
                SlotMetrics sm;
                sm.slot_id = sid;
                sm.name = allocate_unique_name(base + "_classes", used_names);
                sm.coverage = coverage;
                sm.shannon_entropy = cls_entropy;
                sm.inferred_type = SlotType::CLASS_LIST;
                slots.push_back(std::move(sm));
                slot_values.push_back(std::move(dyn_diffs));
                node.class_slot_id = static_cast<int32_t>(sid);
            }
        }
    }

    // 2. Text slot classification & Shannon entropy pruning
    node.text_slot_id = -1;
    node.static_text.clear();
    if (!node.obs.observed_texts.empty()) {
        const float txt_entropy = compute_normalized_entropy(node.obs.observed_texts);
        const bool seed_hit = matches_any_seed(node.obs.observed_texts, all_seeds);
        const bool low_entropy = (txt_entropy < cfg.min_slot_entropy);
        const bool has_empty_text = (node.obs.observed_texts.size() < node.obs.instance_hits);

        if (low_entropy && !seed_hit && !node.is_optional && !has_empty_text) {
            // Zero/low-entropy mandatory boilerplate -> prune slot, keep static_text
            node.static_text = node.obs.observed_texts.front();
        } else {
            if (low_entropy && !has_empty_text) {
                // Optional fixed badge/label: preserve static_text AND capture slot when present
                node.static_text = node.obs.observed_texts.front();
            }
            std::vector<std::string> eff_texts = node.obs.observed_texts;
            node.text_prefix_strip.clear();
            node.text_suffix_strip.clear();
            if (cfg.enable_token_lcs && eff_texts.size() >= 2) {
                auto [pfx, sfx] = compute_token_lcs_affixes(eff_texts);
                if (!pfx.empty() || !sfx.empty()) {
                    std::vector<std::string> stripped = eff_texts;
                    for (auto &t : stripped) {
                        strip_text_affixes(t, pfx, sfx);
                    }
                    const SlotType raw_st = infer_slot_type(eff_texts, "");
                    const SlotType new_st = infer_slot_type(stripped, "");
                    if (new_st != SlotType::TEXT && raw_st == SlotType::TEXT) {
                        node.text_prefix_strip = std::move(pfx);
                        node.text_suffix_strip = std::move(sfx);
                        eff_texts = std::move(stripped);
                    }
                }
            }
            const SlotType st = infer_slot_type(eff_texts, "");
            const uint32_t sid = static_cast<uint32_t>(slots.size());
            SlotMetrics sm;
            sm.slot_id = sid;
            sm.name = allocate_unique_name(semantic_base_name(node, parent, st), used_names);
            sm.coverage = coverage;
            sm.shannon_entropy = txt_entropy;
            sm.inferred_type = st;
            slots.push_back(std::move(sm));
            slot_values.push_back(std::move(eff_texts));
            node.text_slot_id = static_cast<int32_t>(sid);
        }
    }

    // 3. Attribute classification (sorted keys for determinism)
    node.static_attrs.clear();
    node.dynamic_attrs.clear();
    std::vector<std::string> attr_keys;
    attr_keys.reserve(node.obs.observed_attrs.size());
    for (const auto &[k, _] : node.obs.observed_attrs) {
        attr_keys.push_back(k);
    }
    std::sort(attr_keys.begin(), attr_keys.end());

    for (const std::string &attr_name : attr_keys) {
        const auto &vals = node.obs.observed_attrs.at(attr_name);
        if (vals.empty()) {
            continue;
        }
        const uint32_t presence = node.obs.attr_presence_counts.at(attr_name);
        const float attr_entropy = compute_normalized_entropy(vals);
        const bool seed_hit = matches_any_seed(vals, all_seeds);

        if (presence == hits && !node.is_optional &&
            attr_entropy < cfg.min_slot_entropy && !seed_hit) {
            node.static_attrs.emplace_back(attr_name, vals.front());
        } else {
            const SlotType st = infer_slot_type(vals, attr_name);
            const uint32_t sid = static_cast<uint32_t>(slots.size());
            const std::string base = semantic_base_name(node, parent, st) + "_" + attr_name;
            SlotMetrics sm;
            sm.slot_id = sid;
            sm.name = allocate_unique_name(base, used_names);
            sm.coverage = (total_records > 0)
                ? std::min(1.0f, static_cast<float>(presence) / static_cast<float>(total_records))
                : 0.0f;
            sm.shannon_entropy = attr_entropy;
            sm.inferred_type = st;
            slots.push_back(std::move(sm));
            slot_values.push_back(vals);
            node.dynamic_attrs.emplace_back(attr_name, static_cast<int32_t>(sid));
        }
    }

    for (auto &ch : node.children) {
        classify_node_recursive(
            ch, &node, interner, cfg, all_seeds, total_records, slots, slot_values, used_names);
    }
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

SlotType infer_slot_type(std::span<const std::string> values, std::string_view attr_name) {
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
        } else if (is_currency_val(t)) {
            ++currency_cnt;
        } else if (is_number_val(t)) {
            ++num_cnt;
        }
    }

    if (non_empty == 0) {
        return SlotType::TEXT;
    }
    auto meets = [&](size_t cnt) noexcept {
        return (cnt * 10) >= (non_empty * 7);
    };
    if (meets(url_cnt)) return SlotType::URL;
    if (meets(date_cnt)) return SlotType::ISO_DATE;
    if (meets(currency_cnt)) return SlotType::CURRENCY;
    if (meets(num_cnt)) return SlotType::NUMBER;
    return SlotType::TEXT;
}

bool value_matches_slot_type(std::string_view value,
                             SlotType expected_type,
                             std::string_view attr_name) noexcept {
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
            return is_currency_val(t);
        case SlotType::NUMBER:
            return is_number_val(t);
    }
    return true;
}

std::pair<std::string, std::string> compute_token_lcs_affixes(
    std::span<const std::string> values) {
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

    // Common leading tokens (preserve trailing currency symbol before numeric core)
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
        if (is_currency_prefix_token(ref)) break;
        ++prefix_toks;
    }

    // Common trailing tokens (must leave at least 1 core token)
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

void strip_text_affixes(std::string &text,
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

bool contains_icase(std::string_view hay, std::string_view needle) noexcept {
    if (needle.empty() || hay.size() < needle.size()) {
        return false;
    }
    for (size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        bool eq = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            if (std::tolower(static_cast<unsigned char>(hay[i + j])) !=
                std::tolower(static_cast<unsigned char>(needle[j]))) {
                eq = false;
                break;
            }
        }
        if (eq) return true;
    }
    return false;
}

bool is_word_boundary_char(unsigned char c) noexcept {
    return !std::isalnum(c);
}

bool contains_word_icase(std::string_view hay, std::string_view needle) noexcept {
    if (needle.empty() || hay.size() < needle.size()) {
        return false;
    }
    for (size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        if (i > 0 && !is_word_boundary_char(static_cast<unsigned char>(hay[i - 1]))) {
            continue;
        }
        if (i + needle.size() < hay.size() &&
            !is_word_boundary_char(static_cast<unsigned char>(hay[i + needle.size()]))) {
            continue;
        }
        bool eq = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            if (std::tolower(static_cast<unsigned char>(hay[i + j])) !=
                std::tolower(static_cast<unsigned char>(needle[j]))) {
                eq = false;
                break;
            }
        }
        if (eq) return true;
    }
    return false;
}

bool has_purchase_cue(const SchemaNode &ch, const std::vector<SlotMetrics> &slots) noexcept {
    if (ch.text_slot_id >= 0 &&
        static_cast<size_t>(ch.text_slot_id) < slots.size() &&
        slots[static_cast<size_t>(ch.text_slot_id)].inferred_type == SlotType::CURRENCY) {
        return true;
    }
    constexpr std::array<std::string_view, 7> kCues{
        "buy", "cart", "comprar", "checkout", "add to bag", "price", "shop"
    };
    for (std::string_view cue : kCues) {
        if (contains_word_icase(ch.static_text, cue)) return true;
        for (const auto &cls : ch.static_classes) {
            if (contains_word_icase(cls, cue)) return true;
        }
        for (const auto &txt : ch.obs.observed_texts) {
            if (contains_word_icase(txt, cue)) return true;
        }
    }
    return false;
}

bool has_non_price_number_class(const SchemaNode &ch) noexcept {
    constexpr std::array<std::string_view, 5> kExclude{
        "rating", "stars", "review", "count", "qty"
    };
    for (const auto &cls : ch.static_classes) {
        for (std::string_view ex : kExclude) {
            if (contains_icase(cls, ex)) return true;
        }
    }
    return false;
}

void propagate_semantic_context(const SchemaNode &node, std::vector<SlotMetrics> &slots) noexcept {
    bool sibling_has_cue = false;
    for (const auto &ch : node.children) {
        if (has_purchase_cue(ch, slots)) {
            sibling_has_cue = true;
            break;
        }
    }
    if (sibling_has_cue) {
        for (const auto &ch : node.children) {
            if (ch.text_slot_id >= 0 &&
                static_cast<size_t>(ch.text_slot_id) < slots.size() &&
                slots[static_cast<size_t>(ch.text_slot_id)].inferred_type == SlotType::NUMBER &&
                !has_non_price_number_class(ch)) {
                slots[static_cast<size_t>(ch.text_slot_id)].inferred_type = SlotType::CURRENCY;
            }
        }
    }
    for (const auto &ch : node.children) {
        propagate_semantic_context(ch, slots);
    }
}

std::vector<SlotMetrics> classify_schema(
    SchemaNode &root,
    const StringInterner &interner,
    const ClassifierConfig &cfg,
    uint32_t total_records,
    std::vector<std::pair<std::string, std::string>> *out_aliases) {
    std::vector<std::string> all_seeds = cfg.wanted_seeds;
    for (const auto &ls : cfg.labeled_seeds) {
        for (const auto &v : ls.values) {
            if (!v.empty()) {
                all_seeds.push_back(v);
            }
        }
    }

    std::vector<SlotMetrics> slots;
    std::vector<std::vector<std::string>> slot_values;
    std::unordered_set<std::string> used_names;
    classify_node_recursive(
        root, nullptr, interner, cfg, all_seeds, total_records, slots, slot_values, used_names);

    if (cfg.enable_context_propagation && !slots.empty()) {
        propagate_semantic_context(root, slots);
    }

    if (!cfg.labeled_seeds.empty() && !slots.empty()) {
        std::vector<bool> slot_bound(slots.size(), false);
        for (const auto &ls : cfg.labeled_seeds) {
            if (ls.slot_name.empty() || ls.values.empty()) {
                continue;
            }
            size_t best_slot = slots.size();
            int best_score = 0;
            for (size_t i = 0; i < slots.size(); ++i) {
                if (slot_bound[i]) continue;
                int score = 0;
                for (const auto &sv : ls.values) {
                    const std::string_view needle = trim_ascii(sv);
                    if (needle.empty()) continue;
                    for (const auto &obs : slot_values[i]) {
                        const std::string_view hay = trim_ascii(obs);
                        if (hay == needle) {
                            score += 100;
                        } else if (hay.find(needle) != std::string_view::npos) {
                            score += 10;
                        }
                    }
                }
                if (score > best_score) {
                    best_score = score;
                    best_slot = i;
                }
            }

            if (best_slot < slots.size()) {
                slot_bound[best_slot] = true;
                const std::string orig_name = slots[best_slot].name;
                used_names.erase(orig_name);
                const std::string new_name = allocate_unique_name(ls.slot_name, used_names);
                slots[best_slot].name = new_name;
                if (out_aliases != nullptr && new_name != orig_name) {
                    out_aliases->emplace_back(orig_name, new_name);
                }
            }
        }
    }

    return slots;
}

} // namespace eidos
