#include "fingerprint.hpp"
#include "css/class_classifier.hpp"

#include <array>
#include <limits>
#include <vector>

namespace eidos {
namespace {

inline void add_simhash_feature(std::array<int32_t, 64> &acc, uint64_t feature_hash, int32_t weight) noexcept {
    const int32_t w2 = weight * 2;
    for (size_t b = 0; b < 64; ++b) {
        acc[b] += static_cast<int32_t>((feature_hash >> b) & 1ULL) * w2 - weight;
    }
}

} // namespace

bool is_hashed_class(std::string_view token) noexcept {
    return css_heuristics::classify_class_name(token).is_obfuscated;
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

    std::vector<uint64_t> token_hashes(interner.size(), 0);
    for (size_t id = 1; id < interner.size(); ++id) {
        token_hashes[id] = fnv1a_64(interner.resolve(static_cast<uint32_t>(id)));
    }

    std::vector<uint8_t> token_is_hashed;
    if (ignore_hashed_classes) {
        std::vector<uint32_t> token_counts(interner.size(), 0);
        for (uint32_t cid : dom.class_token_ids) {
            if (cid < token_counts.size()) {
                ++token_counts[cid];
            }
        }
        token_is_hashed.assign(interner.size(), 0);
        for (size_t id = 1; id < interner.size(); ++id) {
            if (css_heuristics::classify_class_name(
                    interner.resolve(static_cast<uint32_t>(id)),
                    {},
                    token_counts[id])
                    .is_obfuscated) {
                token_is_hashed[id] = 1;
            }
        }
    }

    constexpr uint16_t kMaxRelDepth = 16;
    constexpr size_t kSeenCap = 512;
    constexpr size_t kSeenMask = kSeenCap - 1;
    std::array<uint64_t, kSeenCap> seen_keys{};
    std::array<uint32_t, kSeenCap> seen_gen{};
    uint32_t gen = 0;

    std::array<uint64_t, kMaxRelDepth + 1> text_feats{};
    for (uint16_t d = 0; d <= kMaxRelDepth; ++d) {
        text_feats[d] = mix64((static_cast<uint64_t>(d) << 48) | 0x100000001ULL);
    }

    const size_t n = dom.nodes.size();

    for (size_t u = 0; u < n; ++u) {
        if (gen == UINT32_MAX) {
            seen_gen.fill(0);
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
                add_unique(acc, text_feats[rel_depth], 1);
            } else {
                const uint64_t tag_h = (cur.tag_id < token_hashes.size())
                    ? token_hashes[cur.tag_id]
                    : static_cast<uint64_t>(cur.tag_id);
                const uint64_t tag_feat = mix64(
                    (static_cast<uint64_t>(rel_depth) << 48) ^ tag_h);
                add_unique(acc, tag_feat, 2);

                for (uint16_t ci = 0; ci < cur.class_span_len; ++ci) {
                    const uint32_t tok_id = dom.class_token_ids[cur.class_span_offset + ci];
                    if (ignore_hashed_classes && tok_id < token_is_hashed.size() &&
                        token_is_hashed[tok_id] != 0) {
                        continue;
                    }
                    const uint64_t tok_h = (tok_id < token_hashes.size())
                        ? token_hashes[tok_id]
                        : static_cast<uint64_t>(tok_id);
                    const uint64_t cls_feat = mix64(
                        (static_cast<uint64_t>(rel_depth) << 48) ^
                        (tag_h * 0x9e3779b185ebca87ULL) ^
                        (tok_h * 0xbf58476d1ce4e5b9ULL));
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

MinHashSig compute_subtree_minhash(
    const FlatDom &dom,
    uint32_t root_idx,
    const StringInterner &interner,
    bool ignore_hashed_classes) {
    MinHashSig sig;
    sig.fill(std::numeric_limits<uint32_t>::max());
    if (root_idx >= dom.nodes.size()) {
        return sig;
    }

    auto feed_shingle = [&](uint64_t sh) noexcept {
        for (size_t k = 0; k < sig.size(); ++k) {
            const uint64_t h = mix64(sh ^ (static_cast<uint64_t>(k + 1) * 0x517cc1b727220a95ULL));
            const uint32_t val = static_cast<uint32_t>(h ^ (h >> 32));
            if (val < sig[k]) {
                sig[k] = val;
            }
        }
    };

    const uint32_t end = std::min<uint32_t>(
        static_cast<uint32_t>(dom.nodes.size()),
        root_idx + dom.nodes[root_idx].subtree_size);

    for (uint32_t u = root_idx; u < end; ++u) {
        const FlatNode &pn = dom.nodes[u];
        if (pn.kind != FlatNodeKind::ELEMENT) {
            continue;
        }
        const uint64_t pn_tag_h = fnv1a_64(interner.resolve(pn.tag_id));
        if (u == root_idx && pn.first_child_idx == EIDOS_NO_NODE) {
            feed_shingle(mix64(0x13579bdfULL ^ pn_tag_h));
        }
        bool has_prev_child = false;
        uint64_t prev_child_tag_h = 0;
        for (uint32_t c = pn.first_child_idx; c != EIDOS_NO_NODE; c = dom.nodes[c].next_sibling_idx) {
            const FlatNode &cn = dom.nodes[c];
            if (cn.kind != FlatNodeKind::ELEMENT) {
                continue;
            }
            const uint64_t cn_tag_h = fnv1a_64(interner.resolve(cn.tag_id));
            feed_shingle(mix64((pn_tag_h * 0x9e3779b185ebca87ULL) ^ cn_tag_h));
            for (uint16_t ci = 0; ci < cn.class_span_len; ++ci) {
                const uint32_t tok_id = dom.class_token_ids[cn.class_span_offset + ci];
                const std::string_view tok_sv = interner.resolve(tok_id);
                if (!ignore_hashed_classes || !is_hashed_class(tok_sv)) {
                    const uint64_t tok_h = fnv1a_64(tok_sv);
                    feed_shingle(mix64((cn_tag_h * 0x9e3779b185ebca87ULL) ^
                                       (tok_h * 0xbf58476d1ce4e5b9ULL)));
                }
            }
            if (has_prev_child) {
                feed_shingle(mix64(0xfeedfaceULL ^
                                   (prev_child_tag_h * 0x9e3779b185ebca87ULL) ^
                                   cn_tag_h));
            }
            prev_child_tag_h = cn_tag_h;
            has_prev_child = true;
        }
    }
    return sig;
}

double minhash_jaccard(const MinHashSig &a, const MinHashSig &b) noexcept {
    size_t eq = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i] == b[i]) {
            ++eq;
        }
    }
    return static_cast<double>(eq) / static_cast<double>(a.size());
}

} // namespace eidos
