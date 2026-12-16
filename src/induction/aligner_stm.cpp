#include "aligner_stm.hpp"
#include "common/html_attrs.hpp"
#include "common/html_tags.hpp"
#include "common/portability.hpp"
#include "fingerprint.hpp"
#include "induction/apted_aligner.hpp"
#include "induction/disjunctive_aligner.hpp"
#include "induction/hungarian_matcher.hpp"
#include "induction/schema_ops.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace eidos {
namespace {

using induction::build_prototype_recursive;
using induction::collect_stable_classes;
using common::is_ascii_blank;
using common::is_semantic_attr_name;
using induction::maybe_unwrap;
using induction::nodes_can_align;
using induction::prototype_children_compatible;
using induction::record_observations;

std::vector<size_t> order_instances_by_completeness(const std::vector<FlatDom> &doms,
                                                  const ContainerCandidate &cand) {
    const size_t n = cand.instances.size();
    std::vector<size_t> order(n);
    std::iota(order.begin(), order.end(), 0);
    if (n <= 1) {
        return order;
    }
    auto inst_size = [&](size_t idx) -> uint32_t {
        uint32_t sz = 0;
        const auto &inst = cand.instances[idx];
        for (uint32_t r : inst.root_node_indices) {
            sz += doms[inst.doc_idx].nodes[r].subtree_size;
        }
        return sz;
    };
    std::vector<uint32_t> sizes(n);
    for (size_t i = 0; i < n; ++i) {
        sizes[i] = inst_size(i);
    }
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        return sizes[a] > sizes[b];
    });
    return order;
}

size_t select_centroid_index(const std::vector<FlatDom> &doms,
                             const ContainerCandidate &cand) {
    const size_t n = cand.instances.size();
    if (n <= 1) {
        return 0;
    }

    auto inst_size = [&](size_t idx) -> uint32_t {
        uint32_t sz = 0;
        const auto &inst = cand.instances[idx];
        for (uint32_t r : inst.root_node_indices) {
            sz += doms[inst.doc_idx].nodes[r].subtree_size;
        }
        return sz;
    };

    auto inst_simhash = [&](size_t idx) -> uint64_t {
        const auto &inst = cand.instances[idx];
        return doms[inst.doc_idx].nodes[inst.root_node_indices.front()].simhash;
    };

    std::vector<uint32_t> sizes(n);
    for (size_t i = 0; i < n; ++i) {
        sizes[i] = inst_size(i);
    }
    std::vector<uint32_t> sorted_sizes = sizes;
    std::sort(sorted_sizes.begin(), sorted_sizes.end());
    const uint32_t median_size = sorted_sizes[n / 2];

    const size_t peer_step = std::max<size_t>(1, n / 32);
    size_t best_idx = 0;
    double best_score = -1.0;

    for (size_t i = 0; i < n; ++i) {
        const uint64_t sh_i = inst_simhash(i);
        const uint32_t sz_i = sizes[i];
        double sim_sum = 0.0;
        size_t peers = 0;
        for (size_t j = 0; j < n; j += peer_step) {
            const uint8_t hd = hamming_distance(sh_i, inst_simhash(j));
            const double hash_sim = 1.0 - (static_cast<double>(hd) / 64.0);
            const uint32_t mn = std::min(sz_i, sizes[j]);
            const uint32_t mx = std::max(sz_i, sizes[j]);
            const double sz_sim = (mx == 0) ? 1.0 : static_cast<double>(mn) / static_cast<double>(mx);
            sim_sum += 0.6 * hash_sim + 0.4 * sz_sim;
            ++peers;
        }
        double avg_sim = sim_sum / static_cast<double>(peers);
        // Prefer richer non-outlier representatives on near-ties
        if (sz_i <= median_size * 2) {
            avg_sim += 0.001 * static_cast<double>(sz_i);
        }
        if (avg_sim > best_score) {
            best_score = avg_sim;
            best_idx = i;
        }
    }
    return best_idx;
}

