#include "induction/disjunctive_aligner.hpp"

#include "fingerprint.hpp"

#include <algorithm>
#include <vector>

namespace eidos {
namespace {

uint64_t instance_simhash(const std::vector<FlatDom> &doms, const RecordInstance &inst) noexcept {
    if (inst.root_node_indices.empty()) return 0;
    return doms[inst.doc_idx].nodes[inst.root_node_indices[0]].simhash;
}

uint32_t count_subtree_nodes(const FlatDom &dom, uint32_t root_idx) noexcept {
    if (root_idx == EIDOS_NO_NODE) return 0;
    uint32_t count = 0;
    std::vector<uint32_t> stack{root_idx};
    while (!stack.empty()) {
        const uint32_t cur = stack.back();
        stack.pop_back();
        if (dom.nodes[cur].kind != FlatNodeKind::ELEMENT) continue;
        ++count;
        for (uint32_t c = dom.nodes[cur].first_child_idx;
             c != EIDOS_NO_NODE;
             c = dom.nodes[c].next_sibling_idx) {
            if (dom.nodes[c].kind == FlatNodeKind::ELEMENT) stack.push_back(c);
        }
    }
    return count;
}

double normalized_stm_similarity(
    const SchemaNode &medoid_schema,
    uint32_t medoid_nodes,
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    bool enable_weighted_stm,
    StmWorkspace &ws) {
    if (node_idx == EIDOS_NO_NODE || medoid_nodes == 0) return 0.0;
    const uint32_t cand_nodes = std::max<uint32_t>(1, count_subtree_nodes(dom, node_idx));
    // Always score unweighted here because we divide by node count (1024 per node).
    (void)enable_weighted_stm;
    const int32_t raw_score = stm_match_score(
        medoid_schema, dom, node_idx, ws, &interner, /*enable_weighted_stm=*/false);
    const int32_t matched_nodes = raw_score / 1024;
    const uint32_t max_nodes = std::max(medoid_nodes, cand_nodes);
    return static_cast<double>(matched_nodes) / static_cast<double>(max_nodes);
}

} // namespace

bool try_align_disjunctive_records(
    const std::vector<FlatDom> &doms,
    const StringInterner &interner,
    const ContainerCandidate &candidate,
    const AlignerConfig &cfg,
    SchemaNode &out_schema) {
    if (candidate.instances.size() < 2 || candidate.stride != 1) {
        return false;
    }

    struct VariantCluster {
        SchemaNode medoid_schema;
        uint32_t medoid_node_count = 0;
        uint64_t medoid_simhash = 0;
        std::vector<size_t> instance_indices;
    };

    std::vector<VariantCluster> clusters;
    StmWorkspace ws;
    const double sim_threshold = std::clamp(static_cast<double>(cfg.similarity_threshold), 0.35, 0.90);

    for (size_t idx = 0; idx < candidate.instances.size(); ++idx) {
        const RecordInstance &inst = candidate.instances[idx];
        if (inst.root_node_indices.empty()) continue;
        const uint32_t r_idx = inst.root_node_indices[0];
        const FlatDom &dom = doms[inst.doc_idx];
        const uint64_t sh = instance_simhash(doms, inst);

        size_t best_cluster = clusters.size();
        double best_sim = -1.0;

        for (size_t ci = 0; ci < clusters.size(); ++ci) {
            const double sim = normalized_stm_similarity(
                clusters[ci].medoid_schema,
                clusters[ci].medoid_node_count,
                dom,
                r_idx,
                interner,
                cfg.enable_weighted_stm,
                ws);
            const uint32_t hamming = static_cast<uint32_t>(
                hamming_distance(sh, clusters[ci].medoid_simhash));
            // Combine STM structural overlap and SimHash proximity
            if (sim >= sim_threshold && hamming <= 20) {
                if (sim > best_sim) {
                    best_sim = sim;
                    best_cluster = ci;
                }
            }
        }

        if (best_cluster == clusters.size()) {
            VariantCluster vc;
            vc.medoid_schema = build_schema_prototype(dom, r_idx, interner);
            vc.medoid_node_count = std::max<uint32_t>(1, count_subtree_nodes(dom, r_idx));
            vc.medoid_simhash = sh;
            vc.instance_indices.push_back(idx);
            clusters.push_back(std::move(vc));
        } else {
            clusters[best_cluster].instance_indices.push_back(idx);
        }
    }

    if (clusters.size() < 2) {
        return false;
    }

    // Require at least 2 clusters with >= 2 instances, OR 2+ clusters when total instances <= 4
    size_t supported_clusters = 0;
    for (const auto &vc : clusters) {
        if (vc.instance_indices.size() >= 2 || candidate.instances.size() <= 4) {
            ++supported_clusters;
        }
    }
    if (supported_clusters < 2) {
        return false;
    }

    AlignerConfig sub_cfg = cfg;
    sub_cfg.enable_disjunctive_schemas = false;

    out_schema = SchemaNode{};
    out_schema.is_disjunction = true;
    const RecordInstance &first_inst = candidate.instances[clusters[0].instance_indices[0]];
    const FlatNode &first_fn = doms[first_inst.doc_idx].nodes[first_inst.root_node_indices[0]];
    out_schema.tag_id = first_fn.tag_id;
    out_schema.tag_name = std::string(interner.resolve(first_fn.tag_id));
    out_schema.obs.instance_hits = static_cast<uint32_t>(candidate.instances.size());

    for (const auto &vc : clusters) {
        if (vc.instance_indices.size() < 2 && candidate.instances.size() > 4) {
            continue;
        }
        ContainerCandidate sub_cand = candidate;
        sub_cand.instances.clear();
        sub_cand.instances.reserve(vc.instance_indices.size());
        for (size_t i : vc.instance_indices) {
            sub_cand.instances.push_back(candidate.instances[i]);
        }
        SchemaNode variant = align_records(doms, interner, sub_cand, sub_cfg);
        out_schema.variants.push_back(std::move(variant));
    }

    return out_schema.variants.size() >= 2;
}

} // namespace eidos
