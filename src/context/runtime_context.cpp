#include "context/runtime_context.hpp"
#include "common/portability.hpp"
#include "common/utf8_text.hpp"
#include "context/runtime_context_internal.hpp"
#include "eidos.h"
#include "packs/pack_registry.hpp"

#include <algorithm>

namespace eidos {
namespace {

std::string to_ascii_lower(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : static_cast<char>(c));
    }
    return out;
}

bool is_ascii_lower(std::string_view s) noexcept {
    for (unsigned char c : s) {
        if (c >= 0x80 || (c >= 'A' && c <= 'Z')) {
            return false;
        }
    }
    return true;
}

void push_unique_sv(std::vector<std::string_view> &dst, std::string_view sv) {
    if (std::find(dst.begin(), dst.end(), sv) == dst.end()) {
        dst.push_back(sv);
    }
}

template <typename PackPtr, typename Getter>
bool pack_contains(std::span<const PackPtr> packs, Getter getter, std::string_view val) noexcept {
    for (const PackPtr p : packs) {
        for (std::string_view sv : getter(*p)) {
            if (sv == val) return true;
        }
    }
    return false;
}

bool layer_has_in_packs(const detail::ResolvedPacks &rp, std::string_view key, std::string_view val) noexcept {
    const std::span<const packs::ToolkitPack *const> tks(rp.toolkits);
    const std::span<const packs::LanguagePack *const> lgs(rp.languages);
    if (key == "currency_prefixes") return pack_contains(lgs, [](const auto &p) { return p.currency_prefixes; }, val);
    if (key == "purchase_cues") return pack_contains(lgs, [](const auto &p) { return p.purchase_cues; }, val);
    if (key == "non_price_number_exclusions") return pack_contains(lgs, [](const auto &p) { return p.non_price_number_exclusions; }, val);
    if (key == "css_semantic_bigrams") return pack_contains(lgs, [](const auto &p) { return p.css_semantic_bigrams; }, val);
    if (key == "generic_classes") return pack_contains(tks, [](const auto &p) { return p.generic_classes; }, val);
    if (key == "utility_class_prefixes") return pack_contains(tks, [](const auto &p) { return p.utility_class_prefixes; }, val);
    if (key == "non_semantic_class_prefixes") return pack_contains(tks, [](const auto &p) { return p.non_semantic_class_prefixes; }, val);
    if (key == "non_semantic_exact_classes") return pack_contains(tks, [](const auto &p) { return p.non_semantic_exact_classes; }, val);
    if (key == "plumbing_exact_attrs") return pack_contains(tks, [](const auto &p) { return p.plumbing_exact_attrs; }, val);
    if (key == "analytics_attr_prefixes") return pack_contains(tks, [](const auto &p) { return p.analytics_attr_prefixes; }, val);
    if (key == "transient_state_classes") return pack_contains(tks, [](const auto &p) { return p.transient_state_classes; }, val);
    if (key == "transient_state_class_prefixes") return pack_contains(tks, [](const auto &p) { return p.transient_state_class_prefixes; }, val);
    if (key == "transient_state_class_substrings") return pack_contains(tks, [](const auto &p) { return p.transient_state_class_substrings; }, val);
    if (key == "css_short_semantic_tokens") return pack_contains(tks, [](const auto &p) { return p.css_short_semantic_tokens; }, val);
    if (key == "css_semantic_prefixes") return pack_contains(tks, [](const auto &p) { return p.css_semantic_prefixes; }, val);
    if (key == "css_hash_prefixes") return pack_contains(tks, [](const auto &p) { return p.css_hash_prefixes; }, val);
    return false;
}

} // namespace

RuntimeContextData RuntimeContextData::defaults() {
    RuntimeContextData d;
    for (std::string_view id : packs::default_toolkit_ids()) {
        d.toolkits.emplace_back(id);
    }
    for (std::string_view id : packs::default_language_ids()) {
        d.languages.emplace_back(id);
    }
    d.type_inference_min_ratio = 0.70f;
    d.css_obfuscation_threshold = 0.70f;
    d.css_min_hash_length = 5;
    d.css_max_utility_length = 4;
    return d;
}