int32_t node_match_weight(const SchemaNode &schema, const FlatDom &dom,
                          uint32_t node_idx, const StringInterner *interner,
                          bool enable_weighted_stm) noexcept {
    if (!enable_weighted_stm) {
        return 1024;
    }
    const std::string_view tag = schema.tag_name;
    int32_t w = 1024;
    if (common::is_stm_high_weight_tag(tag)) {
        w = 1536;
    } else if (common::is_stm_low_weight_tag(tag)) {
        w = 512;
    }
    if (interner != nullptr) {
        const FlatNode &fn = dom.nodes[node_idx];
        for (uint16_t a = 0; a < fn.attr_span_len; ++a) {
            const std::string_view an = interner->resolve(dom.attrs[fn.attr_span_offset + a].name_id);
            if (common::is_stm_weight_attr(an)) {
                w += 256;
                break;
            }
        }
    }
    return w;
}

// Returns packed score = node_matches * weight + class_overlap_bonus
int32_t stm_score_internal(
    const SchemaNode &schema,
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner *interner,
    bool ignore_hashed,
    bool enable_unwrap,
    bool enable_weighted_stm,
    StmWorkspace &ws) {
    if (interner != nullptr) {
        node_idx = maybe_unwrap(dom, node_idx, *interner, enable_unwrap);
    }
    int32_t overlap = 0;
    if (interner != nullptr) {
        if (!nodes_can_align(schema, dom, node_idx, *interner, ignore_hashed, overlap)) {
            return 0;
        }
    } else if (schema.tag_id != dom.nodes[node_idx].tag_id) {
        return 0;
    }

    const size_t m = schema.children.size();
    const size_t child_base = ws.child_top;
    for (uint32_t c = dom.nodes[node_idx].first_child_idx;
         c != EIDOS_NO_NODE;
         c = dom.nodes[c].next_sibling_idx) {
        if (dom.nodes[c].kind == FlatNodeKind::ELEMENT) {
            ws.child_buf.push_back(interner != nullptr ? maybe_unwrap(dom, c, *interner, enable_unwrap) : c);
        }
    }
    const size_t n = ws.child_buf.size() - child_base;
    ws.child_top = ws.child_buf.size();

    const int32_t self_weight = node_match_weight(schema, dom, node_idx, interner, enable_weighted_stm);
    if (m == 0 || n == 0) {
        ws.child_top = child_base;
        ws.child_buf.resize(child_base);
        return self_weight + std::min<int32_t>(overlap, 64);
    }

    const size_t rows = m + 1;
    const size_t cols = n + 1;
    const size_t dp_base = ws.dp_top;
    const size_t needed = rows * cols;
    if (ws.dp_buf.size() < dp_base + needed) {
        ws.dp_buf.resize(dp_base + needed, 0);
    }
    ws.dp_top = dp_base + needed;

    // Zero top row and left column
    for (size_t j = 0; j < cols; ++j) {
        ws.dp_buf[dp_base + j] = 0;
    }
    for (size_t i = 0; i < rows; ++i) {
        ws.dp_buf[dp_base + i * cols] = 0;
    }

    for (size_t i = 1; i <= m; ++i) {
        for (size_t j = 1; j <= n; ++j) {
            const uint32_t t_child = ws.child_buf[child_base + j - 1];
            const int32_t sub = stm_score_internal(
                schema.children[i - 1], dom, t_child, interner, ignore_hashed, enable_unwrap, enable_weighted_stm, ws);
            const int32_t diag = ws.dp_buf[dp_base + (i - 1) * cols + (j - 1)] + sub;
            const int32_t up = ws.dp_buf[dp_base + (i - 1) * cols + j];
            const int32_t left = ws.dp_buf[dp_base + i * cols + (j - 1)];
            ws.dp_buf[dp_base + i * cols + j] = std::max({diag, up, left});
        }
    }

    const int32_t best_sub = ws.dp_buf[dp_base + m * cols + n];
    ws.dp_top = dp_base;
    ws.child_top = child_base;
    ws.child_buf.resize(child_base);
    return self_weight + std::min<int32_t>(overlap, 64) + best_sub;
}

