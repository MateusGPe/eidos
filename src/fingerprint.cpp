#include "fingerprint.hpp"

#include <array>
#include <vector>

namespace eidos {
namespace {

constexpr bool is_ascii_digit(unsigned char c) noexcept {
    return c >= '0' && c <= '9';
}

constexpr bool is_ascii_lower(unsigned char c) noexcept {
    return c >= 'a' && c <= 'z';
}

constexpr bool is_ascii_upper(unsigned char c) noexcept {
    return c >= 'A' && c <= 'Z';
}

constexpr bool is_hex_lower(unsigned char c) noexcept {
    return is_ascii_digit(c) || (c >= 'a' && c <= 'f');
}

constexpr bool is_base36_or_64_char(unsigned char c) noexcept {
    return is_ascii_digit(c) || is_ascii_lower(c) || is_ascii_upper(c) || c == '_' || c == '-';
}

bool looks_like_hash_suffix(std::string_view s, size_t min_len) noexcept {
    if (s.size() < min_len) {
        return false;
    }
    bool has_digit = false;
    bool has_lower = false;
    bool has_upper = false;
    for (unsigned char c : s) {
        if (!is_base36_or_64_char(c)) {
            return false;
        }
        has_digit |= is_ascii_digit(c);
        has_lower |= is_ascii_lower(c);
        has_upper |= is_ascii_upper(c);
    }
    return has_digit || (has_lower && has_upper);
}

void add_simhash_feature(std::array<int32_t, 64> &acc, uint64_t feature_hash, int32_t weight) noexcept {
    for (size_t b = 0; b < 64; ++b) {
        if ((feature_hash >> b) & 1ULL) {
            acc[b] += weight;
        } else {
            acc[b] -= weight;
        }
    }
}

} // namespace

bool is_hashed_class(std::string_view token) noexcept {
    if (token.empty()) {
        return false;
    }

    // Tailwind arbitrary value syntax e.g. w-[120px], bg-[#1a2b3c]
    if (token.find('[') != std::string_view::npos && token.find(']') != std::string_view::npos) {
        return true;
    }

    // Well-known CSS-in-JS prefixes (Emotion, Styled-Components, Next/JSX)
    constexpr std::array<std::string_view, 5> kPrefixes{
        "css-", "sc-", "jsx-", "emotion-", "styled-"
    };
    for (std::string_view prefix : kPrefixes) {
        if (token.size() > prefix.size() + 3 && token.starts_with(prefix)) {
            return true;
        }
    }

    // CSS Modules double-underscore hash suffix e.g. Card_root__a7B2c
    const size_t dunder = token.rfind("__");
    if (dunder != std::string_view::npos && dunder > 0) {
        const std::string_view suffix = token.substr(dunder + 2);
        if (looks_like_hash_suffix(suffix, 4)) {
            return true;
        }
    }

    // Leading underscore hash token e.g. _1x9a2bc, _3xK9zQ
    if (token[0] == '_' && looks_like_hash_suffix(token.substr(1), 5)) {
        return true;
    }

    // Standalone unhyphenated high-entropy random token (mixed upper+lower+digit, len >= 6)
    if (token.find('-') == std::string_view::npos && token.size() >= 6) {
        bool has_digit = false;
        bool has_lower = false;
        bool has_upper = false;
        bool all_hex_or_alnum = true;
        bool all_hex = true;
        for (unsigned char c : token) {
            if (!is_ascii_digit(c) && !is_ascii_lower(c) && !is_ascii_upper(c)) {
                all_hex_or_alnum = false;
                break;
            }
            has_digit |= is_ascii_digit(c);
            has_lower |= is_ascii_lower(c);
            has_upper |= is_ascii_upper(c);
            all_hex &= is_hex_lower(c);
        }
        if (all_hex_or_alnum) {
            if (has_digit && has_lower && has_upper) {
                return true;
            }
            if (token.size() >= 8 && all_hex && has_digit && has_lower) {
                return true;
            }
        }
    }

    return false;
}

void compute_merkle_hashes(FlatDom &dom) noexcept {
    for (size_t i = dom.nodes.size(); i-- > 0;) {
        FlatNode &node = dom.nodes[i];
        uint64_t h = mix64(
            (static_cast<uint64_t>(node.kind) << 32) |
            static_cast<uint64_t>(node.tag_id));
        uint64_t child_count = 0;
        for (uint32_t c = node.first_child_idx;
             c != EIDOS_NO_NODE;
             c = dom.nodes[c].next_sibling_idx) {
            h = mix64(h ^ (dom.nodes[c].merkle_hash + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2)));
            ++child_count;
        }
        h = mix64(h ^ child_count);
        node.merkle_hash = (h == 0) ? 1ULL : h;
    }
}

