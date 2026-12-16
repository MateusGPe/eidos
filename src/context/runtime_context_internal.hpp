#pragma once

#include "context/runtime_context.hpp"
#include "packs/pack_registry.hpp"

#include <algorithm>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace eidos::detail {

struct ResolvedPacks {
    std::vector<const packs::ToolkitPack *> toolkits;
    std::vector<const packs::LanguagePack *> languages;

    static ResolvedPacks from(const RuntimeContextData &d) {
        ResolvedPacks rp;
        rp.toolkits.reserve(d.toolkits.size());
        for (const auto &id : d.toolkits) {
            if (const auto *p = packs::find_toolkit_pack(id)) {
                rp.toolkits.push_back(p);
            }
        }
        rp.languages.reserve(d.languages.size());
        for (const auto &id : d.languages) {
            if (const auto *p = packs::find_language_pack(id)) {
                rp.languages.push_back(p);
            }
        }
        return rp;
    }
};

inline ListLayer *find_list_layer(RuntimeContextData &d, std::string_view key) noexcept {
    if (key == "currency_prefixes") return &d.currency_prefixes;
    if (key == "purchase_cues") return &d.purchase_cues;
    if (key == "non_price_number_exclusions") return &d.non_price_number_exclusions;
    if (key == "generic_classes") return &d.generic_classes;
    if (key == "utility_class_prefixes") return &d.utility_class_prefixes;
    if (key == "non_semantic_class_prefixes") return &d.non_semantic_class_prefixes;
    if (key == "non_semantic_exact_classes") return &d.non_semantic_exact_classes;
    if (key == "plumbing_exact_attrs") return &d.plumbing_exact_attrs;
    if (key == "analytics_attr_prefixes") return &d.analytics_attr_prefixes;
    if (key == "transient_state_classes") return &d.transient_state_classes;
    if (key == "transient_state_class_prefixes") return &d.transient_state_class_prefixes;
    if (key == "transient_state_class_substrings") return &d.transient_state_class_substrings;
    if (key == "css_short_semantic_tokens") return &d.css_short_semantic_tokens;
    if (key == "css_semantic_prefixes") return &d.css_semantic_prefixes;
    if (key == "css_hash_prefixes") return &d.css_hash_prefixes;
    if (key == "css_semantic_bigrams") return &d.css_semantic_bigrams;
    return nullptr;
}

inline std::vector<std::string> *find_raw_list_field(RuntimeContextData &d, std::string_view key) noexcept {
    if (key == "toolkits") return &d.toolkits;
    if (key == "languages") return &d.languages;
    if (key == "purchase_cue_regexes") return &d.purchase_cue_regexes;
    if (key == "non_price_number_exclusion_regexes") return &d.non_price_number_exclusion_regexes;
    if (key == "non_semantic_class_regexes") return &d.non_semantic_class_regexes;
    if (key == "analytics_attr_regexes") return &d.analytics_attr_regexes;
    if (key == "transient_state_class_regexes") return &d.transient_state_class_regexes;
    if (key == "hashed_class_regexes") return &d.hashed_class_regexes;
    return nullptr;
}

inline void upsert_sorted_pair(
    std::vector<std::pair<std::string, std::string>> &vec,
    std::string key,
    std::string val) {
    auto it = std::lower_bound(
        vec.begin(), vec.end(), key,
        [](const auto &p, const std::string &k) { return p.first < k; });
    if (it != vec.end() && it->first == key) {
        it->second = std::move(val);
    } else {
        vec.emplace(it, std::move(key), std::move(val));
    }
}

template <typename PackPtr, typename Getter, typename Fn>
inline void for_each_layered_item(
    std::span<const PackPtr> packs,
    const ListLayer &layer,
    Getter getter,
    Fn &&fn) {
    if (!layer.overridden) {
        for (const PackPtr p : packs) {
            for (std::string_view sv : getter(*p)) {
                if (!sv.empty()) {
                    fn(sv, /*is_static_rodata=*/true);
                }
            }
        }
    }
    for (const std::string &s : layer.items) {
        if (!s.empty()) {
            fn(std::string_view(s), /*is_static_rodata=*/false);
        }
    }
}

template <typename PackPtr, typename Getter>
inline std::vector<std::string> resolve_list_strings(
    std::span<const PackPtr> packs,
    const ListLayer &layer,
    Getter getter) {
    std::vector<std::string> out;
    for_each_layered_item(packs, layer, getter, [&](std::string_view sv, bool) {
        if (std::find(out.begin(), out.end(), sv) == out.end()) {
            out.emplace_back(sv);
        }
    });
    return out;
}

template <typename Getter>
inline std::vector<std::pair<std::string, std::string>> resolve_language_map(
    std::span<const packs::LanguagePack *const> langs,
    const MapLayer &layer,
    Getter getter) {
    std::vector<std::pair<std::string, std::string>> out;
    if (!layer.overridden) {
        for (const auto *p : langs) {
            for (const auto &[k, v] : getter(*p)) {
                if (!k.empty() && !v.empty()) {
                    upsert_sorted_pair(out, std::string(k), std::string(v));
                }
            }
        }
    }
    for (const auto &[k, v] : layer.entries) {
        if (!k.empty() && !v.empty()) {
            upsert_sorted_pair(out, k, v);
        }
    }
    return out;
}

inline std::string_view resolve_default_slot_name(
    std::span<const packs::LanguagePack *const> langs,
    const RuntimeContextData &data) noexcept {
    if (data.default_slot_name_overridden) {
        return data.default_slot_name.empty() ? std::string_view("slot")
                                              : std::string_view(data.default_slot_name);
    }
    std::string_view result = "slot";
    for (const auto *p : langs) {
        if (!p->default_slot_name.empty()) {
            result = p->default_slot_name;
        }
    }
    return result;
}

} // namespace eidos::detail