void align_subtree_and_record(
    SchemaNode &schema,
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    bool ignore_hashed,
    bool enable_unwrap,
    bool enable_weighted_stm,
    bool enable_unordered_siblings,
    bool is_virtual_list,
    const std::vector<uint32_t> *virtual_roots,
    StmWorkspace &ws);

void align_child_sequences(
    SchemaNode &parent_schema,
    const FlatDom &dom,
    const std::vector<uint32_t> &t_children,
    const StringInterner &interner,
    bool ignore_hashed,
    bool enable_unwrap,
    bool enable_weighted_stm,
    bool enable_unordered_siblings,
    StmWorkspace &ws) {
    const size_t m = parent_schema.children.size();
    const size_t n = t_children.size();
    if (n == 0) {
        return;
    }

    // 1. Compute STM match matrix between parent_schema.children[0..m-1] and t_children[0..n-1]
    std::vector<int32_t> sub_scores(m * n, 0);
    std::vector<int32_t> dp((m + 1) * (n + 1), 0);
    const size_t cols = n + 1;

    for (size_t i = 1; i <= m; ++i) {
        for (size_t j = 1; j <= n; ++j) {
            const int32_t sub = stm_score_internal(
                parent_schema.children[i - 1], dom, t_children[j - 1],
                &interner, ignore_hashed, enable_unwrap, enable_weighted_stm, ws);
            sub_scores[(i - 1) * n + (j - 1)] = sub;
            const int32_t diag = dp[(i - 1) * cols + (j - 1)] + sub;
            const int32_t up = dp[(i - 1) * cols + j];
            const int32_t left = dp[i * cols + (j - 1)];
            dp[i * cols + j] = std::max({diag, up, left});
        }
    }

    // 2. Backtrack matched pairs (s_idx, t_idx)
    std::vector<std::pair<size_t, size_t>> matched_pairs;
    size_t i = m;
    size_t j = n;
    while (i > 0 && j > 0) {
        const int32_t cur = dp[i * cols + j];
        const int32_t sub = sub_scores[(i - 1) * n + (j - 1)];
        if (sub > 0 && cur == dp[(i - 1) * cols + (j - 1)] + sub) {
            matched_pairs.emplace_back(i - 1, j - 1);
            --i;
            --j;
        } else if (dp[(i - 1) * cols + j] >= dp[i * cols + (j - 1)]) {
            --i;
        } else {
            --j;
        }
    }
    std::reverse(matched_pairs.begin(), matched_pairs.end());

    if (enable_unordered_siblings && m > 0) {
        std::vector<int64_t> cost_matrix(m * n, 0);
        for (size_t si = 0; si < m; ++si) {
            for (size_t tj = 0; tj < n; ++tj) {
                const int32_t sc = sub_scores[si * n + tj];
                cost_matrix[si * n + tj] = (sc > 0) ? -static_cast<int64_t>(sc) : 0;
            }
        }
        const auto assignment = solve_hungarian_assignment(
            cost_matrix, static_cast<uint32_t>(m), static_cast<uint32_t>(n), 0);
        int64_t hungarian_score = 0;
        std::vector<std::pair<size_t, size_t>> h_pairs;
        h_pairs.reserve(m);
        for (size_t si = 0; si < m; ++si) {
            if (assignment[si] >= 0) {
                const size_t tj = static_cast<size_t>(assignment[si]);
                hungarian_score += sub_scores[si * n + tj];
                h_pairs.emplace_back(si, tj);
            }
        }
        const int64_t ordered_score = dp[m * cols + n];
        if (hungarian_score > ordered_score && has_permutation_crossing(assignment)) {
            parent_schema.unordered_children = true;
            matched_pairs = std::move(h_pairs);
        }
    }

    // Track which schema child owns each t_child (SIZE_MAX if unaligned)
    std::vector<size_t> t_owner(n, std::numeric_limits<size_t>::max());
    for (const auto &[si, tj] : matched_pairs) {
        t_owner[tj] = si;
    }

    // 3. Absorb adjacent compatible unaligned t_children into repeating/matching schema siblings
    for (const auto &[si, tj] : matched_pairs) {
        // Look right
        for (size_t r = tj + 1; r < n && t_owner[r] == std::numeric_limits<size_t>::max(); ++r) {
            int32_t overlap = 0;
            if (!nodes_can_align(parent_schema.children[si], dom, t_children[r],
                                 interner, ignore_hashed, overlap)) {
                break;
            }
            t_owner[r] = si;
            parent_schema.children[si].is_repeating = true;
        }
        // Look left
        for (size_t l = tj; l-- > 0 && t_owner[l] == std::numeric_limits<size_t>::max();) {
            int32_t overlap = 0;
            if (!nodes_can_align(parent_schema.children[si], dom, t_children[l],
                                 interner, ignore_hashed, overlap)) {
                break;
            }
            t_owner[l] = si;
            parent_schema.children[si].is_repeating = true;
        }
    }

    // 4. Record aligned children first (stable indices before splicing)
    for (size_t tj = 0; tj < n; ++tj) {
        const size_t si = t_owner[tj];
        if (si != std::numeric_limits<size_t>::max()) {
            align_subtree_and_record(
                parent_schema.children[si], dom, t_children[tj],
                interner, ignore_hashed, enable_unwrap, enable_weighted_stm,
                enable_unordered_siblings, false, nullptr, ws);
        }
    }

    // 5. Splice unaligned t_children into parent_schema.children in order
    // Process from back to front by anchor gap so schema indices remain valid.
    struct PendingSplice {
        size_t insert_before_schema_idx;
        uint32_t t_node_idx;
    };
    std::vector<PendingSplice> splices;

    size_t match_cursor = 0;
    for (size_t tj = 0; tj < n; ++tj) {
        if (t_owner[tj] != std::numeric_limits<size_t>::max()) {
            while (match_cursor < matched_pairs.size() && matched_pairs[match_cursor].second <= tj) {
                ++match_cursor;
            }
            continue;
        }
        const size_t insert_pos =
            (match_cursor < matched_pairs.size()) ? matched_pairs[match_cursor].first : m;
        splices.push_back({insert_pos, t_children[tj]});
    }

    // Group consecutive splices targeting the same gap and check if any consecutive repeats exist
    for (size_t sp_i = splices.size(); sp_i-- > 0;) {
        // Insert in forward order within each gap by finding the start of this gap run
        size_t run_start = sp_i;
        while (run_start > 0 &&
               splices[run_start - 1].insert_before_schema_idx == splices[sp_i].insert_before_schema_idx) {
            --run_start;
        }
        const size_t pos = splices[sp_i].insert_before_schema_idx;
        std::vector<SchemaNode> new_nodes;
        for (size_t k = run_start; k <= sp_i; ++k) {
            const uint32_t t_idx = splices[k].t_node_idx;
            if (!new_nodes.empty()) {
                int32_t overlap = 0;
                if (nodes_can_align(new_nodes.back(), dom, t_idx, interner, ignore_hashed, overlap)) {
                    new_nodes.back().is_repeating = true;
                    align_subtree_and_record(
                        new_nodes.back(), dom, t_idx, interner, ignore_hashed, enable_unwrap,
                        enable_weighted_stm, enable_unordered_siblings, false, nullptr, ws);
                    continue;
                }
            }
            SchemaNode added = build_prototype_recursive(dom, t_idx, interner, true, enable_unwrap);
            align_subtree_and_record(added, dom, t_idx, interner, ignore_hashed, enable_unwrap,
                                     enable_weighted_stm, enable_unordered_siblings, false, nullptr, ws);
            new_nodes.push_back(std::move(added));
        }
        parent_schema.children.insert(
            parent_schema.children.begin() + static_cast<std::ptrdiff_t>(pos),
            std::make_move_iterator(new_nodes.begin()),
            std::make_move_iterator(new_nodes.end()));
        sp_i = run_start;
    }
}