std::shared_ptr<const CompiledContext> CompiledContext::compile(const RuntimeContextData &data) {
    auto out = std::make_shared<CompiledContext>();
    const detail::ResolvedPacks rp = detail::ResolvedPacks::from(data);
    const std::span<const packs::ToolkitPack *const> tks(rp.toolkits);
    const std::span<const packs::LanguagePack *const> lgs(rp.languages);

    for (const auto *p : tks) {
        out->toolkit_mask |= p->bit;
    }

    const auto resolved_tag_slots =
        detail::resolve_language_map(lgs, data.tag_slot_names, [](const auto &p) { return p.tag_slot_names; });
    const auto resolved_type_slots =
        detail::resolve_language_map(lgs, data.type_slot_names, [](const auto &p) { return p.type_slot_names; });
    const std::string_view resolved_default_slot = detail::resolve_default_slot_name(lgs, data);

    // Pass 1: compute exact arena bytes needed (only non-rodata or non-lowercase-folded strings)
    // so `out->arena` never reallocates.
    size_t total_bytes = data.default_slot_name_overridden ? resolved_default_slot.size() : 0;
    auto count_layered = [&](auto packs_span, const ListLayer &layer, auto getter, bool lowercase) {
        detail::for_each_layered_item(packs_span, layer, getter, [&](std::string_view sv, bool is_rodata) {
            if (is_rodata && (!lowercase || is_ascii_lower(sv))) {
                return;
            }
            total_bytes += lowercase ? (sv.size() * 2 + 4) : sv.size();
        });
    };

    count_layered(lgs, data.currency_prefixes, [](const auto &p) { return p.currency_prefixes; }, false);
    count_layered(lgs, data.purchase_cues, [](const auto &p) { return p.purchase_cues; }, true);
    count_layered(lgs, data.non_price_number_exclusions, [](const auto &p) { return p.non_price_number_exclusions; }, true);
    count_layered(tks, data.generic_classes, [](const auto &p) { return p.generic_classes; }, true);
    count_layered(tks, data.utility_class_prefixes, [](const auto &p) { return p.utility_class_prefixes; }, true);
    count_layered(tks, data.non_semantic_class_prefixes, [](const auto &p) { return p.non_semantic_class_prefixes; }, true);
    count_layered(tks, data.non_semantic_exact_classes, [](const auto &p) { return p.non_semantic_exact_classes; }, true);
    count_layered(tks, data.plumbing_exact_attrs, [](const auto &p) { return p.plumbing_exact_attrs; }, true);
    count_layered(tks, data.analytics_attr_prefixes, [](const auto &p) { return p.analytics_attr_prefixes; }, true);
    count_layered(tks, data.css_short_semantic_tokens, [](const auto &p) { return p.css_short_semantic_tokens; }, false);
    count_layered(tks, data.css_semantic_prefixes, [](const auto &p) { return p.css_semantic_prefixes; }, false);
    count_layered(tks, data.css_hash_prefixes, [](const auto &p) { return p.css_hash_prefixes; }, false);

    for (const auto &[k, v] : resolved_tag_slots) {
        total_bytes += k.size() * 2 + 4 + v.size();
    }
    for (const auto &[k, v] : resolved_type_slots) {
        total_bytes += v.size();
    }
    total_bytes += data.default_phone_country.size() + 8;

    out->arena.reserve(total_bytes);

    auto push_sv = [&](std::string_view s) -> std::string_view {
        const size_t off = out->arena.size();
        out->arena.append(s);
        return std::string_view(out->arena.data() + off, s.size());
    };

    auto intern_layered = [&](auto packs_span,
                              const ListLayer &layer,
                              auto getter,
                              std::vector<std::string_view> &dst,
                              bool lowercase) {
        detail::for_each_layered_item(packs_span, layer, getter, [&](std::string_view sv, bool is_rodata) {
            std::string_view resolved;
            if (is_rodata && (!lowercase || is_ascii_lower(sv))) {
                resolved = sv;
            } else if (lowercase) {
                resolved = push_sv(common::fold_case_utf8(sv));
            } else {
                resolved = push_sv(sv);
            }
            push_unique_sv(dst, resolved);
        });
    };

    intern_layered(lgs, data.currency_prefixes, [](const auto &p) { return p.currency_prefixes; }, out->currency_prefixes, false);
    out->currency_prefixes_set.build(out->currency_prefixes);
    out->type_inference_min_ratio = std::clamp(data.type_inference_min_ratio, 0.0f, 1.0f);

    intern_layered(lgs, data.purchase_cues, [](const auto &p) { return p.purchase_cues; }, out->purchase_cues, true);
    intern_layered(lgs, data.non_price_number_exclusions, [](const auto &p) { return p.non_price_number_exclusions; }, out->non_price_number_exclusions, true);

    intern_layered(tks, data.generic_classes, [](const auto &p) { return p.generic_classes; }, out->generic_classes, true);
    out->generic_classes_set.build(out->generic_classes);
    intern_layered(tks, data.utility_class_prefixes, [](const auto &p) { return p.utility_class_prefixes; }, out->utility_class_prefixes, true);
    out->utility_class_prefixes_set.build(out->utility_class_prefixes);
    intern_layered(tks, data.non_semantic_class_prefixes, [](const auto &p) { return p.non_semantic_class_prefixes; }, out->non_semantic_class_prefixes, true);
    intern_layered(tks, data.non_semantic_exact_classes, [](const auto &p) { return p.non_semantic_exact_classes; }, out->non_semantic_exact_classes, true);

    out->tag_slot_names.reserve(resolved_tag_slots.size());
    for (const auto &[k, v] : resolved_tag_slots) {
        if (!k.empty() && !v.empty()) {
            out->tag_slot_names.emplace_back(push_sv(to_ascii_lower(k)), push_sv(v));
        }
    }
    std::sort(out->tag_slot_names.begin(), out->tag_slot_names.end(),
              [](const auto &a, const auto &b) { return a.first < b.first; });

    auto slot_type_index = [&](std::string_view k) -> size_t {
        const std::string ku = to_ascii_lower(k);
        if (ku == "text") return static_cast<size_t>(SlotType::TEXT);
        if (ku == "number") return static_cast<size_t>(SlotType::NUMBER);
        if (ku == "currency") return static_cast<size_t>(SlotType::CURRENCY);
        if (ku == "url") return static_cast<size_t>(SlotType::URL);
        if (ku == "iso_date") return static_cast<size_t>(SlotType::ISO_DATE);
        if (ku == "class_list") return static_cast<size_t>(SlotType::CLASS_LIST);
        if (ku == "phone") return static_cast<size_t>(SlotType::PHONE);
        if (ku == "email") return static_cast<size_t>(SlotType::EMAIL);
        if (ku == "quantity") return static_cast<size_t>(SlotType::QUANTITY);
        if (ku == "duration") return static_cast<size_t>(SlotType::DURATION);
        if (ku == "boolean") return static_cast<size_t>(SlotType::BOOLEAN);
        if (ku == "percentage") return static_cast<size_t>(SlotType::PERCENTAGE);
        if (ku == "ip_address") return static_cast<size_t>(SlotType::IP_ADDRESS);
        if (ku == "uuid") return static_cast<size_t>(SlotType::UUID);
        if (ku == "geo_coords") return static_cast<size_t>(SlotType::GEO_COORDS);
        return kSlotTypeCount;
    };

    // Resolve locale presets + explicit overrides
    {
        const std::string loc = to_ascii_lower(data.locale);
        char preset_dec = '\0';
        char preset_thou = '\0';
        std::string_view preset_phone = "US";
        if (loc == "pt-br" || loc == "pt_br" || loc == "de-de" || loc == "de_de" ||
            loc == "es-es" || loc == "es_es" || loc == "it-it" || loc == "it_it") {
            preset_dec = ',';
            preset_thou = '.';
            if (loc.starts_with("pt")) preset_phone = "BR";
            else if (loc.starts_with("de")) preset_phone = "DE";
            else if (loc.starts_with("es")) preset_phone = "ES";
            else if (loc.starts_with("it")) preset_phone = "IT";
        } else if (loc == "fr-fr" || loc == "fr_fr") {
            preset_dec = ',';
            preset_thou = ' ';
            preset_phone = "FR";
        } else if (loc == "en-us" || loc == "en_us") {
            preset_dec = '.';
            preset_thou = ',';
            preset_phone = "US";
        } else if (loc == "en-gb" || loc == "en_gb") {
            preset_dec = '.';
            preset_thou = ',';
            preset_phone = "GB";
        } else if (loc == "ja-jp" || loc == "ja_jp") {
            preset_dec = '.';
            preset_thou = ',';
            preset_phone = "JP";
        }

        const std::string dec_str = to_ascii_lower(data.decimal_separator);
        if (dec_str == ".") out->decimal_separator = '.';
        else if (dec_str == ",") out->decimal_separator = ',';
        else out->decimal_separator = preset_dec;

        const std::string thou_str = to_ascii_lower(data.thousands_separator);
        if (thou_str == ",") out->thousands_separator = ',';
        else if (thou_str == ".") out->thousands_separator = '.';
        else if (thou_str == " " || thou_str == "space") out->thousands_separator = ' ';
        else out->thousands_separator = preset_thou;

        if (!data.default_phone_country.empty() &&
            !(data.default_phone_country == "US" && loc != "auto" && loc != "en-us" && loc != "en_us")) {
            std::string cc;
            cc.reserve(data.default_phone_country.size());
            for (unsigned char c : data.default_phone_country) {
                cc.push_back(static_cast<char>(common::ascii_toupper(c)));
            }
            out->default_phone_country = push_sv(cc);
        } else {
            out->default_phone_country = push_sv(preset_phone);
        }
    }

    for (const auto &[k, v] : resolved_type_slots) {
        if (v.empty()) continue;
        const size_t idx = slot_type_index(k);
        if (idx < out->type_slot_names.size()) {
            out->type_slot_names[idx] = push_sv(v);
        }
    }
    out->default_slot_name = data.default_slot_name_overridden
        ? push_sv(resolved_default_slot)
        : resolved_default_slot;

    intern_layered(tks, data.plumbing_exact_attrs, [](const auto &p) { return p.plumbing_exact_attrs; }, out->plumbing_exact_attrs, true);
    out->plumbing_exact_attrs_set.build(out->plumbing_exact_attrs);
    intern_layered(tks, data.analytics_attr_prefixes, [](const auto &p) { return p.analytics_attr_prefixes; }, out->analytics_attr_prefixes, true);
    out->analytics_attr_prefixes_set.build(out->analytics_attr_prefixes);

    intern_layered(tks, data.css_short_semantic_tokens, [](const auto &p) { return p.css_short_semantic_tokens; }, out->css_short_semantic_tokens, false);
    out->css_short_semantic_tokens_set.build(out->css_short_semantic_tokens);
    intern_layered(tks, data.css_semantic_prefixes, [](const auto &p) { return p.css_semantic_prefixes; }, out->css_semantic_prefixes, false);
    out->css_semantic_prefixes_set.build(out->css_semantic_prefixes);

    std::vector<std::string_view> css_hash_prefixes;
    intern_layered(tks, data.css_hash_prefixes, [](const auto &p) { return p.css_hash_prefixes; }, css_hash_prefixes, false);
    out->css_hash_prefixes_set.build(css_hash_prefixes);

    out->css_bigram_mask.fill(0);
    detail::for_each_layered_item(
        lgs, data.css_semantic_bigrams,
        [](const auto &p) { return p.css_semantic_bigrams; },
        [&](std::string_view bg, bool) {
            if (bg.size() >= 2) {
                const unsigned char a = common::ascii_tolower(static_cast<unsigned char>(bg[0]));
                const unsigned char b = common::ascii_tolower(static_cast<unsigned char>(bg[1]));
                if (a >= 'a' && a <= 'z' && b >= 'a' && b <= 'z') {
                    out->css_bigram_mask[static_cast<size_t>(a - 'a')] |=
                        (1u << static_cast<unsigned>(b - 'a'));
                }
            }
        });
    out->css_obfuscation_threshold = std::clamp(data.css_obfuscation_threshold, 0.0f, 1.0f);
    out->css_min_hash_length = data.css_min_hash_length;
    out->css_max_utility_length = data.css_max_utility_length;

    // Compile unified Aho-Corasick + RE2 FilterMatchers directly from layered sources
    for (std::string_view cue : out->purchase_cues) out->purchase_cue_matcher.add_word(cue);
    for (const auto &re : data.purchase_cue_regexes) out->purchase_cue_matcher.add_regex(re);
    out->purchase_cue_matcher.compile();

    for (std::string_view ex : out->non_price_number_exclusions) out->non_price_exclusion_matcher.add_substring(ex);
    for (const auto &re : data.non_price_number_exclusion_regexes) out->non_price_exclusion_matcher.add_regex(re);
    out->non_price_exclusion_matcher.compile();

    for (std::string_view cls : out->non_semantic_exact_classes) out->non_semantic_class_matcher.add_exact(cls);
    for (std::string_view p : out->non_semantic_class_prefixes) out->non_semantic_class_matcher.add_prefix(p);
    for (const auto &re : data.non_semantic_class_regexes) out->non_semantic_class_matcher.add_regex(re);
    out->non_semantic_class_matcher.compile();

    for (std::string_view a : out->plumbing_exact_attrs) out->analytics_attr_matcher.add_exact(a);
    for (std::string_view p : out->analytics_attr_prefixes) out->analytics_attr_matcher.add_prefix(p);
    for (const auto &re : data.analytics_attr_regexes) out->analytics_attr_matcher.add_regex(re);
    out->analytics_attr_matcher.compile();

    detail::for_each_layered_item(
        tks, data.transient_state_classes,
        [](const auto &p) { return p.transient_state_classes; },
        [&](std::string_view cls, bool) { out->transient_class_matcher.add_exact(cls); });
    detail::for_each_layered_item(
        tks, data.transient_state_class_prefixes,
        [](const auto &p) { return p.transient_state_class_prefixes; },
        [&](std::string_view p, bool) { out->transient_class_matcher.add_prefix(p); });
    detail::for_each_layered_item(
        tks, data.transient_state_class_substrings,
        [](const auto &p) { return p.transient_state_class_substrings; },
        [&](std::string_view sub, bool) { out->transient_class_matcher.add_substring(sub); });
    for (const auto &re : data.transient_state_class_regexes) out->transient_class_matcher.add_regex(re);
    out->transient_class_matcher.compile();

    for (const auto &re : data.hashed_class_regexes) out->hashed_class_matcher.add_regex(re);
    out->hashed_class_matcher.compile();

    for (const auto &[k, patterns] : data.type_pattern_regexes) {
        const size_t idx = slot_type_index(k);
        if (idx < out->type_pattern_matchers.size()) {
            for (const auto &re : patterns) {
                out->type_pattern_matchers[idx].add_regex(re);
            }
        }
    }
    for (auto &m : out->type_pattern_matchers) {
        m.compile();
    }

    return out;
}

