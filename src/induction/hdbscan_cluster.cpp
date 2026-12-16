#include "mdr_cluster.hpp"
#include "fingerprint.hpp"

#include <algorithm>
#include <limits>
#include <numeric>
#include <tuple>
#include <vector>

namespace eidos {
namespace {

struct MstEdge {
    uint32_t u = 0;
    uint32_t v = 0;
    uint8_t weight = 0;
};

struct CondensedNode {
    int32_t parent = -1;
    std::vector<int32_t> children;
    double birth_lambda = 0.0;
    double stability = 0.0;
    bool selected = false;
};

} // namespace

std::vector<int32_t> hdbscan_simhash_clusters(
    std::span<const uint64_t> simhashes,
    size_t min_cluster_size) {
    const size_t n = simhashes.size();
    std::vector<int32_t> labels(n, -1);
    if (n == 0 || min_cluster_size == 0 || n < min_cluster_size) {
        return labels;
    }
    if (min_cluster_size == 1 && n == 1) {
        labels[0] = 0;
        return labels;
    }

    // 1. k-NN core distance (k = min_cluster_size - 1, clamped to [1, n-1])
    const size_t k = std::min(n - 1, std::max<size_t>(1, min_cluster_size - 1));
    std::vector<uint8_t> core_dist(n, 0);
    std::vector<uint8_t> dist_row(n, 0);
    for (size_t i = 0; i < n; ++i) {
        for (size_t j = 0; j < n; ++j) {
            dist_row[j] = (i == j) ? 0 : hamming_distance(simhashes[i], simhashes[j]);
        }
        std::nth_element(dist_row.begin(), dist_row.begin() + static_cast<ptrdiff_t>(k), dist_row.end());
        core_dist[i] = dist_row[k];
    }

    // 2. Prim's MST over mutual reachability distance
    std::vector<uint8_t> in_mst(n, 0);
    std::vector<uint8_t> min_w(n, std::numeric_limits<uint8_t>::max());
    std::vector<uint32_t> parent_node(n, 0);
    min_w[0] = 0;

    std::vector<MstEdge> mst;
    mst.reserve(n - 1);

    for (size_t step = 0; step < n; ++step) {
        size_t u = n;
        uint8_t best = std::numeric_limits<uint8_t>::max();
        for (size_t i = 0; i < n; ++i) {
            if (!in_mst[i] && min_w[i] <= best) {
                if (min_w[i] < best || u == n) {
                    best = min_w[i];
                    u = i;
                }
            }
        }
        in_mst[u] = 1;
        if (step > 0) {
            const uint32_t a = parent_node[u];
            const uint32_t b = static_cast<uint32_t>(u);
            mst.push_back(MstEdge{std::min(a, b), std::max(a, b), best});
        }
        for (size_t v = 0; v < n; ++v) {
            if (in_mst[v]) continue;
            const uint8_t d = hamming_distance(simhashes[u], simhashes[v]);
            const uint8_t mrd = std::max({core_dist[u], core_dist[v], d});
            if (mrd < min_w[v]) {
                min_w[v] = mrd;
                parent_node[v] = static_cast<uint32_t>(u);
            }
        }
    }

    std::sort(mst.begin(), mst.end(), [](const MstEdge &a, const MstEdge &b) {
        return std::tie(a.weight, a.u, a.v) < std::tie(b.weight, b.u, b.v);
    });

    // 3. Single-linkage + Condensed Cluster Tree
    std::vector<uint32_t> uf(n);
    std::iota(uf.begin(), uf.end(), 0);
    std::vector<size_t> comp_size(n, 1);
    std::vector<int32_t> comp_cluster(n, -1);

    auto find_root = [&](uint32_t x) {
        while (uf[x] != x) {
            uf[x] = uf[uf[x]];
            x = uf[x];
        }
        return x;
    };

    std::vector<CondensedNode> tree;
    tree.push_back(CondensedNode{-1, {}, 0.0, 0.0, false}); // root cluster 0
    for (size_t i = 0; i < n; ++i) {
        comp_cluster[i] = 0;
    }

    // Track point -> deepest cluster assignment as we split top-down?
    // Since Union-Find builds bottom-up, we record each point's cluster at each split
    // by maintaining component member lists (deterministic, O(N log N) with small-to-large).
    std::vector<std::vector<uint32_t>> members(n);
    for (size_t i = 0; i < n; ++i) {
        members[i].push_back(static_cast<uint32_t>(i));
    }

    // First, build the dendrogram splits in bottom-up order, then assign condensed IDs top-down.
    // Simpler & exact: record dendrogram merges, then traverse top-down from root!
    struct MergeNode {
        int32_t left = -1;
        int32_t right = -1;
        uint32_t size = 1;
        double lambda = 0.0;
    };
    std::vector<MergeNode> dendro(2 * n - 1);
    for (size_t i = 0; i < n; ++i) {
        dendro[i] = MergeNode{-1, -1, 1, 2.0};
    }
    std::vector<int32_t> comp_dnode(n);
    std::iota(comp_dnode.begin(), comp_dnode.end(), 0);

    for (size_t e_idx = 0; e_idx < mst.size(); ++e_idx) {
        const auto &e = mst[e_idx];
        uint32_t ru = find_root(e.u);
        uint32_t rv = find_root(e.v);
        if (ru == rv) continue;
        if (comp_size[ru] < comp_size[rv]) std::swap(ru, rv);

        const int32_t d_idx = static_cast<int32_t>(n + e_idx);
        const double lam = (e.weight > 0) ? (1.0 / static_cast<double>(e.weight)) : 2.0;
        dendro[d_idx] = MergeNode{
            comp_dnode[ru],
            comp_dnode[rv],
            static_cast<uint32_t>(comp_size[ru] + comp_size[rv]),
            lam};

        uf[rv] = ru;
        comp_size[ru] += comp_size[rv];
        comp_dnode[ru] = d_idx;
    }

    const int32_t root_d = comp_dnode[find_root(0)];
    std::vector<int32_t> point_cluster(n, 0);

    auto collect_leaves = [&](auto &self, int32_t d_idx, int32_t cid) -> void {
        if (d_idx < static_cast<int32_t>(n)) {
            point_cluster[static_cast<size_t>(d_idx)] = cid;
            return;
        }
        self(self, dendro[d_idx].left, cid);
        self(self, dendro[d_idx].right, cid);
    };

    auto build_condensed = [&](auto &self, int32_t d_idx, int32_t cur_cid, double parent_lam) -> void {
        if (d_idx < static_cast<int32_t>(n)) {
            point_cluster[static_cast<size_t>(d_idx)] = cur_cid;
            tree[cur_cid].stability += (parent_lam - tree[cur_cid].birth_lambda);
            return;
        }
        const MergeNode &mn = dendro[d_idx];
        const uint32_t l_sz = dendro[mn.left].size;
        const uint32_t r_sz = dendro[mn.right].size;
        const bool l_big = l_sz >= min_cluster_size;
        const bool r_big = r_sz >= min_cluster_size;

        if (l_big && r_big) {
            const int32_t l_cid = static_cast<int32_t>(tree.size());
            tree.push_back(CondensedNode{cur_cid, {}, mn.lambda, 0.0, false});
            const int32_t r_cid = static_cast<int32_t>(tree.size());
            tree.push_back(CondensedNode{cur_cid, {}, mn.lambda, 0.0, false});
            tree[cur_cid].children.push_back(l_cid);
            tree[cur_cid].children.push_back(r_cid);
            self(self, mn.left, l_cid, mn.lambda);
            self(self, mn.right, r_cid, mn.lambda);
        } else if (l_big) {
            if (dendro[mn.left].lambda == mn.lambda || mn.lambda == parent_lam) {
                self(self, mn.right, cur_cid, mn.lambda);
            } else {
                tree[cur_cid].stability += static_cast<double>(r_sz) * (mn.lambda - tree[cur_cid].birth_lambda);
                collect_leaves(collect_leaves, mn.right, -1);
            }
            self(self, mn.left, cur_cid, mn.lambda);
        } else if (r_big) {
            if (dendro[mn.right].lambda == mn.lambda || mn.lambda == parent_lam) {
                self(self, mn.left, cur_cid, mn.lambda);
            } else {
                tree[cur_cid].stability += static_cast<double>(l_sz) * (mn.lambda - tree[cur_cid].birth_lambda);
                collect_leaves(collect_leaves, mn.left, -1);
            }
            self(self, mn.right, cur_cid, mn.lambda);
        } else {
            tree[cur_cid].stability += static_cast<double>(mn.size) * (mn.lambda - tree[cur_cid].birth_lambda);
            collect_leaves(collect_leaves, d_idx, cur_cid);
        }
    };

    build_condensed(build_condensed, root_d, 0, 0.0);

    // 4. Bottom-up stability selection (Excess of Mass)
    std::vector<double> subtree_stab(tree.size(), 0.0);
    for (size_t i = tree.size(); i-- > 0;) {
        if (tree[i].children.empty()) {
            subtree_stab[i] = tree[i].stability;
            tree[i].selected = true;
        } else {
            double child_sum = 0.0;
            for (int32_t ch : tree[i].children) {
                child_sum += subtree_stab[ch];
            }
            if (i > 0 && tree[i].stability > child_sum) {
                subtree_stab[i] = tree[i].stability;
                tree[i].selected = true;
                // Deselect descendants
                auto deselect = [&](auto &self, int32_t cid) -> void {
                    for (int32_t ch : tree[cid].children) {
                        tree[ch].selected = false;
                        self(self, ch);
                    }
                };
                deselect(deselect, static_cast<int32_t>(i));
            } else {
                subtree_stab[i] = child_sum;
            }
        }
    }

    // Map each condensed cluster to its selected ancestor (or -1 if none)
    std::vector<int32_t> selected_id(tree.size(), -1);
    int32_t next_flat = 0;
    for (size_t i = 0; i < tree.size(); ++i) {
        if (tree[i].selected) {
            selected_id[i] = next_flat++;
        }
    }
    auto resolve_flat = [&](int32_t cid) -> int32_t {
        while (cid >= 0) {
            if (selected_id[cid] >= 0) return selected_id[cid];
            cid = tree[cid].parent;
        }
        return -1;
    };

    for (size_t i = 0; i < n; ++i) {
        labels[i] = resolve_flat(point_cluster[i]);
    }
    return labels;
}

} // namespace eidos