void align_subtree_and_record(
    SchemaNode &schema,
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    bool ignore_hashed,
    bool enable_unwrap,
    bool enable_weighted_stm,
    bool enable_unordered_siblings,
    bool is_virtual_list,
    const std::vector<uint32_t> *virtual_roots,
    StmWorkspace &ws) {
    if (is_virtual_list && virtual_roots != nullptr) {
        schema.obs.instance_hits += 1;
        align_child_sequences(schema, dom, *virtual_roots, interner, ignore_hashed,
                              enable_unwrap, enable_weighted_stm, enable_unordered_siblings, ws);
        return;
    }

    node_idx = maybe_unwrap(dom, node_idx, interner, enable_unwrap);
    record_observations(schema, dom, node_idx, interner, ignore_hashed);

    std::vector<uint32_t> t_children;
    for (uint32_t c = dom.nodes[node_idx].first_child_idx;
         c != EIDOS_NO_NODE;
         c = dom.nodes[c].next_sibling_idx) {
        if (dom.nodes[c].kind == FlatNodeKind::ELEMENT) {
            t_children.push_back(maybe_unwrap(dom, c, interner, enable_unwrap));
        }
    }
    align_child_sequences(schema, dom, t_children, interner, ignore_hashed,
                          enable_unwrap, enable_weighted_stm, enable_unordered_siblings, ws);
}

