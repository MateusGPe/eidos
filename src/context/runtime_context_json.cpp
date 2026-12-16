#include "context/runtime_context.hpp"
#include "common/c_str_utils.hpp"
#include "context/runtime_context_internal.hpp"
#include "eidos.h"

#include <jsoncons/json.hpp>

#include <algorithm>
#include <string>
#include <vector>

namespace eidos {
namespace {

void read_string_list(const jsoncons::json &obj, std::string_view key,
                      std::vector<std::string> &dst, bool merge) {
    if (obj.contains(key)) {
        const auto &arr = obj.at(key);
        if (!arr.is_array()) {
            throw std::runtime_error("Expected array for key");
        }
        dst.clear();
        dst.reserve(arr.size());
        for (const auto &el : arr.array_range()) {
            if (!el.is_string()) {
                throw std::runtime_error("Expected string element in array");
            }
            dst.push_back(el.as<std::string>());
        }
    } else if (!merge) {
        dst.clear();
    }
}

void read_list_layer(const jsoncons::json &obj, std::string_view key,
                     ListLayer &layer, bool merge) {
    if (obj.contains(key)) {
        read_string_list(obj, key, layer.items, merge);
        layer.overridden = true;
    } else if (!merge) {
        layer.items.clear();
        layer.overridden = false;
    }
}

void read_map_layer(const jsoncons::json &obj, std::string_view key,
                    MapLayer &layer, bool merge) {
    if (obj.contains(key)) {
        const auto &m = obj.at(key);
        if (!m.is_object()) {
            throw std::runtime_error("Expected object for key");
        }
        layer.entries.clear();
        layer.entries.reserve(m.size());
        for (const auto &kv : m.object_range()) {
            if (!kv.value().is_string()) {
                throw std::runtime_error("Expected string value in map");
            }
            layer.entries.emplace_back(std::string(kv.key()), kv.value().as<std::string>());
        }
        std::sort(layer.entries.begin(), layer.entries.end(),
                  [](const auto &a, const auto &b) { return a.first < b.first; });
        layer.overridden = true;
    } else if (!merge) {
        layer.entries.clear();
        layer.overridden = false;
    }
}

jsoncons::json write_sorted_map(const std::vector<std::pair<std::string, std::string>> &sorted) {
    jsoncons::json obj = jsoncons::json::object();
    for (const auto &[k, v] : sorted) {
        obj[k] = v;
    }
    return obj;
}

void read_string_list_map(
    const jsoncons::json &obj,
    std::string_view key,
    std::vector<std::pair<std::string, std::vector<std::string>>> &dst,
    bool merge) {
    if (obj.contains(key)) {
        const auto &m = obj.at(key);
        if (!m.is_object()) {
            throw std::runtime_error("Expected object for key");
        }
        dst.clear();
        dst.reserve(m.size());
        for (const auto &kv : m.object_range()) {
            if (!kv.value().is_array()) {
                throw std::runtime_error("Expected array value in map");
            }
            std::vector<std::string> vec;
            vec.reserve(kv.value().size());
            for (const auto &el : kv.value().array_range()) {
                if (!el.is_string()) {
                    throw std::runtime_error("Expected string element in array");
                }
                vec.push_back(el.as<std::string>());
            }
            dst.emplace_back(std::string(kv.key()), std::move(vec));
        }
        std::sort(dst.begin(), dst.end(),
                  [](const auto &a, const auto &b) { return a.first < b.first; });
    } else if (!merge) {
        dst.clear();
    }
}

jsoncons::json write_sorted_list_map(
    const std::vector<std::pair<std::string, std::vector<std::string>>> &sorted) {
    jsoncons::json obj = jsoncons::json::object();
    for (const auto &[k, v] : sorted) {
        obj[k] = v;
    }
    return obj;
}

} // namespace

bool RuntimeContext::load_json(std::string_view json_str, bool merge) {
    if (json_str.empty()) return false;
    try {
        const jsoncons::json doc = jsoncons::json::parse(json_str);
        if (!doc.is_object()) return false;

        std::lock_guard<std::mutex> lock(mu_);
        RuntimeContextData next = merge ? data_ : RuntimeContextData{};
        if (!merge) {
            // Keep scalar thresholds at safe defaults if omitted in full replace
            const auto def = RuntimeContextData::defaults();
            next.type_inference_min_ratio = def.type_inference_min_ratio;
            next.css_obfuscation_threshold = def.css_obfuscation_threshold;
            next.css_min_hash_length = def.css_min_hash_length;
            next.css_max_utility_length = def.css_max_utility_length;
            next.default_slot_name = def.default_slot_name;
            next.locale = def.locale;
            next.decimal_separator = def.decimal_separator;
            next.thousands_separator = def.thousands_separator;
            next.default_phone_country = def.default_phone_country;
        }

        read_string_list(doc, "toolkits", next.toolkits, merge);
        read_string_list(doc, "languages", next.languages, merge);

        read_list_layer(doc, "currency_prefixes", next.currency_prefixes, merge);
        read_list_layer(doc, "purchase_cues", next.purchase_cues, merge);
        read_string_list(doc, "purchase_cue_regexes", next.purchase_cue_regexes, merge);
        read_list_layer(doc, "non_price_number_exclusions", next.non_price_number_exclusions, merge);
        read_string_list(doc, "non_price_number_exclusion_regexes", next.non_price_number_exclusion_regexes, merge);
        read_list_layer(doc, "generic_classes", next.generic_classes, merge);
        read_list_layer(doc, "utility_class_prefixes", next.utility_class_prefixes, merge);
        read_list_layer(doc, "non_semantic_class_prefixes", next.non_semantic_class_prefixes, merge);
        read_list_layer(doc, "non_semantic_exact_classes", next.non_semantic_exact_classes, merge);
        read_string_list(doc, "non_semantic_class_regexes", next.non_semantic_class_regexes, merge);
        read_map_layer(doc, "tag_slot_names", next.tag_slot_names, merge);
        read_map_layer(doc, "type_slot_names", next.type_slot_names, merge);
        read_list_layer(doc, "plumbing_exact_attrs", next.plumbing_exact_attrs, merge);
        read_list_layer(doc, "analytics_attr_prefixes", next.analytics_attr_prefixes, merge);
        read_string_list(doc, "analytics_attr_regexes", next.analytics_attr_regexes, merge);
        read_list_layer(doc, "transient_state_classes", next.transient_state_classes, merge);
        read_list_layer(doc, "transient_state_class_prefixes", next.transient_state_class_prefixes, merge);
        read_list_layer(doc, "transient_state_class_substrings", next.transient_state_class_substrings, merge);
        read_string_list(doc, "transient_state_class_regexes", next.transient_state_class_regexes, merge);
        read_string_list(doc, "hashed_class_regexes", next.hashed_class_regexes, merge);
        read_string_list_map(doc, "type_pattern_regexes", next.type_pattern_regexes, merge);
        read_list_layer(doc, "css_short_semantic_tokens", next.css_short_semantic_tokens, merge);
        read_list_layer(doc, "css_semantic_prefixes", next.css_semantic_prefixes, merge);
        read_list_layer(doc, "css_hash_prefixes", next.css_hash_prefixes, merge);
        read_list_layer(doc, "css_semantic_bigrams", next.css_semantic_bigrams, merge);

        if (doc.contains("locale") && doc.at("locale").is_string()) {
            next.locale = doc.at("locale").as<std::string>();
        }
        if (doc.contains("decimal_separator") && doc.at("decimal_separator").is_string()) {
            next.decimal_separator = doc.at("decimal_separator").as<std::string>();
        }
        if (doc.contains("thousands_separator") && doc.at("thousands_separator").is_string()) {
            next.thousands_separator = doc.at("thousands_separator").as<std::string>();
        }
        if (doc.contains("default_phone_country") && doc.at("default_phone_country").is_string()) {
            next.default_phone_country = doc.at("default_phone_country").as<std::string>();
        }
        if (doc.contains("default_slot_name") && doc.at("default_slot_name").is_string()) {
            next.default_slot_name = doc.at("default_slot_name").as<std::string>();
            next.default_slot_name_overridden = true;
        }
        if (doc.contains("type_inference_min_ratio") && doc.at("type_inference_min_ratio").is_number()) {
            next.type_inference_min_ratio = doc.at("type_inference_min_ratio").as<float>();
        }
        if (doc.contains("css_obfuscation_threshold") && doc.at("css_obfuscation_threshold").is_number()) {
            next.css_obfuscation_threshold = doc.at("css_obfuscation_threshold").as<float>();
        }
        if (doc.contains("css_min_hash_length") && doc.at("css_min_hash_length").is_number()) {
            next.css_min_hash_length = doc.at("css_min_hash_length").as<uint32_t>();
        }
        if (doc.contains("css_max_utility_length") && doc.at("css_max_utility_length").is_number()) {
            next.css_max_utility_length = doc.at("css_max_utility_length").as<uint32_t>();
        }

        data_ = std::move(next);
        rebuild_locked();
        return true;
    } catch (...) {
        return false;
    }
}

std::string RuntimeContext::save_json() const {
    RuntimeContextData copy;
    {
        std::lock_guard<std::mutex> lock(mu_);
        copy = data_;
    }
    const detail::ResolvedPacks rp = detail::ResolvedPacks::from(copy);
    const std::span<const packs::ToolkitPack *const> tks(rp.toolkits);
    const std::span<const packs::LanguagePack *const> lgs(rp.languages);

    jsoncons::json doc = jsoncons::json::object();
    doc["toolkits"] = copy.toolkits;
    doc["languages"] = copy.languages;
    doc["currency_prefixes"] = detail::resolve_list_strings(lgs, copy.currency_prefixes, [](const auto &p) { return p.currency_prefixes; });
    doc["type_inference_min_ratio"] = copy.type_inference_min_ratio;
    doc["locale"] = copy.locale;
    doc["decimal_separator"] = copy.decimal_separator;
    doc["thousands_separator"] = copy.thousands_separator;
    doc["default_phone_country"] = copy.default_phone_country;
    doc["purchase_cues"] = detail::resolve_list_strings(lgs, copy.purchase_cues, [](const auto &p) { return p.purchase_cues; });
    doc["purchase_cue_regexes"] = copy.purchase_cue_regexes;
    doc["non_price_number_exclusions"] = detail::resolve_list_strings(lgs, copy.non_price_number_exclusions, [](const auto &p) { return p.non_price_number_exclusions; });
    doc["non_price_number_exclusion_regexes"] = copy.non_price_number_exclusion_regexes;
    doc["generic_classes"] = detail::resolve_list_strings(tks, copy.generic_classes, [](const auto &p) { return p.generic_classes; });
    doc["utility_class_prefixes"] = detail::resolve_list_strings(tks, copy.utility_class_prefixes, [](const auto &p) { return p.utility_class_prefixes; });
    doc["non_semantic_class_prefixes"] = detail::resolve_list_strings(tks, copy.non_semantic_class_prefixes, [](const auto &p) { return p.non_semantic_class_prefixes; });
    doc["non_semantic_exact_classes"] = detail::resolve_list_strings(tks, copy.non_semantic_exact_classes, [](const auto &p) { return p.non_semantic_exact_classes; });
    doc["non_semantic_class_regexes"] = copy.non_semantic_class_regexes;
    doc["tag_slot_names"] = write_sorted_map(detail::resolve_language_map(lgs, copy.tag_slot_names, [](const auto &p) { return p.tag_slot_names; }));
    doc["type_slot_names"] = write_sorted_map(detail::resolve_language_map(lgs, copy.type_slot_names, [](const auto &p) { return p.type_slot_names; }));
    doc["default_slot_name"] = std::string(detail::resolve_default_slot_name(lgs, copy));
    doc["plumbing_exact_attrs"] = detail::resolve_list_strings(tks, copy.plumbing_exact_attrs, [](const auto &p) { return p.plumbing_exact_attrs; });
    doc["analytics_attr_prefixes"] = detail::resolve_list_strings(tks, copy.analytics_attr_prefixes, [](const auto &p) { return p.analytics_attr_prefixes; });
    doc["analytics_attr_regexes"] = copy.analytics_attr_regexes;
    doc["transient_state_classes"] = detail::resolve_list_strings(tks, copy.transient_state_classes, [](const auto &p) { return p.transient_state_classes; });
    doc["transient_state_class_prefixes"] = detail::resolve_list_strings(tks, copy.transient_state_class_prefixes, [](const auto &p) { return p.transient_state_class_prefixes; });
    doc["transient_state_class_substrings"] = detail::resolve_list_strings(tks, copy.transient_state_class_substrings, [](const auto &p) { return p.transient_state_class_substrings; });
    doc["transient_state_class_regexes"] = copy.transient_state_class_regexes;
    doc["hashed_class_regexes"] = copy.hashed_class_regexes;
    doc["type_pattern_regexes"] = write_sorted_list_map(copy.type_pattern_regexes);
    doc["css_short_semantic_tokens"] = detail::resolve_list_strings(tks, copy.css_short_semantic_tokens, [](const auto &p) { return p.css_short_semantic_tokens; });
    doc["css_semantic_prefixes"] = detail::resolve_list_strings(tks, copy.css_semantic_prefixes, [](const auto &p) { return p.css_semantic_prefixes; });
    doc["css_hash_prefixes"] = detail::resolve_list_strings(tks, copy.css_hash_prefixes, [](const auto &p) { return p.css_hash_prefixes; });
    doc["css_semantic_bigrams"] = detail::resolve_list_strings(lgs, copy.css_semantic_bigrams, [](const auto &p) { return p.css_semantic_bigrams; });
    doc["css_obfuscation_threshold"] = copy.css_obfuscation_threshold;
    doc["css_min_hash_length"] = copy.css_min_hash_length;
    doc["css_max_utility_length"] = copy.css_max_utility_length;

    std::string out;
    doc.dump(out);
    return out;
}

} // namespace eidos