void compute_simhashes(FlatDom &dom, const StringInterner &interner, bool ignore_hashed_classes) {
    if (dom.nodes.empty()) {
        return;
    }

    std::vector<uint8_t> token_is_hashed;
    if (ignore_hashed_classes) {
        token_is_hashed.assign(interner.size(), 0);
        for (size_t id = 1; id < interner.size(); ++id) {
            if (is_hashed_class(interner.resolve(static_cast<uint32_t>(id)))) {
                token_is_hashed[id] = 1;
            }
        }
    }

    constexpr uint16_t kMaxRelDepth = 16;
    constexpr size_t kSeenCap = 512;
    constexpr size_t kSeenMask = kSeenCap - 1;
    std::vector<uint64_t> seen_keys(kSeenCap, 0);
    std::vector<uint32_t> seen_gen(kSeenCap, 0);
    uint32_t gen = 0;

    const size_t n = dom.nodes.size();

    for (size_t u = 0; u < n; ++u) {
        if (gen == UINT32_MAX) {
            std::fill(seen_gen.begin(), seen_gen.end(), 0);
            gen = 1;
        } else {
            ++gen;
        }

        auto add_unique = [&](std::array<int32_t, 64> &acc, uint64_t f, int32_t weight) noexcept {
            size_t pos = static_cast<size_t>(f) & kSeenMask;
            for (size_t probe = 0; probe < 16; ++probe) {
                const size_t idx = (pos + probe) & kSeenMask;
                if (seen_gen[idx] != gen) {
                    seen_gen[idx] = gen;
                    seen_keys[idx] = f;
                    add_simhash_feature(acc, f, weight);
                    return;
                }
                if (seen_keys[idx] == f) {
                    return;
                }
            }
            add_simhash_feature(acc, f, weight);
        };

        const FlatNode &root = dom.nodes[u];
        const size_t end = std::min(n, u + static_cast<size_t>(root.subtree_size));
        std::array<int32_t, 64> acc{};

        for (size_t v = u; v < end; ++v) {
            const FlatNode &cur = dom.nodes[v];
            const uint16_t rel_depth = cur.depth - root.depth;
            if (rel_depth > kMaxRelDepth) {
                v += static_cast<size_t>(cur.subtree_size) - 1;
                continue;
            }

            if (cur.kind == FlatNodeKind::TEXT) {
                const uint64_t f = mix64((static_cast<uint64_t>(rel_depth) << 48) | 0x100000001ULL);
                add_unique(acc, f, 1);
            } else {
                const uint64_t tag_feat = mix64(
                    (static_cast<uint64_t>(rel_depth) << 48) |
                    static_cast<uint64_t>(cur.tag_id));
                add_unique(acc, tag_feat, 2);

                for (uint16_t ci = 0; ci < cur.class_span_len; ++ci) {
                    const uint32_t tok_id = dom.class_token_ids[cur.class_span_offset + ci];
                    if (ignore_hashed_classes && tok_id < token_is_hashed.size() &&
                        token_is_hashed[tok_id] != 0) {
                        continue;
                    }
                    const uint64_t cls_feat = mix64(
                        (static_cast<uint64_t>(rel_depth) << 48) ^
                        (static_cast<uint64_t>(cur.tag_id) << 24) ^
                        (static_cast<uint64_t>(tok_id) * 0x9e3779b185ebca87ULL));
                    add_unique(acc, cls_feat, 3);
                }
            }
        }

        uint64_t sig = 0;
        for (size_t b = 0; b < 64; ++b) {
            if (acc[b] > 0) {
                sig |= (1ULL << b);
            }
        }
        dom.nodes[u].simhash = sig;
    }
}

} // namespace eidos