void collapse_initial_prototype_repeats(
    SchemaNode &node, const FlatDom &dom, uint32_t node_idx,
    const StringInterner &interner, bool ignore_hashed, bool enable_unwrap) {
    // Populate temporary class observations on prototype nodes so compatibility checks see classes
    if (!node.is_virtual_record && node_idx != EIDOS_NO_NODE) {
        node_idx = maybe_unwrap(dom, node_idx, interner, enable_unwrap);
        node.obs.observed_class_sets.push_back(
            collect_stable_classes(dom, node_idx, interner, ignore_hashed));
    }

    if (!node.is_virtual_record) {
        std::vector<uint32_t> elem_children;
        for (uint32_t c = dom.nodes[node_idx].first_child_idx;
             c != EIDOS_NO_NODE;
             c = dom.nodes[c].next_sibling_idx) {
            if (dom.nodes[c].kind == FlatNodeKind::ELEMENT) {
                elem_children.push_back(maybe_unwrap(dom, c, interner, enable_unwrap));
            }
        }
        for (size_t i = 0; i < node.children.size() && i < elem_children.size(); ++i) {
            collapse_initial_prototype_repeats(
                node.children[i], dom, elem_children[i], interner, ignore_hashed, enable_unwrap);
        }
    }

    // Collapse consecutive compatible children (e.g. <li>a</li><li>b</li>) into one is_repeating node
    if (node.children.size() >= 2) {
        std::vector<SchemaNode> collapsed;
        collapsed.reserve(node.children.size());
        for (auto &ch : node.children) {
            if (!collapsed.empty() && prototype_children_compatible(collapsed.back(), ch)) {
                collapsed.back().is_repeating = true;
            } else {
                collapsed.push_back(std::move(ch));
            }
        }
        node.children = std::move(collapsed);
    }

    // Temporary seed class sets are cleared after the entire prototype tree finishes collapsing.
}

void clear_temp_observations(SchemaNode &node) noexcept {
    node.obs.observed_class_sets.clear();
    for (auto &ch : node.children) {
        clear_temp_observations(ch);
    }
}

void finalize_optional_flags(SchemaNode &node, uint32_t parent_hits) noexcept {
    if (!node.is_virtual_record && !node.is_repeating && node.obs.instance_hits < parent_hits) {
        node.is_optional = true;
    }
    for (auto &ch : node.children) {
        finalize_optional_flags(ch, node.obs.instance_hits);
    }
}

} // namespace