extern "C" {

eidos_context_t *eidos_context_create(void) {
    try {
        return new eidos_context();
    } catch (...) {
        return nullptr;
    }
}

void eidos_context_free(eidos_context_t *ctx) {
    if (ctx == nullptr || ctx == eidos_global_context()) {
        return;
    }
    delete ctx;
}

void eidos_context_reset(eidos_context_t *ctx) {
    if (ctx == nullptr) return;
    ctx->impl.reset();
}

bool eidos_context_load_json(eidos_context_t *ctx, const char *json, size_t len, bool merge) {
    if (ctx == nullptr || json == nullptr || len == 0) {
        return false;
    }
    return ctx->impl.load_json(std::string_view(json, len), merge);
}

char *eidos_context_save_json(const eidos_context_t *ctx) {
    if (ctx == nullptr) return nullptr;
    try {
        return eidos::common::dup_cstr(ctx->impl.save_json());
    } catch (...) {
        return nullptr;
    }
}

bool eidos_context_set_list(
    eidos_context_t *ctx, const char *key, const char *const *items, size_t count) {
    if (ctx == nullptr || key == nullptr || (count > 0 && items == nullptr)) {
        return false;
    }
    try {
        std::vector<std::string> vec;
        vec.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            if (items[i] != nullptr) {
                vec.emplace_back(items[i]);
            }
        }
        return ctx->impl.set_list(key, vec);
    } catch (...) {
        return false;
    }
}

bool eidos_context_add_list_item(eidos_context_t *ctx, const char *key, const char *item) {
    if (ctx == nullptr || key == nullptr || item == nullptr) {
        return false;
    }
    try {
        return ctx->impl.add_list_item(key, item);
    } catch (...) {
        return false;
    }
}

bool eidos_context_set_map_entry(
    eidos_context_t *ctx, const char *map_key, const char *entry_key, const char *entry_val) {
    if (ctx == nullptr || map_key == nullptr || entry_key == nullptr || entry_val == nullptr) {
        return false;
    }
    try {
        return ctx->impl.set_map_entry(map_key, entry_key, entry_val);
    } catch (...) {
        return false;
    }
}

bool eidos_context_set_float(eidos_context_t *ctx, const char *key, float val) {
    if (ctx == nullptr || key == nullptr) return false;
    return ctx->impl.set_float(key, val);
}

bool eidos_context_set_uint(eidos_context_t *ctx, const char *key, uint32_t val) {
    if (ctx == nullptr || key == nullptr) return false;
    return ctx->impl.set_uint(key, val);
}

} // extern "C"
