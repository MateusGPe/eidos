#include "induction/slot_naming.hpp"

#include <array>
#include <cctype>

namespace eidos::induction {
namespace {

bool is_generic_or_utility_class(std::string_view raw_cls) {
    std::string lower;
    lower.reserve(raw_cls.size());
    for (unsigned char c : raw_cls) {
        lower.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : static_cast<char>(c));
    }
    const std::string_view cls = lower;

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
    constexpr std::array<std::string_view, 11> kNonSemanticPrefixes{
        "gtm", "ga-", "ga_", "track", "js-", "tooltiptrig", "trigger", "dropdown",
        "is-", "has-", "clearfix"
    };
    for (std::string_view p : kNonSemanticPrefixes) {
        if (cls.starts_with(p)) {
            return true;
        }
    }
    if (cls == "logged-out" || cls == "logged-in" || cls == "notpremium" || cls == "displaynone") {
        return true;
    }
    return false;
}

} // namespace

std::string_view trim_ascii(std::string_view s) noexcept {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) {
        s.remove_prefix(1);
    }
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
        s.remove_suffix(1);
    }
    return s;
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

std::string semantic_base_name(
    const SchemaNode &node,
    const SchemaNode *parent,
    SlotType inferred_type) {
    for (auto it = node.static_classes.rbegin(); it != node.static_classes.rend(); ++it) {
        if (node.tag_name == "a" && *it == "img") {
            continue;
        }
        if (!is_generic_or_utility_class(*it)) {
            return sanitize_identifier(*it);
        }
    }

    if (node.is_repeating && parent != nullptr) {
        for (auto it = parent->static_classes.rbegin(); it != parent->static_classes.rend(); ++it) {
            if (!is_generic_or_utility_class(*it)) {
                return sanitize_identifier(*it);
            }
        }
    }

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

    switch (inferred_type) {
        case SlotType::CURRENCY: return "price";
        case SlotType::URL: return "url";
        case SlotType::ISO_DATE: return "date";
        case SlotType::NUMBER: return "number";
        default: break;
    }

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

} // namespace eidos::induction
