#include "flat_dom.hpp"
#include "common/utf8_text.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <limits>
#include <string>
#include <vector>

namespace eidos {
namespace {

constexpr bool is_ascii_space(unsigned char c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

bool is_ignored_tag(std::string_view tag_lower) noexcept {
    return tag_lower == "script" || tag_lower == "style" ||
           tag_lower == "noscript" || tag_lower == "template";
}

bool iequals_ascii(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        unsigned char ca = static_cast<unsigned char>(a[i]);
        unsigned char cb = static_cast<unsigned char>(b[i]);
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        if (ca != cb) {
            return false;
        }
    }
    return true;
}

bool is_event_handler_attr(std::string_view name_lower) noexcept {
    if (name_lower.size() <= 4 || name_lower[0] != 'o' || name_lower[1] != 'n') {
        return false;
    }
    static constexpr std::array<std::string_view, 106> kEventAttrs{
        "onabort", "onafterprint", "onanimationend", "onanimationiteration", "onanimationstart",
        "onauxclick", "onbeforeinput", "onbeforeprint", "onbeforeunload", "onblur",
        "oncancel", "oncanplay", "oncanplaythrough", "onchange", "onclick",
        "onclose", "oncontextmenu", "oncopy", "oncuechange", "oncut",
        "ondblclick", "ondrag", "ondragend", "ondragenter", "ondragleave",
        "ondragover", "ondragstart", "ondrop", "ondurationchange", "onemptied",
        "onended", "onerror", "onfocus", "onfocusin", "onfocusout",
        "onformdata", "ongotpointercapture", "onhashchange", "oninput", "oninvalid",
        "onkeydown", "onkeypress", "onkeyup", "onlanguagechange", "onload",
        "onloadeddata", "onloadedmetadata", "onloadstart", "onlostpointercapture", "onmessage",
        "onmessageerror", "onmousedown", "onmouseenter", "onmouseleave", "onmousemove",
        "onmouseout", "onmouseover", "onmouseup", "onoffline", "ononline",
        "onpagehide", "onpageshow", "onpaste", "onpause", "onplay",
        "onplaying", "onpointercancel", "onpointerdown", "onpointerenter", "onpointerleave",
        "onpointermove", "onpointerout", "onpointerover", "onpointerup", "onpopstate",
        "onprogress", "onratechange", "onreset", "onresize", "onscroll",
        "onscrollend", "onsecuritypolicyviolation", "onseeked", "onseeking", "onselect",
        "onselectionchange", "onselectstart", "onslotchange", "onstalled", "onstorage",
        "onsubmit", "onsuspend", "ontimeupdate", "ontoggle", "ontouchcancel",
        "ontouchend", "ontouchmove", "ontouchstart", "ontransitioncancel", "ontransitionend",
        "ontransitionrun", "ontransitionstart", "onunload", "onvolumechange", "onwaiting",
        "onwheel"
    };
    return std::binary_search(kEventAttrs.begin(), kEventAttrs.end(), name_lower);
}

void append_normalized_text(std::string_view raw, std::string &arena,
                            uint32_t &out_off, uint32_t &out_len) {
    raw = eidos::common::trim_ws(raw);
    out_off = static_cast<uint32_t>(arena.size());
    bool in_space = true; // Trim leading whitespace
    for (unsigned char c : raw) {
        if (is_ascii_space(c)) {
            if (!in_space) {
                arena.push_back(' ');
                in_space = true;
            }
        } else {
            arena.push_back(static_cast<char>(c));
            in_space = false;
        }
    }
    if (arena.size() > out_off && arena.back() == ' ') {
        arena.pop_back();
    }
    out_len = static_cast<uint32_t>(arena.size() - out_off);
}

void tokenize_classes(std::string_view class_val, StringInterner &interner,
                      std::vector<uint32_t> &class_token_ids,
                      uint32_t &out_off, uint16_t &out_len) {
    out_off = static_cast<uint32_t>(class_token_ids.size());
    size_t i = 0;
    const size_t n = class_val.size();
    while (i < n) {
        while (i < n && is_ascii_space(static_cast<unsigned char>(class_val[i]))) {
            ++i;
        }
        if (i >= n) {
            break;
        }
        const size_t start = i;
        while (i < n && !is_ascii_space(static_cast<unsigned char>(class_val[i]))) {
            ++i;
        }
        const std::string_view tok = class_val.substr(start, i - start);
        const uint32_t tok_id = interner.intern(tok);
        if (tok_id != 0) {
            bool duplicate = false;
            for (size_t k = out_off; k < class_token_ids.size(); ++k) {
                if (class_token_ids[k] == tok_id) {
                    duplicate = true;
                    break;
                }
            }
            if (!duplicate &&
                (class_token_ids.size() - out_off) < std::numeric_limits<uint16_t>::max()) {
                class_token_ids.push_back(tok_id);
            }
        }
    }
    out_len = static_cast<uint16_t>(class_token_ids.size() - out_off);
}

// Zero-copy attribute value view under Lexbor; falls back to lxq::dom::attrValue on Libxml2.
std::string_view attr_value_sv(lxq::NativeAttrPtr attr, lxq::NativeDocPtr ndoc, std::string &scratch) {
#if defined(LXQ_BACKEND_LEXBOR)
    (void)ndoc;
    (void)scratch;
    if (attr == nullptr) {
        return {};
    }
    size_t len = 0;
    const lxb_char_t *val = lxb_dom_attr_value(attr, &len);
    return (val != nullptr && len > 0)
        ? std::string_view(reinterpret_cast<const char *>(val), len)
        : std::string_view{};
#else
    scratch = lxq::dom::attrValue(attr, ndoc);
    return scratch;
#endif
}

void link_child(FlatDom &out, std::vector<uint32_t> &last_child_per_node,
                uint32_t parent_idx, uint32_t child_idx) noexcept {
    if (parent_idx == EIDOS_NO_NODE) {
        return;
    }
    const uint32_t prev_last = last_child_per_node[parent_idx];
    if (prev_last == EIDOS_NO_NODE) {
        out.nodes[parent_idx].first_child_idx = child_idx;
    } else {
        out.nodes[prev_last].next_sibling_idx = child_idx;
    }
    last_child_per_node[parent_idx] = child_idx;
}

} // namespace

bool ingest_document(const Document &doc, StringInterner &interner, FlatDom &out, IngestScratch &scratch) {
    out.clear();
    if (!doc.isValid()) {
        return false;
    }

    lxq::NativeDocPtr ndoc = doc.getNativeDoc();
    lxq::NativeNodePtr root = doc.getNativeRoot();
    if (ndoc == nullptr || root == nullptr) {
        return false;
    }

    auto &stack = scratch.stack;
    auto &last_child_per_node = scratch.last_child_per_node;
    stack.clear();
    last_child_per_node.clear();
    if (stack.capacity() < 128) stack.reserve(128);
    if (out.nodes.capacity() < 512) out.nodes.reserve(512);
    if (out.class_token_ids.capacity() < 512) out.class_token_ids.reserve(512);
    if (out.attrs.capacity() < 256) out.attrs.reserve(256);
    if (out.text_arena.capacity() < 4096) out.text_arena.reserve(4096);
    if (last_child_per_node.capacity() < 512) last_child_per_node.reserve(512);
    stack.push_back({root, EIDOS_NO_NODE, 0});

    while (!stack.empty()) {
        const IngestScratch::Frame frame = stack.back();
        stack.pop_back();

        const lxq::NodeType nt = lxq::dom::nodeType(frame.node);
        if (nt == lxq::NodeType::Element) {
            const std::string_view raw_tag = lxq::dom::localName(frame.node);
            if (raw_tag.empty()) {
                continue;
            }
            const uint32_t tag_id = interner.intern_lower(raw_tag);
            const std::string_view tag_lower = interner.resolve(tag_id);
            if (is_ignored_tag(tag_lower)) {
                continue;
            }

            const uint32_t my_idx = static_cast<uint32_t>(out.nodes.size());
            FlatNode fn;
            fn.kind = FlatNodeKind::ELEMENT;
            fn.depth = frame.depth;
            fn.tag_id = tag_id;
            fn.parent_idx = frame.parent_idx;

            fn.class_span_offset = static_cast<uint32_t>(out.class_token_ids.size());
            fn.attr_span_offset = static_cast<uint32_t>(out.attrs.size());

            for (lxq::NativeAttrPtr attr = lxq::dom::firstAttr(frame.node);
                 attr != nullptr;
                 attr = lxq::dom::nextAttr(attr)) {
                const std::string_view attr_name = lxq::dom::attrLocalName(attr);
                if (attr_name.empty()) {
                    continue;
                }
                if (iequals_ascii(attr_name, "class")) {
                    const std::string_view val = attr_value_sv(attr, ndoc, scratch.attr_scratch);
                    uint32_t c_off = 0;
                    uint16_t c_len = 0;
                    tokenize_classes(val, interner, out.class_token_ids, c_off, c_len);
                    fn.class_span_offset = c_off;
                    fn.class_span_len = c_len;
                    continue;
                }
                if (iequals_ascii(attr_name, "style")) {
                    continue;
                }
                const uint32_t name_id = interner.intern_lower(attr_name);
                const std::string_view name_lower = interner.resolve(name_id);
                if (is_event_handler_attr(name_lower)) {
                    continue;
                }
                if (fn.attr_span_len < std::numeric_limits<uint16_t>::max()) {
                    const std::string_view val = attr_value_sv(attr, ndoc, scratch.attr_scratch);
                    const uint32_t val_off = static_cast<uint32_t>(out.text_arena.size());
                    out.text_arena.append(val);
                    out.attrs.push_back(FlatAttr{
                        name_id,
                        val_off,
                        static_cast<uint32_t>(val.size())
                    });
                    ++fn.attr_span_len;
                }
            }

            out.nodes.push_back(fn);
            last_child_per_node.push_back(EIDOS_NO_NODE);
            link_child(out, last_child_per_node, frame.parent_idx, my_idx);

            const size_t stack_start = stack.size();
            const uint16_t child_depth =
                frame.depth < std::numeric_limits<uint16_t>::max()
                    ? static_cast<uint16_t>(frame.depth + 1)
                    : frame.depth;
            for (lxq::NativeNodePtr child = lxq::dom::firstChild(frame.node);
                 child != nullptr;
                 child = lxq::dom::nextSibling(child)) {
                stack.push_back({child, my_idx, child_depth});
            }
            std::reverse(stack.begin() + static_cast<std::ptrdiff_t>(stack_start), stack.end());
        } else if (nt == lxq::NodeType::Text || nt == lxq::NodeType::CData) {
            if (lxq::dom::isBlankNode(frame.node)) {
                continue;
            }
            const std::string_view raw = lxq::dom::textData(frame.node);
            uint32_t t_off = 0;
            uint32_t t_len = 0;
            append_normalized_text(raw, out.text_arena, t_off, t_len);
            if (t_len == 0) {
                continue;
            }

            const uint32_t my_idx = static_cast<uint32_t>(out.nodes.size());
            FlatNode fn;
            fn.kind = FlatNodeKind::TEXT;
            fn.depth = frame.depth;
            fn.tag_id = 0;
            fn.parent_idx = frame.parent_idx;
            fn.text_offset = t_off;
            fn.text_len = t_len;

            out.nodes.push_back(fn);
            last_child_per_node.push_back(EIDOS_NO_NODE);
            link_child(out, last_child_per_node, frame.parent_idx, my_idx);
        }
    }

    if (out.nodes.empty()) {
        return false;
    }

    // Bottom-up subtree_size sweep (valid because pre-order guarantees parent < child)
    for (size_t i = out.nodes.size(); i-- > 0;) {
        const uint32_t parent = out.nodes[i].parent_idx;
        if (parent != EIDOS_NO_NODE) {
            out.nodes[parent].subtree_size += out.nodes[i].subtree_size;
        }
    }

    return true;
}

bool ingest_document(const Document &doc, StringInterner &interner, FlatDom &out) {
    IngestScratch scratch;
    return ingest_document(doc, interner, out, scratch);
}

std::string collect_subtree_text(const FlatDom &dom, uint32_t node_idx) {
    if (node_idx >= dom.nodes.size()) {
        return {};
    }
    const FlatNode &root = dom.nodes[node_idx];
    if (root.kind == FlatNodeKind::TEXT) {
        return std::string(dom.text_view(root));
    }
    const uint32_t end_idx = node_idx + root.subtree_size;
    std::string result;
    for (uint32_t i = node_idx; i < end_idx && i < dom.nodes.size(); ++i) {
        const FlatNode &n = dom.nodes[i];
        if (n.kind == FlatNodeKind::TEXT && n.text_len > 0) {
            if (!result.empty()) {
                result.push_back(' ');
            }
            result.append(dom.text_view(n));
        }
    }
    return result;
}

} // namespace eidos