bool is_transparent_wrapper(
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner) noexcept {
    if (node_idx >= dom.nodes.size()) {
        return false;
    }
    const FlatNode &fn = dom.nodes[node_idx];
    if (fn.kind != FlatNodeKind::ELEMENT) {
        return false;
    }
    const std::string_view tag = interner.resolve(fn.tag_id);
    if (!common::is_stm_low_weight_tag(tag)) {
        return false;
    }
    for (uint16_t a = 0; a < fn.attr_span_len; ++a) {
        const std::string_view aname = interner.resolve(dom.attrs[fn.attr_span_offset + a].name_id);
        if (is_semantic_attr_name(aname)) {
            return false;
        }
    }
    uint32_t elem_count = 0;
    for (uint32_t c = fn.first_child_idx; c != EIDOS_NO_NODE; c = dom.nodes[c].next_sibling_idx) {
        const FlatNode &ch = dom.nodes[c];
        if (ch.kind == FlatNodeKind::ELEMENT) {
            ++elem_count;
            if (elem_count > 1) {
                return false;
            }
        } else if (ch.kind == FlatNodeKind::TEXT && ch.text_len > 0) {
            if (!is_ascii_blank(dom.text_view(ch))) {
                return false;
            }
        }
    }
    return elem_count == 1;
}

uint32_t unwrap_transparent(
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner) noexcept {
    uint32_t cur = node_idx;
    for (int depth = 0; depth < 16 && is_transparent_wrapper(dom, cur, interner); ++depth) {
        uint32_t next_elem = EIDOS_NO_NODE;
        for (uint32_t c = dom.nodes[cur].first_child_idx;
             c != EIDOS_NO_NODE;
             c = dom.nodes[c].next_sibling_idx) {
            if (dom.nodes[c].kind == FlatNodeKind::ELEMENT) {
                next_elem = c;
                break;
            }
        }
        if (next_elem == EIDOS_NO_NODE) {
            break;
        }
        cur = next_elem;
    }
    return cur;
}

SchemaNode build_schema_prototype(
    const FlatDom &dom,
    uint32_t root_idx,
    const StringInterner &interner) {
    return build_prototype_recursive(dom, root_idx, interner, false);
}

int32_t stm_match_score(
    const SchemaNode &schema,
    const FlatDom &dom,
    uint32_t node_idx,
    StmWorkspace &ws) {
    ws.reset_cursors();
    ws.child_buf.clear();
    const int32_t packed = stm_score_internal(schema, dom, node_idx, nullptr, false, false, false, ws);
    return packed / 1024;
}

int32_t stm_match_score(
    const SchemaNode &schema,
    const FlatDom &dom,
    uint32_t node_idx,
    StmWorkspace &ws,
    const StringInterner *interner,
    bool enable_weighted_stm) {
    ws.reset_cursors();
    ws.child_buf.clear();
    return stm_score_internal(schema, dom, node_idx, interner, false, false, enable_weighted_stm, ws);
}

