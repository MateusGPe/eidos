#include "context/runtime_context.hpp"
#include "eidos.h"

#include <algorithm>
#include <cctype>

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

std::vector<std::string> *find_list_field(RuntimeContextData &d, std::string_view key) noexcept {
    if (key == "currency_prefixes") return &d.currency_prefixes;
    if (key == "purchase_cues") return &d.purchase_cues;
    if (key == "non_price_number_exclusions") return &d.non_price_number_exclusions;
    if (key == "generic_classes") return &d.generic_classes;
    if (key == "utility_class_prefixes") return &d.utility_class_prefixes;
    if (key == "non_semantic_class_prefixes") return &d.non_semantic_class_prefixes;
    if (key == "non_semantic_exact_classes") return &d.non_semantic_exact_classes;
    if (key == "plumbing_exact_attrs") return &d.plumbing_exact_attrs;
    if (key == "analytics_attr_prefixes") return &d.analytics_attr_prefixes;
    if (key == "css_short_semantic_tokens") return &d.css_short_semantic_tokens;
    if (key == "css_semantic_prefixes") return &d.css_semantic_prefixes;
    if (key == "css_hash_prefixes") return &d.css_hash_prefixes;
    if (key == "css_semantic_bigrams") return &d.css_semantic_bigrams;
    return nullptr;
}

} // namespace

RuntimeContextData RuntimeContextData::defaults() {
    RuntimeContextData d;
    d.currency_prefixes = {
        "R$", "$", "\xE2\x82\xAC", "\xC2\xA3", "\xC2\xA5", "\xE2\x82\xB9",
        "USD", "EUR", "GBP", "BRL", "JPY", "CAD"
    };
    d.type_inference_min_ratio = 0.70f;

    d.purchase_cues = {
        "buy", "cart", "comprar", "checkout", "add to bag", "price", "shop"
    };
    d.non_price_number_exclusions = {
        "rating", "stars", "review", "count", "qty"
    };

    d.generic_classes = {
        "card", "item", "row", "col", "wrapper", "container", "box", "inner",
        "flex", "grid", "block", "inline", "list", "entry", "post", "product",
        "rounded", "shadow", "border", "relative", "absolute", "hidden"
    };
    d.utility_class_prefixes = {
        "p-", "px-", "py-", "pt-", "pb-", "pl-", "pr-",
        "m-", "mx-", "my-", "mt-", "mb-", "ml-", "mr-",
        "w-", "h-", "gap-", "bg-"
    };
    d.non_semantic_class_prefixes = {
        "gtm", "ga-", "ga_", "track", "js-", "tooltiptrig", "trigger", "dropdown",
        "is-", "has-", "clearfix"
    };
    d.non_semantic_exact_classes = {
        "logged-out", "logged-in", "notpremium", "displaynone"
    };
    d.tag_slot_names = {
        {"h1", "heading"}, {"h2", "heading"}, {"h3", "heading"},
        {"h4", "heading"}, {"h5", "heading"}, {"h6", "heading"},
        {"a", "link"}, {"img", "image"}, {"time", "date"},
        {"dt", "term"}, {"dd", "detail"}, {"th", "cell"},
        {"td", "cell"}, {"li", "item"}, {"p", "description"}
    };
    d.type_slot_names = {
        {"CURRENCY", "price"},
        {"URL", "url"},
        {"ISO_DATE", "date"},
        {"NUMBER", "number"}
    };
    d.default_slot_name = "slot";

    d.plumbing_exact_attrs = {
        "id", "class", "style", "tabindex", "role", "aria-hidden", "data-poster"
    };
    d.analytics_attr_prefixes = {
        "data-gtm", "data-ga", "data-analytics", "data-track",
        "data-token", "data-entity", "data-label", "data-related",
        "data-action", "data-event", "data-click", "data-impression",
        "data-log", "gtm_", "ga_"
    };

    d.css_short_semantic_tokens = {
        "row", "col", "btn", "nav", "box", "img", "hdr", "ftr",
        "tag", "tab", "bar", "top", "sub", "cta", "ico", "svg",
        "msg", "err", "ok", "id", "ui", "hd", "bd", "ft",
        "h1", "h2", "h3", "h4", "h5", "h6"
    };
    d.css_semantic_prefixes = {
        "btn", "nav", "col-", "row", "grid", "flex", "text-", "bg-",
        "border-", "p-", "px-", "py-", "pt-", "pb-", "pl-", "pr-",
        "m-", "mx-", "my-", "mt-", "mb-", "ml-", "mr-", "w-", "h-",
        "icon", "card", "modal", "header", "footer", "sidebar"
    };
    d.css_hash_prefixes = {
        "css-", "sc-", "jsx-", "emotion-", "styled-",
        "svelte-", "astro-", "jss", "makeStyles-", "data-v-"
    };
    d.css_semantic_bigrams = {
        "th", "he", "in", "er", "an", "re", "on", "at",
        "en", "nd", "ti", "es", "or", "te", "of", "ed",
        "is", "it", "al", "ar", "st", "to", "nt", "ng",
        "se", "ha", "as", "ou", "io", "le", "co", "de",
        "bo", "rd", "fl", "ex", "gr", "id", "bt", "tn",
        "na", "av", "ca", "ad", "fo", "ot", "pr", "ro",
        "od", "uc", "ct", "em", "wr", "ra", "ap", "li"
    };
    d.css_obfuscation_threshold = 0.70f;
    d.css_min_hash_length = 5;
    d.css_max_utility_length = 4;
    return d;
}