std::string_view CompiledContext::lookup_tag_slot(std::string_view tag) const noexcept {
    auto it = std::lower_bound(
        tag_slot_names.begin(), tag_slot_names.end(), tag,
        [](const auto &pair, std::string_view key) { return pair.first < key; });
    if (it != tag_slot_names.end() && it->first == tag) {
        return it->second;
    }
    return {};
}

std::string_view CompiledContext::lookup_type_slot(SlotType t) const noexcept {
    const size_t idx = static_cast<size_t>(t);
    if (idx < type_slot_names.size()) {
        return type_slot_names[idx];
    }
    return {};
}

bool CompiledContext::is_common_bigram(char a, char b) const noexcept {
    if (a < 'a' || a > 'z' || b < 'a' || b > 'z') {
        return false;
    }
    return (css_bigram_mask[static_cast<size_t>(a - 'a')] &
            (1u << static_cast<unsigned>(b - 'a'))) != 0;
}

RuntimeContext::RuntimeContext()
    : data_(RuntimeContextData::defaults()),
      snapshot_(CompiledContext::compile(data_)) {}

std::shared_ptr<const CompiledContext> RuntimeContext::snapshot() const noexcept {
    return snapshot_.load(std::memory_order_acquire);
}

void RuntimeContext::rebuild_locked() {
    auto next = CompiledContext::compile(data_);
    snapshot_.store(std::move(next), std::memory_order_release);
}

