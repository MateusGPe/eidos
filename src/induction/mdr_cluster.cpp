#include "mdr_cluster.hpp"
#include "fingerprint.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <unordered_map>
#include <utility>

namespace eidos {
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

struct ParentMatch {
    size_t doc_idx = 0;
    uint32_t container_idx = EIDOS_NO_NODE;
    uint32_t stride = 1;
    std::vector<RecordInstance> instances;
    double richness = 0.0;
    bool inside_nav_chrome = false;
    std::string group_key;
};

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
                if (tag == "a" || tag == "img" || tag == "picture" || tag == "video") {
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
        if (tag == "nav" || tag == "header" || tag == "footer" || tag == "aside" || tag == "head") {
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
            // Confirm class compatibility before sharing exact Merkle cluster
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
    const std::vector<uint32_t> sa = build_suffix_array(cluster_ids);
    const std::vector<uint32_t> lcp = build_lcp_array(cluster_ids, sa);

    const uint32_t max_stride = static_cast<uint32_t>(std::min<size_t>(4, m / 2));
    uint64_t best_coverage = 0;
    uint32_t best_stride = 1;
    std::vector<RecordInstance> best_instances;

    // Stride-1 via DBSCAN on SimHash Hamming distance (discards mid-list ads/outliers)
    if (cfg.enable_dbscan_clustering) {
        std::vector<uint64_t> child_hashes(m);
        for (size_t i = 0; i < m; ++i) {
            child_hashes[i] = dom.nodes[children[i]].simhash;
        }
        std::vector<int32_t> labels = dbscan_simhash_clusters(child_hashes, cfg.simhash_max_hamming, 2);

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
            // 8 bands x 4 rows LSH to link wrapped siblings sharing >= 60% shingles
            constexpr size_t kBands = 8;
            constexpr size_t kRows = 4;
            int32_t next_lbl = 0;
            for (int32_t l : labels) {
                if (l >= next_lbl) next_lbl = l + 1;
            }
            for (size_t b = 0; b < kBands; ++b) {
                std::unordered_map<uint64_t, std::vector<size_t>> buckets;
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

        std::unordered_map<int32_t, std::vector<size_t>> grouped;
        for (size_t i = 0; i < m; ++i) {
            if (labels[i] >= 0) {
                grouped[labels[i]].push_back(i);
            }
        }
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
            if (matches.size() >= 2 && coverage > best_coverage) {
                best_coverage = coverage;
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

} // namespace

std::vector<int32_t> dbscan_simhash_clusters(
    std::span<const uint64_t> simhashes,
    uint8_t eps,
    size_t min_pts) {
    const size_t n = simhashes.size();
    std::vector<int32_t> labels(n, -2); // -2 = unvisited, -1 = noise, >= 0 = cluster id
    if (n == 0) {
        return labels;
    }

    auto region_query = [&](size_t idx, std::vector<size_t> &out) {
        out.clear();
        for (size_t j = 0; j < n; ++j) {
            if (hamming_distance(simhashes[idx], simhashes[j]) <= eps) {
                out.push_back(j);
            }
        }
    };

    int32_t cluster_id = 0;
    std::vector<size_t> queue;
    std::vector<size_t> q_nbrs;
    std::vector<uint8_t> queued(n, 0);
    queue.reserve(std::min<size_t>(n, 256));
    q_nbrs.reserve(std::min<size_t>(n, 256));

    for (size_t i = 0; i < n; ++i) {
        if (labels[i] != -2) {
            continue;
        }
        region_query(i, queue);
        if (queue.size() < min_pts) {
            labels[i] = -1;
            continue;
        }
        labels[i] = cluster_id;
        for (size_t idx : queue) {
            queued[idx] = 1;
        }
        for (size_t head = 0; head < queue.size(); ++head) {
            const size_t q = queue[head];
            if (labels[q] == -1) {
                labels[q] = cluster_id;
            }
            if (labels[q] != -2) {
                continue;
            }
            labels[q] = cluster_id;
            region_query(q, q_nbrs);
            if (q_nbrs.size() >= min_pts) {
                for (size_t nxt : q_nbrs) {
                    if (!queued[nxt] && (labels[nxt] == -2 || labels[nxt] == -1)) {
                        queued[nxt] = 1;
                        queue.push_back(nxt);
                    }
                }
            }
        }
        ++cluster_id;
    }
    return labels;
}

std::vector<ContainerCandidate> discover_top_candidates(
    const std::vector<FlatDom> &doms,
    const StringInterner &interner,
    const MdrConfig &cfg,
    size_t max_candidates) {
    std::vector<ContainerCandidate> ranked;
    if (doms.empty() || max_candidates == 0) {
        return ranked;
    }

    struct GroupedCandidate {
        uint32_t stride = 1;
        std::vector<RecordInstance> instances;
        std::vector<uint32_t> container_node_per_doc;
        double richness_sum = 0.0;
        size_t match_count = 0;
        size_t nav_count = 0;
        std::vector<uint8_t> docs_covered;
    };

    std::vector<uint8_t> token_is_hashed;
    if (cfg.ignore_hashed_classes) {
        token_is_hashed.assign(interner.size(), 0);
        for (size_t id = 1; id < interner.size(); ++id) {
            if (is_hashed_class(interner.resolve(static_cast<uint32_t>(id)))) {
                token_is_hashed[id] = 1;
            }
        }
    }

    std::map<std::string, GroupedCandidate> groups;

    for (size_t doc_idx = 0; doc_idx < doms.size(); ++doc_idx) {
        const FlatDom &dom = doms[doc_idx];
        for (uint32_t u = 0; u < dom.nodes.size(); ++u) {
            if (dom.nodes[u].kind != FlatNodeKind::ELEMENT) {
                continue;
            }
            auto pm = analyze_parent_node(doc_idx, dom, u, interner, token_is_hashed, cfg);
            if (!pm.has_value()) {
                continue;
            }
            std::string key = pm->group_key + "#" + std::to_string(pm->stride);
            auto &grp = groups[key];
            if (grp.docs_covered.empty()) {
                grp.stride = pm->stride;
                grp.docs_covered.assign(doms.size(), 0);
                grp.container_node_per_doc.assign(doms.size(), EIDOS_NO_NODE);
            }
            if (grp.container_node_per_doc[doc_idx] == EIDOS_NO_NODE) {
                grp.container_node_per_doc[doc_idx] = pm->container_idx;
            }
            grp.docs_covered[doc_idx] = 1;
            grp.richness_sum += pm->richness;
            grp.match_count += 1;
            if (pm->inside_nav_chrome) {
                grp.nav_count += 1;
            }
            grp.instances.insert(
                grp.instances.end(),
                std::make_move_iterator(pm->instances.begin()),
                std::make_move_iterator(pm->instances.end()));
        }
    }

    ranked.reserve(groups.size());
    for (auto &[key, grp] : groups) {
        if (grp.instances.size() < 2) {
            continue;
        }
        const double mean_richness = grp.richness_sum / static_cast<double>(grp.match_count);
        size_t doc_hits = 0;
        for (uint8_t d : grp.docs_covered) doc_hits += d;
        const double doc_coverage = static_cast<double>(doc_hits) / static_cast<double>(doms.size());
        const double coverage_factor = (doms.size() >= 2)
            ? ((doc_hits == doms.size()) ? 2.0 : (0.25 * doc_coverage * doc_coverage))
            : (0.5 + doc_coverage);
        const double count_factor = std::log2(1.0 + static_cast<double>(grp.instances.size()));
        const double stride_bonus = (grp.stride > 1) ? 1.15 : 1.0;
        const bool is_semantic_list =
            key.starts_with("ul") || key.starts_with("ol") ||
            key.starts_with("table") || key.starts_with("tbody");
        const double list_bonus = is_semantic_list ? 1.25 : 1.0;

        double score = (0.5 + mean_richness) * count_factor * coverage_factor * stride_bonus * list_bonus;
        const size_t seed_hits = count_seed_matches(doms, grp.instances, cfg.wanted_seeds);
        if (seed_hits > 0) {
            score += static_cast<double>(seed_hits) * 1000.0;
        } else if (grp.nav_count == grp.match_count) {
            score *= 0.25;
        }

        ContainerCandidate cand;
        cand.stride = grp.stride;
        cand.instances = std::move(grp.instances);
        cand.score = score;
        cand.is_doc_root_fallback = false;
        cand.container_node_per_doc = std::move(grp.container_node_per_doc);
        ranked.push_back(std::move(cand));
    }

    std::sort(ranked.begin(), ranked.end(), [](const ContainerCandidate &a, const ContainerCandidate &b) {
        return a.score > b.score;
    });
    if (ranked.size() > max_candidates) {
        ranked.resize(max_candidates);
    }
    return ranked;
}

uint32_t find_seed_subtree_root(
    const FlatDom &dom,
    const StringInterner &interner,
    std::span<const std::string> wanted_seeds) {
    const uint32_t body_idx = find_body_or_root(dom, interner);
    if (body_idx == EIDOS_NO_NODE || wanted_seeds.empty()) {
        return body_idx;
    }

    auto node_text_contains = [&](uint32_t u, std::string_view needle) -> bool {
        if (needle.empty()) return false;
        const uint32_t end = u + dom.nodes[u].subtree_size;
        std::string buf;
        for (uint32_t i = u; i < end && i < dom.nodes.size(); ++i) {
            const FlatNode &n = dom.nodes[i];
            if (n.kind == FlatNodeKind::TEXT && n.text_len > 0) {
                if (!buf.empty()) buf.push_back(' ');
                buf.append(dom.text_view(n));
                if (buf.find(needle) != std::string::npos) {
                    return true;
                }
            }
        }
        return false;
    };

    uint32_t best_u = EIDOS_NO_NODE;
    uint32_t best_depth = 0;
    size_t best_hits = 0;
    const uint32_t body_end = body_idx + dom.nodes[body_idx].subtree_size;
    for (uint32_t u = body_idx + 1; u < body_end && u < dom.nodes.size(); ++u) {
        if (dom.nodes[u].kind != FlatNodeKind::ELEMENT || dom.nodes[u].first_child_idx == EIDOS_NO_NODE) {
            continue;
        }
        size_t hits = 0;
        for (const auto &seed : wanted_seeds) {
            if (node_text_contains(u, seed)) {
                ++hits;
            }
        }
        if (hits == 0) {
            continue;
        }
        if (hits > best_hits || (hits == best_hits && dom.nodes[u].depth > best_depth)) {
            best_hits = hits;
            best_depth = dom.nodes[u].depth;
            best_u = u;
        }
    }

    if (best_u == EIDOS_NO_NODE) {
        return EIDOS_NO_NODE;
    }

    // If the tightest match is a heading or leaf/inline tag, step up 1 parent
    // so sibling detail fields (e.g. views, author, date) are included.
    const std::string_view tag = interner.resolve(dom.nodes[best_u].tag_id);
    const bool is_leaf_or_heading =
        tag == "h1" || tag == "h2" || tag == "h3" || tag == "h4" ||
        tag == "h5" || tag == "h6" || tag == "span" || tag == "p" ||
        tag == "a" || tag == "em" || tag == "strong" || tag == "time";
    if (is_leaf_or_heading) {
        const uint32_t parent = dom.nodes[best_u].parent_idx;
        if (parent != EIDOS_NO_NODE && parent != body_idx &&
            interner.resolve(dom.nodes[parent].tag_id) != "html") {
            best_u = parent;
        }
    }
    return best_u;
}

uint32_t find_html_or_root(const FlatDom &dom, const StringInterner &interner) noexcept {
    const uint32_t html_id = interner.find("html");
    if (html_id != 0) {
        for (uint32_t i = 0; i < dom.nodes.size(); ++i) {
            if (dom.nodes[i].kind == FlatNodeKind::ELEMENT && dom.nodes[i].tag_id == html_id) {
                return i;
            }
        }
    }
    return dom.nodes.empty() ? EIDOS_NO_NODE : 0;
}

std::optional<ContainerCandidate> build_doc_root_candidate(
    const std::vector<FlatDom> &doms,
    const StringInterner &interner,
    std::span<const std::string> wanted_seeds = {},
    bool include_html_root = false) {
    if (doms.empty()) {
        return std::nullopt;
    }
    ContainerCandidate fallback;
    fallback.stride = 1;
    fallback.is_doc_root_fallback = true;
    fallback.score = 1.0;
    fallback.container_node_per_doc.assign(doms.size(), EIDOS_NO_NODE);

    std::string_view target_tag;
    std::string_view target_id;
    if (!wanted_seeds.empty()) {
        for (size_t doc_idx = 0; doc_idx < doms.size(); ++doc_idx) {
            const uint32_t seed_u = find_seed_subtree_root(doms[doc_idx], interner, wanted_seeds);
            if (seed_u != EIDOS_NO_NODE) {
                fallback.container_node_per_doc[doc_idx] = seed_u;
                target_tag = interner.resolve(doms[doc_idx].nodes[seed_u].tag_id);
                for (uint16_t a = 0; a < doms[doc_idx].nodes[seed_u].attr_span_len; ++a) {
                    const FlatAttr &fa = doms[doc_idx].attrs[doms[doc_idx].nodes[seed_u].attr_span_offset + a];
                    if (interner.resolve(fa.name_id) == "id") {
                        target_id = doms[doc_idx].attr_value_view(fa);
                        break;
                    }
                }
            }
        }
    }

    for (size_t doc_idx = 0; doc_idx < doms.size(); ++doc_idx) {
        uint32_t root_idx = fallback.container_node_per_doc[doc_idx];
        if (root_idx == EIDOS_NO_NODE && !target_tag.empty()) {
            for (uint32_t u = 0; u < doms[doc_idx].nodes.size(); ++u) {
                const FlatNode &n = doms[doc_idx].nodes[u];
                if (n.kind != FlatNodeKind::ELEMENT || interner.resolve(n.tag_id) != target_tag) {
                    continue;
                }
                if (!target_id.empty()) {
                    bool id_ok = false;
                    for (uint16_t a = 0; a < n.attr_span_len; ++a) {
                        const FlatAttr &fa = doms[doc_idx].attrs[n.attr_span_offset + a];
                        if (interner.resolve(fa.name_id) == "id" && doms[doc_idx].attr_value_view(fa) == target_id) {
                            id_ok = true;
                            break;
                        }
                    }
                    if (!id_ok) continue;
                }
                root_idx = u;
                break;
            }
        }
        if (root_idx == EIDOS_NO_NODE) {
            root_idx = include_html_root
                ? find_html_or_root(doms[doc_idx], interner)
                : find_body_or_root(doms[doc_idx], interner);
        }
        if (root_idx == EIDOS_NO_NODE) {
            return std::nullopt;
        }
        fallback.container_node_per_doc[doc_idx] = root_idx;
        RecordInstance inst;
        inst.doc_idx = doc_idx;
        inst.container_idx = root_idx;
        inst.root_node_indices = {root_idx};
        fallback.instances.push_back(std::move(inst));
    }
    return fallback;
}

std::optional<ContainerCandidate> discover_records(
    const std::vector<FlatDom> &doms,
    const StringInterner &interner,
    const MdrConfig &cfg) {
    if (doms.empty()) {
        return std::nullopt;
    }

    if (cfg.fit_mode == FitMode::PAGE) {
        return build_doc_root_candidate(
            doms, interner, cfg.wanted_seeds, cfg.allow_nav_chrome_containers);
    }

    auto top = discover_top_candidates(doms, interner, cfg, 1);

    if (cfg.fit_mode == FitMode::LIST) {
        if (!top.empty()) {
            return std::move(top.front());
        }
        return std::nullopt;
    }

    // In AUTO mode, if wanted_seeds are provided across 2+ docs and no repeating
    // candidate matched any seed, check if the seeds exist at page level.
    if (cfg.fit_mode == FitMode::AUTO && doms.size() >= 2 && !cfg.wanted_seeds.empty()) {
        const size_t top_seed_hits = top.empty()
            ? 0
            : count_seed_matches(doms, top.front().instances, cfg.wanted_seeds);
        if (top_seed_hits == 0) {
            auto root_cand = build_doc_root_candidate(doms, interner);
            if (root_cand.has_value() &&
                count_seed_matches(doms, root_cand->instances, cfg.wanted_seeds) > 0) {
                return root_cand;
            }
        }
    }

    if (!top.empty()) {
        return std::move(top.front());
    }

    // Multi-document root alignment fallback for detail pages (2+ docs, no repeating list)
    if (doms.size() >= 2) {
        return build_doc_root_candidate(doms, interner);
    }

    return std::nullopt;
}

} // namespace eidos
