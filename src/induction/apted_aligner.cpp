#include "induction/apted_aligner.hpp"

#include "common/dom_text.hpp"
#include "fingerprint.hpp"

#include <algorithm>
#include <limits>
#include <unordered_map>

namespace eidos {
namespace {

constexpr int32_t kDeleteCost = 10;
constexpr int32_t kInsertCost = 10;
constexpr int32_t kDiffTagRenameCost = 25;

struct PostNode {
    uint32_t tag_id = 0;
    uint32_t lmd = 0;        // 1-indexed leftmost leaf descendant
    uint32_t parent_post = 0;
    uint32_t dom_idx = EIDOS_NO_NODE;
    SchemaNode *schema_ptr = nullptr;
    std::vector<uint32_t> class_ids;
};

struct PostTree {
    std::vector<PostNode> nodes; // 1-indexed: nodes[0] is dummy
    std::vector<uint32_t> keyroots;

    uint32_t size() const noexcept {
        return nodes.size() > 1 ? static_cast<uint32_t>(nodes.size() - 1) : 0;
    }
};

bool collect_schema_postorder(
    SchemaNode &s,
    const StringInterner &interner,
    uint32_t parent_post_placeholder,
    uint32_t max_nodes,
    PostTree &out,
    uint32_t &out_post_id) {
    if (out.size() >= max_nodes) return false;

    uint32_t first_child_lmd = 0;
    std::vector<uint32_t> child_posts;
    child_posts.reserve(s.children.size());

    for (auto &ch : s.children) {
        uint32_t cp = 0;
        if (!collect_schema_postorder(ch, interner, 0, max_nodes, out, cp)) {
            return false;
        }
        if (first_child_lmd == 0) {
            first_child_lmd = out.nodes[cp].lmd;
        }
        child_posts.push_back(cp);
    }

    if (out.size() >= max_nodes) return false;

    const uint32_t my_post = static_cast<uint32_t>(out.nodes.size());
    PostNode pn;
    pn.tag_id = s.tag_id != 0 ? s.tag_id : interner.find(s.tag_name);
    pn.lmd = (first_child_lmd != 0) ? first_child_lmd : my_post;
    pn.parent_post = parent_post_placeholder;
    pn.schema_ptr = &s;
    for (const auto &cls : s.static_classes) {
        const uint32_t cid = interner.find(cls);
        if (cid != 0) pn.class_ids.push_back(cid);
    }
    std::sort(pn.class_ids.begin(), pn.class_ids.end());
    out.nodes.push_back(std::move(pn));

    for (uint32_t cp : child_posts) {
        out.nodes[cp].parent_post = my_post;
    }
    out_post_id = my_post;
    return true;
}

bool collect_dom_postorder(
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    bool ignore_hashed_classes,
    bool enable_wrapper_contraction,
    uint32_t max_nodes,
    PostTree &out,
    uint32_t &out_post_id) {
    if (out.size() >= max_nodes) return false;

    const uint32_t eff_idx = enable_wrapper_contraction
        ? unwrap_transparent(dom, node_idx, interner)
        : node_idx;
    const FlatNode &fn = dom.nodes[eff_idx];
    if (fn.kind != FlatNodeKind::ELEMENT) return true;

    uint32_t first_child_lmd = 0;
    std::vector<uint32_t> child_posts;

    for (uint32_t c = fn.first_child_idx; c != EIDOS_NO_NODE; c = dom.nodes[c].next_sibling_idx) {
        if (dom.nodes[c].kind != FlatNodeKind::ELEMENT) continue;
        uint32_t cp = 0;
        if (!collect_dom_postorder(
                dom, c, interner, ignore_hashed_classes, enable_wrapper_contraction,
                max_nodes, out, cp)) {
            return false;
        }
        if (cp != 0) {
            if (first_child_lmd == 0) {
                first_child_lmd = out.nodes[cp].lmd;
            }
            child_posts.push_back(cp);
        }
    }

    if (out.size() >= max_nodes) return false;

    const uint32_t my_post = static_cast<uint32_t>(out.nodes.size());
    PostNode pn;
    pn.tag_id = fn.tag_id;
    pn.lmd = (first_child_lmd != 0) ? first_child_lmd : my_post;
    pn.dom_idx = eff_idx;
    for (uint32_t ci = 0; ci < fn.class_span_len; ++ci) {
        const uint32_t cid = dom.class_token_ids[fn.class_span_offset + ci];
        if (!ignore_hashed_classes || !is_hashed_class(interner.resolve(cid))) {
            pn.class_ids.push_back(cid);
        }
    }
    std::sort(pn.class_ids.begin(), pn.class_ids.end());
    pn.class_ids.erase(std::unique(pn.class_ids.begin(), pn.class_ids.end()), pn.class_ids.end());
    out.nodes.push_back(std::move(pn));

    for (uint32_t cp : child_posts) {
        out.nodes[cp].parent_post = my_post;
    }
    out_post_id = my_post;
    return true;
}

void compute_keyroots(PostTree &tree) {
    const uint32_t n = tree.size();
    tree.keyroots.clear();
    std::vector<uint8_t> seen_lmd(n + 1, 0);
    for (uint32_t i = n; i >= 1; --i) {
        const uint32_t l = tree.nodes[i].lmd;
        if (!seen_lmd[l]) {
            seen_lmd[l] = 1;
            tree.keyroots.push_back(i);
        }
    }
    std::reverse(tree.keyroots.begin(), tree.keyroots.end());
}

int32_t node_rename_cost(const PostNode &a, const PostNode &b) noexcept {
    if (a.tag_id != b.tag_id) {
        return kDiffTagRenameCost;
    }
    if (a.class_ids.empty() && b.class_ids.empty()) {
        return 0;
    }
    if (a.class_ids.empty() || b.class_ids.empty()) {
        return 3;
    }
    // Check sorted class intersection
    size_t i = 0;
    size_t j = 0;
    size_t shared = 0;
    while (i < a.class_ids.size() && j < b.class_ids.size()) {
        if (a.class_ids[i] == b.class_ids[j]) {
            ++shared;
            ++i;
            ++j;
        } else if (a.class_ids[i] < b.class_ids[j]) {
            ++i;
        } else {
            ++j;
        }
    }
    return shared > 0 ? 0 : 4;
}

// Backtracks the optimal node mapping from Zhang-Shasha treedist table.
void backtrack_forest(
    const PostTree &t1,
    const PostTree &t2,
    uint32_t i,
    uint32_t j,
    const std::vector<int32_t> &td,
    uint32_t stride2,
    std::vector<uint32_t> &schema_to_dom) {
    const uint32_t li = t1.nodes[i].lmd;
    const uint32_t lj = t2.nodes[j].lmd;
    const uint32_t rows = i - li + 2;
    const uint32_t cols = j - lj + 2;

    std::vector<int32_t> fd(static_cast<size_t>(rows) * cols, 0);
    auto at = [&](uint32_t r, uint32_t c) -> int32_t & {
        return fd[static_cast<size_t>(r) * cols + c];
    };

    for (uint32_t r = 1; r < rows; ++r) {
        at(r, 0) = at(r - 1, 0) + kDeleteCost;
    }
    for (uint32_t c = 1; c < cols; ++c) {
        at(0, c) = at(0, c - 1) + kInsertCost;
    }

    for (uint32_t r = 1; r < rows; ++r) {
        const uint32_t i1 = li + r - 1;
        for (uint32_t c = 1; c < cols; ++c) {
            const uint32_t j1 = lj + c - 1;
            const int32_t del = at(r - 1, c) + kDeleteCost;
            const int32_t ins = at(r, c - 1) + kInsertCost;
            int32_t match = 0;
            if (t1.nodes[i1].lmd == li && t2.nodes[j1].lmd == lj) {
                match = at(r - 1, c - 1) + node_rename_cost(t1.nodes[i1], t2.nodes[j1]);
            } else {
                const uint32_t p = t1.nodes[i1].lmd - li;
                const uint32_t q = t2.nodes[j1].lmd - lj;
                match = at(p, q) + td[static_cast<size_t>(i1) * stride2 + j1];
            }
            at(r, c) = std::min({del, ins, match});
        }
    }

    // Backtrack from (rows - 1, cols - 1)
    uint32_t r = rows - 1;
    uint32_t c = cols - 1;
    while (r > 0 || c > 0) {
        if (r > 0 && at(r, c) == at(r - 1, c) + kDeleteCost) {
            --r;
        } else if (c > 0 && at(r, c) == at(r, c - 1) + kInsertCost) {
            --c;
        } else {
            const uint32_t i1 = li + r - 1;
            const uint32_t j1 = lj + c - 1;
            if (t1.nodes[i1].lmd == li && t2.nodes[j1].lmd == lj) {
                if (t1.nodes[i1].tag_id == t2.nodes[j1].tag_id) {
                    schema_to_dom[i1] = j1;
                }
                --r;
                --c;
            } else {
                backtrack_forest(t1, t2, i1, j1, td, stride2, schema_to_dom);
                r = t1.nodes[i1].lmd - li;
                c = t2.nodes[j1].lmd - lj;
            }
        }
    }
}

void record_dom_node_observations(
    SchemaNode &schema,
    const FlatDom &dom,
    uint32_t dom_idx,
    const StringInterner &interner,
    bool ignore_hashed_classes) {
    const FlatNode &fn = dom.nodes[dom_idx];
    schema.obs.instance_hits += 1;

    std::string direct;
    common::append_direct_text(dom, dom_idx, direct);
    if (!direct.empty()) {
        schema.obs.observed_texts.push_back(std::move(direct));
    }

    std::vector<uint32_t> classes;
    classes.reserve(fn.class_span_len);
    for (uint32_t i = 0; i < fn.class_span_len; ++i) {
        const uint32_t cid = dom.class_token_ids[fn.class_span_offset + i];
        if (!ignore_hashed_classes || !is_hashed_class(interner.resolve(cid))) {
            classes.push_back(cid);
        }
    }
    std::sort(classes.begin(), classes.end());
    classes.erase(std::unique(classes.begin(), classes.end()), classes.end());
    schema.obs.observed_class_sets.push_back(std::move(classes));

    for (uint32_t i = 0; i < fn.attr_span_len; ++i) {
        const FlatAttr &fa = dom.attrs[fn.attr_span_offset + i];
        const std::string aname(interner.resolve(fa.name_id));
        if (aname == "class") continue;
        schema.obs.attr_presence_counts[aname] += 1;
        schema.obs.observed_attrs[aname].emplace_back(dom.attr_value_view(fa));
    }
}

SchemaNode build_optional_subtree(
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    bool ignore_hashed_classes,
    bool enable_wrapper_contraction) {
    const uint32_t eff = enable_wrapper_contraction
        ? unwrap_transparent(dom, node_idx, interner)
        : node_idx;
    const FlatNode &fn = dom.nodes[eff];
    SchemaNode s;
    s.tag_id = fn.tag_id;
    s.tag_name = std::string(interner.resolve(fn.tag_id));
    s.is_optional = true;
    record_dom_node_observations(s, dom, eff, interner, ignore_hashed_classes);
    for (uint32_t c = fn.first_child_idx; c != EIDOS_NO_NODE; c = dom.nodes[c].next_sibling_idx) {
        if (dom.nodes[c].kind == FlatNodeKind::ELEMENT) {
            s.children.push_back(build_optional_subtree(
                dom, c, interner, ignore_hashed_classes, enable_wrapper_contraction));
        }
    }
    return s;
}

} // namespace

bool compute_apted_mapping(
    SchemaNode &schema_root,
    const FlatDom &dom,
    uint32_t dom_root_idx,
    const StringInterner &interner,
    bool ignore_hashed_classes,
    bool enable_wrapper_contraction,
    uint32_t max_nodes,
    AptedMappingResult &out) {
    out = AptedMappingResult{};
    if (max_nodes == 0 || dom_root_idx == EIDOS_NO_NODE) {
        return false;
    }

    PostTree t1;
    t1.nodes.emplace_back(); // 1-indexed
    uint32_t root1 = 0;
    if (!collect_schema_postorder(schema_root, interner, 0, max_nodes, t1, root1) ||
        t1.size() == 0) {
        return false;
    }

    PostTree t2;
    t2.nodes.emplace_back(); // 1-indexed
    uint32_t root2 = 0;
    if (!collect_dom_postorder(
            dom, dom_root_idx, interner, ignore_hashed_classes,
            enable_wrapper_contraction, max_nodes, t2, root2) ||
        t2.size() == 0) {
        return false;
    }

    compute_keyroots(t1);
    compute_keyroots(t2);

    const uint32_t n1 = t1.size();
    const uint32_t n2 = t2.size();
    const uint32_t stride2 = n2 + 1;
    std::vector<int32_t> td(static_cast<size_t>(n1 + 1) * stride2, 0);
    std::vector<int32_t> fd;

    for (uint32_t i : t1.keyroots) {
        for (uint32_t j : t2.keyroots) {
            const uint32_t li = t1.nodes[i].lmd;
            const uint32_t lj = t2.nodes[j].lmd;
            const uint32_t rows = i - li + 2;
            const uint32_t cols = j - lj + 2;
            fd.assign(static_cast<size_t>(rows) * cols, 0);
            auto at = [&](uint32_t r, uint32_t c) -> int32_t & {
                return fd[static_cast<size_t>(r) * cols + c];
            };
            for (uint32_t r = 1; r < rows; ++r) at(r, 0) = at(r - 1, 0) + kDeleteCost;
            for (uint32_t c = 1; c < cols; ++c) at(0, c) = at(0, c - 1) + kInsertCost;

            for (uint32_t r = 1; r < rows; ++r) {
                const uint32_t i1 = li + r - 1;
                for (uint32_t c = 1; c < cols; ++c) {
                    const uint32_t j1 = lj + c - 1;
                    const int32_t del = at(r - 1, c) + kDeleteCost;
                    const int32_t ins = at(r, c - 1) + kInsertCost;
                    int32_t match = 0;
                    if (t1.nodes[i1].lmd == li && t2.nodes[j1].lmd == lj) {
                        match = at(r - 1, c - 1) + node_rename_cost(t1.nodes[i1], t2.nodes[j1]);
                        at(r, c) = std::min({del, ins, match});
                        td[static_cast<size_t>(i1) * stride2 + j1] = at(r, c);
                    } else {
                        const uint32_t p = t1.nodes[i1].lmd - li;
                        const uint32_t q = t2.nodes[j1].lmd - lj;
                        match = at(p, q) + td[static_cast<size_t>(i1) * stride2 + j1];
                        at(r, c) = std::min({del, ins, match});
                    }
                }
            }
        }
    }

    std::vector<uint32_t> schema_to_dom(n1 + 1, 0);
    backtrack_forest(t1, t2, n1, n2, td, stride2, schema_to_dom);

    out.executed = true;
    out.edit_distance = td[static_cast<size_t>(n1) * stride2 + n2];
    out.dom_node_indices.reserve(n2);
    out.mapped_schema_nodes.assign(n2, nullptr);

    std::vector<uint32_t> dom_to_schema(n2 + 1, 0);
    for (uint32_t s = 1; s <= n1; ++s) {
        if (schema_to_dom[s] != 0) {
            dom_to_schema[schema_to_dom[s]] = s;
        }
    }

    for (uint32_t d = 1; d <= n2; ++d) {
        out.dom_node_indices.push_back(t2.nodes[d].dom_idx);
        if (dom_to_schema[d] != 0) {
            out.mapped_schema_nodes[d - 1] = t1.nodes[dom_to_schema[d]].schema_ptr;
        }
    }
    return true;
}

void apply_apted_mapping_to_schema(
    SchemaNode &schema_root,
    const FlatDom &dom,
    uint32_t dom_root_idx,
    const StringInterner &interner,
    bool ignore_hashed_classes,
    bool enable_wrapper_contraction,
    const AptedMappingResult &mapping) {
    if (!mapping.executed) return;

    std::unordered_map<uint32_t, SchemaNode *> dom_to_schema;
    dom_to_schema.reserve(mapping.dom_node_indices.size());
    for (size_t i = 0; i < mapping.dom_node_indices.size(); ++i) {
        if (mapping.mapped_schema_nodes[i] != nullptr) {
            dom_to_schema[mapping.dom_node_indices[i]] = mapping.mapped_schema_nodes[i];
        }
    }

    // Walk DOM top-down; record hits on mapped nodes. When an unmapped intermediate wrapper
    // contains a mapped descendant, we skip the wrapper in the schema hierarchy and attach
    // the mapped descendant's observations directly, while truly new leaf/subtree nodes
    // are deferred and spliced as optional children after the walk so vector reallocation
    // cannot invalidate raw SchemaNode pointers stored in `dom_to_schema`.
    struct PendingInsertion {
        SchemaNode *parent = nullptr;
        uint32_t parent_depth = 0;
        SchemaNode subtree;
    };
    std::vector<PendingInsertion> pending_insertions;

    auto walk = [&](auto &self, uint32_t node_idx, SchemaNode *nearest_mapped_parent, uint32_t parent_depth) -> void {
        const uint32_t eff = enable_wrapper_contraction
            ? unwrap_transparent(dom, node_idx, interner)
            : node_idx;
        const FlatNode &fn = dom.nodes[eff];
        if (fn.kind != FlatNodeKind::ELEMENT) return;

        auto it = dom_to_schema.find(eff);
        if (it != dom_to_schema.end()) {
            SchemaNode *s = it->second;
            record_dom_node_observations(*s, dom, eff, interner, ignore_hashed_classes);
            for (uint32_t c = fn.first_child_idx; c != EIDOS_NO_NODE; c = dom.nodes[c].next_sibling_idx) {
                if (dom.nodes[c].kind == FlatNodeKind::ELEMENT) {
                    self(self, c, s, parent_depth + 1u);
                }
            }
            return;
        }

        // Unmapped node: check if any descendant is mapped (i.e. this node is an inserted wrapper).
        bool has_mapped_descendant = false;
        std::vector<uint32_t> stack;
        for (uint32_t c = fn.first_child_idx; c != EIDOS_NO_NODE; c = dom.nodes[c].next_sibling_idx) {
            if (dom.nodes[c].kind == FlatNodeKind::ELEMENT) stack.push_back(c);
        }
        while (!stack.empty()) {
            const uint32_t cur = stack.back();
            stack.pop_back();
            const uint32_t ceff = enable_wrapper_contraction
                ? unwrap_transparent(dom, cur, interner)
                : cur;
            if (dom_to_schema.find(ceff) != dom_to_schema.end()) {
                has_mapped_descendant = true;
                break;
            }
            for (uint32_t gc = dom.nodes[ceff].first_child_idx;
                 gc != EIDOS_NO_NODE;
                 gc = dom.nodes[gc].next_sibling_idx) {
                if (dom.nodes[gc].kind == FlatNodeKind::ELEMENT) stack.push_back(gc);
            }
        }

        if (has_mapped_descendant) {
            // Skip intermediate wrapper and continue descending with `nearest_mapped_parent`.
            for (uint32_t c = fn.first_child_idx; c != EIDOS_NO_NODE; c = dom.nodes[c].next_sibling_idx) {
                if (dom.nodes[c].kind == FlatNodeKind::ELEMENT) {
                    self(self, c, nearest_mapped_parent, parent_depth);
                }
            }
        } else if (nearest_mapped_parent != nullptr) {
            pending_insertions.push_back(PendingInsertion{
                nearest_mapped_parent,
                parent_depth,
                build_optional_subtree(
                    dom, eff, interner, ignore_hashed_classes, enable_wrapper_contraction),
            });
        }
    };

    walk(walk, dom_root_idx, &schema_root, 0u);

    // Apply deepest parents first so reallocating an ancestor's `children` vector
    // can never invalidate a still-pending descendant `parent` pointer.
    std::stable_sort(
        pending_insertions.begin(),
        pending_insertions.end(),
        [](const PendingInsertion &a, const PendingInsertion &b) noexcept {
            return a.parent_depth > b.parent_depth;
        });
    for (auto &ins : pending_insertions) {
        ins.parent->children.push_back(std::move(ins.subtree));
    }
}

} // namespace eidos