std::shared_ptr<const CompiledContext> CompiledContext::compile(const RuntimeContextData &data) {
    auto out = std::make_shared<CompiledContext>();

    // First pass: compute exact arena size so `arena` never reallocates.
    size_t total_bytes = data.default_slot_name.size();
    auto count_list = [&](const std::vector<std::string> &vec) {
        for (const auto &s : vec) total_bytes += s.size();
    };
    count_list(data.currency_prefixes);
    count_list(data.purchase_cues);
    count_list(data.non_price_number_exclusions);
    count_list(data.generic_classes);
    count_list(data.utility_class_prefixes);
    count_list(data.non_semantic_class_prefixes);
    count_list(data.non_semantic_exact_classes);
    count_list(data.plumbing_exact_attrs);
    count_list(data.analytics_attr_prefixes);
    count_list(data.css_short_semantic_tokens);
    count_list(data.css_semantic_prefixes);
    count_list(data.css_hash_prefixes);
    for (const auto &[k, v] : data.tag_slot_names) {
        total_bytes += k.size() + v.size();
    }
    for (const auto &[k, v] : data.type_slot_names) {
        total_bytes += v.size();
    }

    out->arena.reserve(total_bytes);

    auto push_sv = [&](std::string_view s) -> std::string_view {
        const size_t off = out->arena.size();
        out->arena.append(s);
        return std::string_view(out->arena.data() + off, s.size());
    };

    auto push_list = [&](const std::vector<std::string> &src,
                         std::vector<std::string_view> &dst,
                         bool lowercase) {
        dst.reserve(src.size());
        for (const auto &s : src) {
            if (s.empty()) continue;
            if (lowercase) {
                dst.push_back(push_sv(to_ascii_lower(s)));
            } else {
                dst.push_back(push_sv(s));
            }
        }
    };

    push_list(data.currency_prefixes, out->currency_prefixes, false);
    out->type_inference_min_ratio = std::clamp(data.type_inference_min_ratio, 0.0f, 1.0f);

    push_list(data.purchase_cues, out->purchase_cues, true);
    push_list(data.non_price_number_exclusions, out->non_price_number_exclusions, true);

    push_list(data.generic_classes, out->generic_classes, true);
    push_list(data.utility_class_prefixes, out->utility_class_prefixes, true);
    push_list(data.non_semantic_class_prefixes, out->non_semantic_class_prefixes, true);
    push_list(data.non_semantic_exact_classes, out->non_semantic_exact_classes, true);

    out->tag_slot_names.reserve(data.tag_slot_names.size());
    for (const auto &[k, v] : data.tag_slot_names) {
        if (!k.empty() && !v.empty()) {
            out->tag_slot_names.emplace_back(push_sv(to_ascii_lower(k)), push_sv(v));
        }
    }
    std::sort(out->tag_slot_names.begin(), out->tag_slot_names.end(),
              [](const auto &a, const auto &b) { return a.first < b.first; });

    for (const auto &[k, v] : data.type_slot_names) {
        if (v.empty()) continue;
        const std::string ku = to_ascii_lower(k);
        if (ku == "currency") {
            out->type_slot_names[static_cast<size_t>(SlotType::CURRENCY)] = push_sv(v);
        } else if (ku == "url") {
            out->type_slot_names[static_cast<size_t>(SlotType::URL)] = push_sv(v);
        } else if (ku == "iso_date") {
            out->type_slot_names[static_cast<size_t>(SlotType::ISO_DATE)] = push_sv(v);
        } else if (ku == "number") {
            out->type_slot_names[static_cast<size_t>(SlotType::NUMBER)] = push_sv(v);
        } else if (ku == "text") {
            out->type_slot_names[static_cast<size_t>(SlotType::TEXT)] = push_sv(v);
        } else if (ku == "class_list") {
            out->type_slot_names[static_cast<size_t>(SlotType::CLASS_LIST)] = push_sv(v);
        }
    }
    out->default_slot_name = data.default_slot_name.empty()
        ? std::string_view("slot")
        : push_sv(data.default_slot_name);

    push_list(data.plumbing_exact_attrs, out->plumbing_exact_attrs, true);
    push_list(data.analytics_attr_prefixes, out->analytics_attr_prefixes, true);

    push_list(data.css_short_semantic_tokens, out->css_short_semantic_tokens, false);
    push_list(data.css_semantic_prefixes, out->css_semantic_prefixes, false);
    push_list(data.css_hash_prefixes, out->css_hash_prefixes, false);

    out->css_bigram_mask.fill(0);
    for (const auto &bg : data.css_semantic_bigrams) {
        if (bg.size() >= 2) {
            const unsigned char a = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(bg[0])));
            const unsigned char b = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(bg[1])));
            if (a >= 'a' && a <= 'z' && b >= 'a' && b <= 'z') {
                out->css_bigram_mask[static_cast<size_t>(a - 'a')] |= (1u << static_cast<unsigned>(b - 'a'));
            }
        }
    }
    out->css_obfuscation_threshold = std::clamp(data.css_obfuscation_threshold, 0.0f, 1.0f);
    out->css_min_hash_length = data.css_min_hash_length;
    out->css_max_utility_length = data.css_max_utility_length;

    return out;
}