void RuntimeContext::reset() {
    std::lock_guard<std::mutex> lock(mu_);
    data_ = RuntimeContextData::defaults();
    rebuild_locked();
}

bool RuntimeContext::set_list(std::string_view key, std::span<const std::string> items) {
    std::lock_guard<std::mutex> lock(mu_);
    if (auto *layer = detail::find_list_layer(data_, key)) {
        layer->overridden = true;
        layer->items.assign(items.begin(), items.end());
        rebuild_locked();
        return true;
    }
    if (auto *raw = detail::find_raw_list_field(data_, key)) {
        raw->assign(items.begin(), items.end());
        rebuild_locked();
        return true;
    }
    return false;
}

bool RuntimeContext::add_list_item(std::string_view key, std::string item) {
    if (item.empty()) return false;
    std::lock_guard<std::mutex> lock(mu_);
    if (auto *layer = detail::find_list_layer(data_, key)) {
        const bool in_layer = std::find(layer->items.begin(), layer->items.end(), item) != layer->items.end();
        if (!in_layer) {
            bool in_pack = false;
            if (!layer->overridden) {
                const auto rp = detail::ResolvedPacks::from(data_);
                in_pack = layer_has_in_packs(rp, key, item);
            }
            if (!in_pack) {
                layer->items.push_back(std::move(item));
                rebuild_locked();
            }
        }
        return true;
    }
    if (auto *raw = detail::find_raw_list_field(data_, key)) {
        if (std::find(raw->begin(), raw->end(), item) == raw->end()) {
            raw->push_back(std::move(item));
            rebuild_locked();
        }
        return true;
    }
    return false;
}

