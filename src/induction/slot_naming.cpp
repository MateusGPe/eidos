#include "induction/slot_naming.hpp"
#include "common/portability.hpp"
#include "common/utf8_text.hpp"
#include "packs/pack_dispatch.hpp"

#include <array>

namespace eidos::induction {
namespace {

bool is_generic_or_utility_class(std::string_view raw_cls, const CompiledContext &ctx) {
    if (ctx.non_semantic_class_matcher.matches(raw_cls)) {
        return true;
    }

    char stack_buf[128];
    std::string heap_lower;
    std::string_view cls;
    if (raw_cls.size() <= sizeof(stack_buf) && common::is_ascii_only(raw_cls)) {
        for (size_t i = 0; i < raw_cls.size(); ++i) {
            stack_buf[i] = static_cast<char>(
                common::ascii_tolower(static_cast<unsigned char>(raw_cls[i])));
        }
        cls = std::string_view(stack_buf, raw_cls.size());
    } else {
        heap_lower = common::fold_case_utf8(raw_cls);
        cls = heap_lower;
    }

    if (ctx.generic_classes_set.contains(cls)) {
        return true;
    }
    if (ctx.utility_class_prefixes_set.matches(cls)) {
        return true;
    }
    return packs::ActiveToolkitDispatcher::is_utility_class(ctx.toolkit_mask, cls);
}

} // namespace

std::string_view trim_ascii(std::string_view s) noexcept {
    while (!s.empty() && common::ascii_isspace(static_cast<unsigned char>(s.front()))) {
        s.remove_prefix(1);
    }
    while (!s.empty() && common::ascii_isspace(static_cast<unsigned char>(s.back()))) {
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
    SlotType inferred_type,
    const CompiledContext &ctx) {
    for (auto it = node.static_classes.rbegin(); it != node.static_classes.rend(); ++it) {
        if (node.tag_name == "a" && *it == "img") {
            continue;
        }
        if (!is_generic_or_utility_class(*it, ctx)) {
            return sanitize_identifier(*it);
        }
    }

    if (node.is_repeating && parent != nullptr) {
        for (auto it = parent->static_classes.rbegin(); it != parent->static_classes.rend(); ++it) {
            if (!is_generic_or_utility_class(*it, ctx)) {
                return sanitize_identifier(*it);
            }
        }
    }

    if (!node.tag_name.empty()) {
        const std::string_view mapped_tag = ctx.lookup_tag_slot(node.tag_name);
        if (!mapped_tag.empty()) {
            return std::string(mapped_tag);
        }
    }

    const std::string_view mapped_type = ctx.lookup_type_slot(inferred_type);
    if (!mapped_type.empty()) {
        return std::string(mapped_type);
    }

    if (!node.static_classes.empty()) {
        return sanitize_identifier(node.static_classes.front());
    }
    if (!node.tag_name.empty() && node.tag_name != "span" && node.tag_name != "div") {
        return sanitize_identifier(node.tag_name);
    }
    return std::string(ctx.default_slot_name);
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
