#include "classifier.hpp"
#include "fingerprint.hpp"
#include "induction/slot_naming.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <unordered_map>
#include <unordered_set>

namespace eidos {
namespace {

using induction::allocate_unique_name;
using induction::semantic_base_name;
using induction::trim_ascii;

bool matches_any_seed(
    std::span<const std::string> values,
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

    node.text_slot_id = -1;
    node.static_text.clear();
    if (!node.obs.observed_texts.empty()) {
        const float txt_entropy = compute_normalized_entropy(node.obs.observed_texts);
        const bool seed_hit = matches_any_seed(node.obs.observed_texts, all_seeds);
        const bool low_entropy = (txt_entropy < cfg.min_slot_entropy);
        const bool has_empty_text = (node.obs.observed_texts.size() < node.obs.instance_hits);

        if (low_entropy && !seed_hit && !node.is_optional && !has_empty_text) {
            node.static_text = node.obs.observed_texts.front();
        } else {
            if (low_entropy && !has_empty_text) {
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

        auto is_plumbing_or_analytics_attr = [](std::string_view a) noexcept {
            if (a == "id" || a == "class" || a == "style" ||
                a == "tabindex" || a == "role" || a == "aria-hidden" ||
                a == "data-poster") {
                return true;
            }
            constexpr std::array<std::string_view, 15> kAnalyticsPrefixes{
                "data-gtm", "data-ga", "data-analytics", "data-track",
                "data-token", "data-entity", "data-label", "data-related",
                "data-action", "data-event", "data-click", "data-impression",
                "data-log", "gtm_", "ga_"
            };
            for (std::string_view p : kAnalyticsPrefixes) {
                if (a.starts_with(p)) {
                    return true;
                }
            }
            return false;
        };

        if (presence == hits && !node.is_optional &&
            attr_entropy < cfg.min_slot_entropy && !seed_hit) {
            node.static_attrs.emplace_back(attr_name, vals.front());
        } else if (!cfg.keep_all_attrs && !seed_hit &&
                   is_plumbing_or_analytics_attr(attr_name)) {
            continue;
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

} // namespace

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