bool CompiledContext::has_exact(
    std::span<const std::string_view> list, std::string_view val) noexcept {
    for (std::string_view item : list) {
        if (val == item) return true;
    }
    return false;
}

bool CompiledContext::has_prefix(
    std::span<const std::string_view> list, std::string_view val) noexcept {
    for (std::string_view p : list) {
        if (val.starts_with(p)) return true;
    }
    return false;
}

bool CompiledContext::has_semantic_prefix(
    std::span<const std::string_view> list, std::string_view token) noexcept {
    for (std::string_view prefix : list) {
        if (prefix.back() == '-') {
            if (token.starts_with(prefix)) return true;
        } else {
            if (token == prefix ||
                (token.starts_with(prefix) && token.size() > prefix.size() &&
                 token[prefix.size()] == '-')) {
                return true;
            }
        }
    }
    return false;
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
    auto *target = find_list_field(data_, key);
    if (!target) return false;
    target->assign(items.begin(), items.end());
    rebuild_locked();
    return true;
}

bool RuntimeContext::add_list_item(std::string_view key, std::string item) {
    if (item.empty()) return false;
    std::lock_guard<std::mutex> lock(mu_);
    auto *target = find_list_field(data_, key);
    if (!target) return false;
    if (std::find(target->begin(), target->end(), item) == target->end()) {
        target->push_back(std::move(item));
        rebuild_locked();
    }
    return true;
}

bool RuntimeContext::set_map_entry(std::string_view map_key, std::string key, std::string val) {
    if (key.empty() || val.empty()) return false;
    std::lock_guard<std::mutex> lock(mu_);
    if (map_key == "tag_slot_names") {
        data_.tag_slot_names[std::move(key)] = std::move(val);
        rebuild_locked();
        return true;
    }
    if (map_key == "type_slot_names") {
        data_.type_slot_names[std::move(key)] = std::move(val);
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