SchemaNode align_records(
    const std::vector<FlatDom> &doms,
    const StringInterner &interner,
    const ContainerCandidate &candidate,
    const AlignerConfig &cfg) {
    const bool ignore_hashed_classes = cfg.ignore_hashed_classes;
    const bool enable_unwrap = cfg.enable_wrapper_contraction;
    const bool enable_weighted = cfg.enable_weighted_stm;
    const bool enable_unordered = cfg.enable_unordered_sibling_alignment;
    SchemaNode root;
    if (candidate.instances.empty()) {
        return root;
    }

    ContainerCandidate eff_candidate = candidate;
    if ((cfg.enable_disjunctive_schemas || cfg.enable_apted_alignment) &&
        eff_candidate.stride > 1) {
        uint32_t common_tag = 0;
        bool same_tag = true;
        for (const auto &inst : eff_candidate.instances) {
            const FlatDom &d = doms[inst.doc_idx];
            for (uint32_t r_idx : inst.root_node_indices) {
                const uint32_t tid = d.nodes[r_idx].tag_id;
                if (common_tag == 0) common_tag = tid;
                else if (common_tag != tid) {
                    same_tag = false;
                    break;
                }
            }
            if (!same_tag) break;
        }
        if (same_tag && common_tag != 0) {
            std::vector<RecordInstance> flat;
            for (const auto &inst : eff_candidate.instances) {
                for (uint32_t r_idx : inst.root_node_indices) {
                    RecordInstance ri;
                    ri.doc_idx = inst.doc_idx;
                    ri.container_idx = inst.container_idx;
                    ri.root_node_indices = {r_idx};
                    flat.push_back(std::move(ri));
                }
            }
            eff_candidate.stride = 1;
            eff_candidate.instances = std::move(flat);
        }
    }

    if (cfg.enable_disjunctive_schemas &&
        try_align_disjunctive_records(doms, interner, eff_candidate, cfg, root)) {
        return root;
    }

    std::vector<size_t> order;
    if (cfg.enable_partial_tree_alignment) {
        order = order_instances_by_completeness(doms, eff_candidate);
    } else {
        const size_t centroid_idx = select_centroid_index(doms, eff_candidate);
        order.reserve(eff_candidate.instances.size());
        order.push_back(centroid_idx);
        for (size_t idx = 0; idx < eff_candidate.instances.size(); ++idx) {
            if (idx != centroid_idx) {
                order.push_back(idx);
            }
        }
    }
    const size_t seed_idx = order.front();
    const RecordInstance &centroid = eff_candidate.instances[seed_idx];
    const FlatDom &centroid_dom = doms[centroid.doc_idx];

    if (eff_candidate.stride == 1 && centroid.root_node_indices.size() == 1) {
        const uint32_t r_idx = centroid.root_node_indices[0];
        root = build_prototype_recursive(centroid_dom, r_idx, interner, false, enable_unwrap);
        collapse_initial_prototype_repeats(root, centroid_dom, r_idx, interner, ignore_hashed_classes, enable_unwrap);
        clear_temp_observations(root);
    } else {
        root.is_virtual_record = true;
        root.tag_name = "__record__";
        for (uint32_t r_idx : centroid.root_node_indices) {
            SchemaNode child = build_prototype_recursive(centroid_dom, r_idx, interner, false, enable_unwrap);
            collapse_initial_prototype_repeats(child, centroid_dom, r_idx, interner, ignore_hashed_classes, enable_unwrap);
            clear_temp_observations(child);
            root.children.push_back(std::move(child));
        }
    }

    StmWorkspace ws;
    bool first_seed = true;
    auto align_one = [&](const RecordInstance &inst) {
        const FlatDom &dom = doms[inst.doc_idx];
        if (root.is_virtual_record) {
            align_subtree_and_record(
                root, dom, EIDOS_NO_NODE, interner, ignore_hashed_classes,
                enable_unwrap, enable_weighted, enable_unordered, true, &inst.root_node_indices, ws);
        } else {
            if (cfg.enable_apted_alignment && !first_seed) {
                AptedMappingResult apted_res;
                if (compute_apted_mapping(
                        root, dom, inst.root_node_indices[0], interner,
                        ignore_hashed_classes, enable_unwrap, cfg.apted_max_nodes, apted_res) &&
                    apted_res.executed) {
                    apply_apted_mapping_to_schema(
                        root, dom, inst.root_node_indices[0], interner,
                        ignore_hashed_classes, enable_unwrap, apted_res);
                    return;
                }
            }
            first_seed = false;
            align_subtree_and_record(
                root, dom, inst.root_node_indices[0], interner, ignore_hashed_classes,
                enable_unwrap, enable_weighted, enable_unordered, false, nullptr, ws);
        }
    };

    // Align the seed instance first, then remaining instances in order
    for (size_t idx : order) {
        align_one(eff_candidate.instances[idx]);
    }

    finalize_optional_flags(root, root.obs.instance_hits);
    return root;
}

} // namespace eidos