bool RuntimeContext::set_map_entry(std::string_view map_key, std::string key, std::string val) {
    if (key.empty() || val.empty()) return false;
    std::lock_guard<std::mutex> lock(mu_);
    if (map_key == "tag_slot_names") {
        detail::upsert_sorted_pair(data_.tag_slot_names.entries, std::move(key), std::move(val));
        rebuild_locked();
        return true;
    }
    if (map_key == "type_slot_names") {
        detail::upsert_sorted_pair(data_.type_slot_names.entries, std::move(key), std::move(val));
        rebuild_locked();
        return true;
    }
    return false;
}

bool RuntimeContext::set_float(std::string_view key, float val) {
    std::lock_guard<std::mutex> lock(mu_);
    if (key == "type_inference_min_ratio") {
        data_.type_inference_min_ratio = val;
        rebuild_locked();
        return true;
    }
    if (key == "css_obfuscation_threshold") {
        data_.css_obfuscation_threshold = val;
        rebuild_locked();
        return true;
    }
    return false;
}

bool RuntimeContext::set_uint(std::string_view key, uint32_t val) {
    std::lock_guard<std::mutex> lock(mu_);
    if (key == "css_min_hash_length") {
        data_.css_min_hash_length = val;
        rebuild_locked();
        return true;
    }
    if (key == "css_max_utility_length") {
        data_.css_max_utility_length = val;
        rebuild_locked();
        return true;
    }
    return false;
}

namespace {
eidos_context &global_context_wrapper() {
    static eidos_context instance;
    return instance;
}
} // namespace

RuntimeContext &RuntimeContext::global() {
    return global_context_wrapper().impl;
}

const CompiledContext &RuntimeContext::default_snapshot() {
    static const std::shared_ptr<const CompiledContext> kDefault =
        CompiledContext::compile(RuntimeContextData::defaults());
    return *kDefault;
}

std::shared_ptr<const CompiledContext> RuntimeContext::resolve(
    const eidos_context *ctx) noexcept {
    return (ctx != nullptr) ? ctx->impl.snapshot() : global().snapshot();
}

} // namespace eidos

extern "C" eidos_context_t *eidos_global_context(void) {
    return &eidos::global_context_wrapper();
}
