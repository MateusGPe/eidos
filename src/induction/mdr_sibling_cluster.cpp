#include "induction/mdr_sibling_cluster.hpp"
#include "common/html_tags.hpp"
#include "fingerprint.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <numeric>
#include <unordered_map>
#include <utility>

namespace eidos::detail {
namespace {

bool is_tok_hashed(uint32_t cid, std::span<const uint8_t> token_is_hashed) noexcept {
    return cid < token_is_hashed.size() && token_is_hashed[cid] != 0;
}

bool has_non_hashed_classes(const FlatDom &dom, uint32_t node_idx,
                            std::span<const uint8_t> token_is_hashed, bool ignore_hashed) noexcept {
    const FlatNode &n = dom.nodes[node_idx];
    for (uint16_t i = 0; i < n.class_span_len; ++i) {
        const uint32_t cid = dom.class_token_ids[n.class_span_offset + i];
        if (!ignore_hashed || !is_tok_hashed(cid, token_is_hashed)) {
            return true;
        }
    }
    return false;
}

bool share_any_non_hashed_class(const FlatDom &dom, uint32_t a_idx, uint32_t b_idx,
                                std::span<const uint8_t> token_is_hashed, bool ignore_hashed) noexcept {
    const FlatNode &a = dom.nodes[a_idx];
    const FlatNode &b = dom.nodes[b_idx];
    for (uint16_t i = 0; i < a.class_span_len; ++i) {
        const uint32_t ca = dom.class_token_ids[a.class_span_offset + i];
        if (ignore_hashed && is_tok_hashed(ca, token_is_hashed)) {
            continue;
        }
        for (uint16_t j = 0; j < b.class_span_len; ++j) {
            if (dom.class_token_ids[b.class_span_offset + j] == ca) {
                return true;
            }
        }
    }
    return false;
}

bool are_siblings_compatible(const FlatDom &dom, uint32_t a_idx, uint32_t b_idx,
                             std::span<const uint8_t> token_is_hashed, const MdrConfig &cfg) noexcept {
    const FlatNode &a = dom.nodes[a_idx];
    const FlatNode &b = dom.nodes[b_idx];
    if (a.tag_id != b.tag_id) {
        return false;
    }
    const bool a_has_cls = has_non_hashed_classes(dom, a_idx, token_is_hashed, cfg.ignore_hashed_classes);
    const bool b_has_cls = has_non_hashed_classes(dom, b_idx, token_is_hashed, cfg.ignore_hashed_classes);
    if (a.merkle_hash == b.merkle_hash && !a_has_cls && !b_has_cls) {
        return true;
    }

    if (a_has_cls && b_has_cls &&
        !share_any_non_hashed_class(dom, a_idx, b_idx, token_is_hashed, cfg.ignore_hashed_classes)) {
        return false;
    }

    if (hamming_distance(a.simhash, b.simhash) > cfg.simhash_max_hamming) {
        return false;
    }

    const uint32_t min_sz = std::min(a.subtree_size, b.subtree_size);
    const uint32_t max_sz = std::max(a.subtree_size, b.subtree_size);
    if (max_sz <= 4) {
        return true;
    }
    const double ratio = static_cast<double>(min_sz) / static_cast<double>(max_sz);
    if (a_has_cls && b_has_cls) {
        return ratio >= std::max(0.25, 0.5 * static_cast<double>(cfg.similarity_threshold));
    }
    return ratio >= static_cast<double>(cfg.similarity_threshold);
}

bool is_primitive_motif(std::span<const uint32_t> motif) noexcept {
    const size_t k = motif.size();
    for (size_t p = 1; p < k; ++p) {
        if (k % p != 0) {
            continue;
        }
        bool repeats = true;
        for (size_t i = p; i < k; ++i) {
            if (motif[i] != motif[i % p]) {
                repeats = false;
                break;
            }
        }
        if (repeats) {
            return false;
        }
    }
    return true;
}

} // namespace

double compute_record_richness(const FlatDom &dom, const RecordInstance &inst,
                               const StringInterner &interner) noexcept {
    uint32_t text_nodes = 0;
    uint32_t attr_signals = 0;
    uint32_t media_link_nodes = 0;
    for (uint32_t root_idx : inst.root_node_indices) {
        const uint32_t end = root_idx + dom.nodes[root_idx].subtree_size;
        for (uint32_t i = root_idx; i < end && i < dom.nodes.size(); ++i) {
            const FlatNode &n = dom.nodes[i];
            if (n.kind == FlatNodeKind::TEXT && n.text_len > 0) {
                ++text_nodes;
            } else if (n.kind == FlatNodeKind::ELEMENT) {
                if (n.attr_span_len > 0) {
                    ++attr_signals;
                }
                const std::string_view tag = interner.resolve(n.tag_id);
                if (common::is_media_or_link_tag(tag)) {
                    ++media_link_nodes;
                }
            }
        }
    }
    return static_cast<double>(text_nodes) +
           0.5 * static_cast<double>(attr_signals) +
           1.0 * static_cast<double>(media_link_nodes);
}

bool has_nav_chrome_ancestor(const FlatDom &dom, uint32_t node_idx,
                             const StringInterner &interner) noexcept {
    for (uint32_t cur = node_idx; cur != EIDOS_NO_NODE; cur = dom.nodes[cur].parent_idx) {
        const std::string_view tag = interner.resolve(dom.nodes[cur].tag_id);
        if (common::is_nav_chrome_tag(tag)) {
            return true;
        }
    }
    return false;
}

std::string build_container_group_key(const FlatDom &dom, uint32_t container_idx,
                                      std::span<const uint32_t> first_record_roots,
                                      const StringInterner &interner, bool ignore_hashed) {
    std::string key;
    key.append(interner.resolve(dom.nodes[container_idx].tag_id));
    const FlatNode &c = dom.nodes[container_idx];
    for (uint16_t i = 0; i < c.attr_span_len; ++i) {
        const FlatAttr &fa = dom.attrs[c.attr_span_offset + i];
        if (interner.resolve(fa.name_id) == "id") {
            const std::string_view id_v = dom.attr_value_view(fa);
            if (!id_v.empty() && (!ignore_hashed || !is_hashed_class(id_v))) {
                key.push_back('#');
                key.append(id_v);
            }
            break;
        }
    }
    std::vector<std::string_view> cls;
    for (uint16_t i = 0; i < c.class_span_len; ++i) {
        const std::string_view tok = interner.resolve(dom.class_token_ids[c.class_span_offset + i]);
        if (!ignore_hashed || !is_hashed_class(tok)) {
            cls.push_back(tok);
        }
    }
    std::sort(cls.begin(), cls.end());
    for (std::string_view t : cls) {
        key.push_back('.');
        key.append(t);
    }
    key.push_back('>');
    for (size_t i = 0; i < first_record_roots.size(); ++i) {
        if (i > 0) key.push_back('+');
        key.append(interner.resolve(dom.nodes[first_record_roots[i]].tag_id));
    }
    return key;
}

uint32_t find_body_or_root(const FlatDom &dom, const StringInterner &interner) noexcept {
    const uint32_t body_id = interner.find("body");
    if (body_id != 0) {
        for (uint32_t i = 0; i < dom.nodes.size(); ++i) {
            if (dom.nodes[i].kind == FlatNodeKind::ELEMENT && dom.nodes[i].tag_id == body_id) {
                return i;
            }
        }
    }
    return dom.nodes.empty() ? EIDOS_NO_NODE : 0;
}

size_t count_seed_matches(const std::vector<FlatDom> &doms,
                          const std::vector<RecordInstance> &instances,
                          const std::vector<std::string> &seeds) {
    if (seeds.empty()) {
        return 0;
    }
    std::vector<uint8_t> matched(seeds.size(), 0);
    for (const auto &inst : instances) {
        const FlatDom &dom = doms[inst.doc_idx];
        for (uint32_t root_idx : inst.root_node_indices) {
            const uint32_t end = root_idx + dom.nodes[root_idx].subtree_size;
            for (uint32_t i = root_idx; i < end && i < dom.nodes.size(); ++i) {
                const FlatNode &n = dom.nodes[i];
                if (n.kind == FlatNodeKind::TEXT && n.text_len > 0) {
                    const std::string_view tv = dom.text_view(n);
                    for (size_t s = 0; s < seeds.size(); ++s) {
                        if (!matched[s] && !seeds[s].empty() &&
                            tv.find(seeds[s]) != std::string_view::npos) {
                            matched[s] = 1;
                        }
                    }
                } else if (n.kind == FlatNodeKind::ELEMENT) {
                    for (uint16_t a = 0; a < n.attr_span_len; ++a) {
                        const std::string_view av = dom.attr_value_view(dom.attrs[n.attr_span_offset + a]);
                        for (size_t s = 0; s < seeds.size(); ++s) {
                            if (!matched[s] && !seeds[s].empty() &&
                                av.find(seeds[s]) != std::string_view::npos) {
                                matched[s] = 1;
                            }
                        }
                    }
                }
            }
        }
    }
    size_t total = 0;
    for (uint8_t m : matched) {
        total += m;
    }
    return total;
}

std::optional<ParentMatch> analyze_parent_node(
    size_t doc_idx, const FlatDom &dom, uint32_t parent_idx,
    const StringInterner &interner, std::span<const uint8_t> token_is_hashed,
    const MdrConfig &cfg) {
    std::vector<uint32_t> children;
    for (uint32_t c = dom.nodes[parent_idx].first_child_idx;
         c != EIDOS_NO_NODE;
         c = dom.nodes[c].next_sibling_idx) {
        if (dom.nodes[c].kind == FlatNodeKind::ELEMENT) {
            children.push_back(c);
        }
    }
    const size_t m = children.size();
    if (m < 2) {
        return std::nullopt;
    }

    // 1. Cluster element children by exact Merkle hash first, then merge fuzzy siblings
    std::vector<uint32_t> cluster_ids(m, 0);
    std::vector<uint32_t> cluster_reps;
    cluster_reps.reserve(std::min<size_t>(m, 64));
    std::unordered_map<uint64_t, uint32_t> exact_map;
    exact_map.reserve(std::min<size_t>(m, 64));
    for (size_t i = 0; i < m; ++i) {
        const uint32_t node_idx = children[i];
        const uint64_t mh = dom.nodes[node_idx].merkle_hash;
        auto [it, inserted] = exact_map.emplace(mh, static_cast<uint32_t>(cluster_reps.size()));
        if (inserted) {
            cluster_reps.push_back(node_idx);
            cluster_ids[i] = it->second;
        } else {
            if (are_siblings_compatible(dom, node_idx, cluster_reps[it->second], token_is_hashed, cfg)) {
                cluster_ids[i] = it->second;
            } else {
                const uint32_t cid = static_cast<uint32_t>(cluster_reps.size());
                cluster_reps.push_back(node_idx);
                cluster_ids[i] = cid;
            }
        }
    }

    // Merge fuzzy-compatible distinct exact clusters via Disjoint-Set Union
    std::vector<uint32_t> parent(cluster_reps.size());
    std::iota(parent.begin(), parent.end(), 0);
    auto find_root = [&](uint32_t x) {
        while (parent[x] != x) {
            parent[x] = parent[parent[x]];
            x = parent[x];
        }
        return x;
    };
    const size_t max_b_window = (cluster_reps.size() <= 128) ? cluster_reps.size() : 32;
    for (uint32_t a = 0; a < cluster_reps.size(); ++a) {
        const size_t end_b = std::min(cluster_reps.size(), static_cast<size_t>(a) + 1 + max_b_window);
        for (uint32_t b = a + 1; b < end_b; ++b) {
            const uint32_t ra = find_root(a);
            const uint32_t rb = find_root(b);
            if (ra != rb && are_siblings_compatible(dom, cluster_reps[a], cluster_reps[b], token_is_hashed, cfg)) {
                parent[rb] = ra;
            }
        }
    }
    for (size_t i = 0; i < m; ++i) {
        cluster_ids[i] = find_root(cluster_ids[i]);
    }

    // 2. Suffix Array + LCP repeating motif search (stride 1..4)
    const std::vector<uint32_t> sa = cfg.enable_sais_suffix_array
        ? build_suffix_array_sais(cluster_ids)
        : build_suffix_array(cluster_ids);
    const std::vector<uint32_t> lcp = build_lcp_array(cluster_ids, sa);

    const uint32_t max_stride = static_cast<uint32_t>(std::min<size_t>(4, m / 2));
    uint64_t best_coverage = 0;
    uint32_t best_stride = 1;
    std::vector<RecordInstance> best_instances;

    // Stride-1 via DBSCAN or HDBSCAN on SimHash Hamming distance (discards mid-list ads/outliers)
    if (cfg.enable_dbscan_clustering || cfg.enable_hdbscan_clustering) {
        std::vector<uint64_t> child_hashes(m);
        for (size_t i = 0; i < m; ++i) {
            child_hashes[i] = dom.nodes[children[i]].simhash;
        }
        std::vector<int32_t> labels = cfg.enable_hdbscan_clustering
            ? hdbscan_simhash_clusters(child_hashes, 2)
            : dbscan_simhash_clusters(child_hashes, cfg.simhash_max_hamming, 2);

        bool has_noise_candidate = false;
        if (cfg.enable_minhash_lsh) {
            for (size_t i = 0; i < m; ++i) {
                if (labels[i] < 0 && dom.nodes[children[i]].subtree_size >= 3) {
                    has_noise_candidate = true;
                    break;
                }
            }
        }
        std::vector<MinHashSig> minhashes;
        if (cfg.enable_minhash_lsh && has_noise_candidate) {
            minhashes.resize(m);
            for (size_t i = 0; i < m; ++i) {
                minhashes[i] = compute_subtree_minhash(dom, children[i], interner, cfg.ignore_hashed_classes);
            }
            constexpr size_t kBands = 8;
            constexpr size_t kRows = 4;
            int32_t next_lbl = 0;
            for (int32_t l : labels) {
                if (l >= next_lbl) next_lbl = l + 1;
            }
            for (size_t b = 0; b < kBands; ++b) {
                std::map<uint64_t, std::vector<size_t>> buckets;
                for (size_t i = 0; i < m; ++i) {
                    if (dom.nodes[children[i]].subtree_size < 3) continue;
                    uint64_t bh = 0;
                    for (size_t r = 0; r < kRows; ++r) {
                        bh = mix64(bh ^ minhashes[i][b * kRows + r]);
                    }
                    buckets[bh].push_back(i);
                }
                for (const auto &[_, idxs] : buckets) {
                    if (idxs.size() < 2) continue;
                    int32_t target_lbl = -1;
                    for (size_t i : idxs) {
                        if (labels[i] >= 0) {
                            target_lbl = labels[i];
                            break;
                        }
                    }
                    const size_t anchor = idxs.front();
                    for (size_t i : idxs) {
                        if (i != anchor && minhash_jaccard(minhashes[anchor], minhashes[i]) < 0.60) {
                            continue;
                        }
                        if (target_lbl < 0) {
                            target_lbl = next_lbl++;
                        }
                        if (labels[i] < 0) {
                            labels[i] = target_lbl;
                        }
                    }
                }
            }
        }

        std::map<int32_t, std::vector<size_t>> grouped;
        for (size_t i = 0; i < m; ++i) {
            if (labels[i] >= 0) {
                grouped[labels[i]].push_back(i);
            }
        }
        size_t best_rep_i = SIZE_MAX;
        for (const auto &[lbl, idxs] : grouped) {
            if (idxs.size() < 2) {
                continue;
            }
            const size_t rep_i = idxs.front();
            const uint32_t rep = children[rep_i];
            std::vector<RecordInstance> matches;
            uint64_t coverage = 0;
            for (size_t i : idxs) {
                const uint32_t r_idx = children[i];
                const bool lsh_match = !minhashes.empty() &&
                                       dom.nodes[rep].subtree_size >= 3 &&
                                       dom.nodes[r_idx].subtree_size >= 3 &&
                                       minhash_jaccard(minhashes[rep_i], minhashes[i]) >= 0.60;
                if (i == rep_i || lsh_match ||
                    are_siblings_compatible(dom, rep, r_idx, token_is_hashed, cfg)) {
                    RecordInstance inst;
                    inst.doc_idx = doc_idx;
                    inst.container_idx = parent_idx;
                    inst.root_node_indices.push_back(r_idx);
                    coverage += dom.nodes[r_idx].subtree_size;
                    matches.push_back(std::move(inst));
                }
            }
            if (matches.size() >= 2 &&
                (coverage > best_coverage || (coverage == best_coverage && rep_i < best_rep_i))) {
                best_coverage = coverage;
                best_rep_i = rep_i;
                best_stride = 1;
                best_instances = std::move(matches);
            }
        }
    }

    std::vector<std::vector<uint32_t>> tried_motifs;
    const uint32_t min_k = cfg.enable_dbscan_clustering ? 2 : 1;
    for (uint32_t k = min_k; k <= max_stride; ++k) {
        for (size_t idx = 1; idx < sa.size(); ++idx) {
            if (lcp[idx] < k) {
                continue;
            }
            const uint32_t start = sa[idx];
            if (start + k > m) {
                continue;
            }
            std::vector<uint32_t> motif(cluster_ids.begin() + start, cluster_ids.begin() + start + k);
            if (!is_primitive_motif(motif)) {
                continue;
            }
            if (std::find(tried_motifs.begin(), tried_motifs.end(), motif) != tried_motifs.end()) {
                continue;
            }
            tried_motifs.push_back(motif);

            std::vector<RecordInstance> matches;
            uint64_t coverage = 0;
            size_t pos = 0;
            while (pos < m) {
                if (pos + k <= m &&
                    std::equal(motif.begin(), motif.end(), cluster_ids.begin() + static_cast<std::ptrdiff_t>(pos))) {
                    RecordInstance inst;
                    inst.doc_idx = doc_idx;
                    inst.container_idx = parent_idx;
                    for (uint32_t j = 0; j < k; ++j) {
                        const uint32_t r_idx = children[pos + j];
                        inst.root_node_indices.push_back(r_idx);
                        coverage += dom.nodes[r_idx].subtree_size;
                    }
                    matches.push_back(std::move(inst));
                    pos += k;
                } else {
                    ++pos;
                }
            }

            if (matches.size() >= 2 &&
                (coverage > best_coverage || (coverage == best_coverage && k < best_stride))) {
                best_coverage = coverage;
                best_stride = k;
                best_instances = std::move(matches);
            }
        }
    }

    if (best_instances.size() < 2) {
        return std::nullopt;
    }

    ParentMatch pm;
    pm.doc_idx = doc_idx;
    pm.container_idx = parent_idx;
    pm.stride = best_stride;
    pm.instances = std::move(best_instances);
    double sum_richness = 0.0;
    for (const auto &inst : pm.instances) {
        sum_richness += compute_record_richness(dom, inst, interner);
    }
    pm.richness = sum_richness / static_cast<double>(pm.instances.size());
    pm.inside_nav_chrome = !cfg.allow_nav_chrome_containers &&
                           has_nav_chrome_ancestor(dom, parent_idx, interner);
    pm.group_key = build_container_group_key(
        dom, parent_idx, pm.instances.front().root_node_indices, interner, cfg.ignore_hashed_classes);
    return pm;
}

} // namespace eidos::detail
