#include "mdr_cluster.hpp"
#include "induction/mdr_sibling_cluster.hpp"
#include "common/html_tags.hpp"
#include "fingerprint.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace eidos {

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
            auto pm = detail::analyze_parent_node(doc_idx, dom, u, interner, token_is_hashed, cfg);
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
        const size_t seed_hits = detail::count_seed_matches(doms, grp.instances, cfg.wanted_seeds);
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
    const uint32_t body_idx = detail::find_body_or_root(dom, interner);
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
    if (common::is_leaf_or_heading_tag(tag)) {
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
                : detail::find_body_or_root(doms[doc_idx], interner);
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
            : detail::count_seed_matches(doms, top.front().instances, cfg.wanted_seeds);
        if (top_seed_hits == 0) {
            auto root_cand = build_doc_root_candidate(doms, interner);
            if (root_cand.has_value() &&
                detail::count_seed_matches(doms, root_cand->instances, cfg.wanted_seeds) > 0) {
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
