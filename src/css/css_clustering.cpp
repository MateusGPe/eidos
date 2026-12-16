#include "eidos_css.hpp"

#include "common/hex_utils.hpp"
#include "css/class_classifier.hpp"
#include "css/css_internal.hpp"
#include "css/css_parser.hpp"
#include "css/css_usage.hpp"
#include "eidos.h"
#include "eidos_lxq.hpp"
#include "fingerprint.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"

#include <algorithm>
#include <span>
#include <unordered_map>
#include <unordered_set>

namespace eidos::css {

uint64_t compute_property_signature_hash(const std::vector<CssDeclaration> &declarations) noexcept {
    if (declarations.empty()) {
        return 0;
    }
    std::string canonical;
    canonical.reserve(declarations.size() * 24);
    for (const auto &d : declarations) {
        canonical.append(d.property);
        canonical.push_back(':');
        canonical.append(d.value);
        if (d.important) {
            canonical.append("!important");
        }
        canonical.push_back(';');
    }
    return eidos::fnv1a_64(canonical);
}

float compute_property_jaccard(
    const std::vector<CssDeclaration> &a,
    const std::vector<CssDeclaration> &b) noexcept {
    if (a.empty() && b.empty()) {
        return 1.0f;
    }
    if (a.empty() || b.empty()) {
        return 0.0f;
    }

    size_t i = 0;
    size_t j = 0;
    float intersection = 0.0f;
    size_t matched_pairs = 0;

    while (i < a.size() && j < b.size()) {
        if (a[i].property == b[j].property) {
            if (a[i].value == b[j].value && a[i].important == b[j].important) {
                intersection += 1.0f;
            } else {
                intersection += 0.35f;
            }
            ++matched_pairs;
            ++i;
            ++j;
        } else if (a[i].property < b[j].property) {
            ++i;
        } else {
            ++j;
        }
    }

    const size_t union_size = a.size() + b.size() - matched_pairs;
    if (union_size == 0) {
        return 0.0f;
    }
    return std::min(1.0f, intersection / static_cast<float>(union_size));
}

ClassClassification classify_class_token(
    std::string_view token,
    uint32_t dom_occurrence_count,
    bool detect_minified,
    bool stylesheet_looks_minified) noexcept {
    css_heuristics::ClassifierConfig cfg;
    cfg.detect_minified = detect_minified;
    cfg.stylesheet_looks_minified = stylesheet_looks_minified;
    const auto res = css_heuristics::classify_class_name(token, cfg, dom_occurrence_count);
    return {res.score, res.is_obfuscated, res.reason};
}

bool is_random_or_minified_class(
    std::string_view token,
    bool detect_minified,
    bool stylesheet_looks_minified) noexcept {
    return classify_class_token(token, 0, detect_minified, stylesheet_looks_minified).is_obfuscated;
}

namespace detail {
namespace {

bool compute_looks_minified(
    const std::unordered_map<std::string, std::vector<CssDeclaration>> &class_decls) {
    if (class_decls.empty()) {
        return false;
    }
    size_t short_count = 0;
    for (const auto &[cls, _] : class_decls) {
        if (cls.size() <= 3 && !css_heuristics::is_common_short_semantic(cls)) {
            ++short_count;
        }
    }
    return short_count >= 4 || short_count * 10 >= class_decls.size() * 3;
}

uint64_t compute_group_context_hash(const HtmlUsageProfile &usage) noexcept {
    std::string key;
    if (!usage.parent_tag_counts.empty()) {
        key.append(usage.parent_tag_counts.front().first);
    }
    key.push_back('|');
    const int depth_bucket = static_cast<int>(usage.avg_depth + 0.5f);
    key.append(std::to_string(depth_bucket));
    key.push_back('|');
    key.append(common::u64_to_hex(usage.centroid_simhash));
    return eidos::fnv1a_64(key);
}

uint64_t usage_hamming_or_zero(
    const HtmlUsageProfile *a,
    const HtmlUsageProfile *b) noexcept {
    if (a == nullptr || b == nullptr || a->occurrence_count == 0 || b->occurrence_count == 0) {
        return 0;
    }
    return eidos::hamming_distance(a->centroid_simhash, b->centroid_simhash);
}

} // namespace

CssSignatureStore analyze_css_from_docs(
    const std::vector<std::string_view> &css_buffers,
    std::span<const Document *const> docs,
    std::span<FlatDom> doms,
    StringInterner &interner,
    const CssSignatureStore *reference_store,
    const CssAnalyzeConfig &cfg) {
    CssSignatureStore store;
    std::unordered_map<std::string, std::vector<CssDeclaration>> class_decls;

    for (std::string_view css : css_buffers) {
        if (!css.empty()) {
            (void)detail::parse_stylesheet_classes(css, class_decls);
        }
    }

    std::unordered_map<std::string, detail::UsageAccumulator> usage_acc;
    std::unordered_set<std::string> resolved_hrefs;

    const size_t doc_count = std::min(docs.size(), doms.size());
    for (size_t di = 0; di < doc_count; ++di) {
        const Document *doc_ptr = docs[di];
        if (doc_ptr == nullptr || !doc_ptr->isValid()) {
            continue;
        }
        FlatDom &dom = doms[di];
        if (dom.nodes.empty()) {
            continue;
        }

        std::vector<std::string> style_blocks;
        std::vector<std::string> hrefs;
        std::vector<detail::InlineStyleNode> inline_nodes;
        detail::extract_doc_css_sources(
            *doc_ptr, cfg.include_inline_styles, style_blocks, hrefs, inline_nodes);

        for (const auto &css_block : style_blocks) {
            (void)detail::parse_stylesheet_classes(css_block, class_decls);
        }
        if (cfg.resolve_local_links && !cfg.base_dir.empty()) {
            for (const auto &href : hrefs) {
                if (!resolved_hrefs.insert(href).second) continue;
                std::string local_css;
                if (detail::read_local_css_file(cfg.base_dir, href, local_css)) {
                    (void)detail::parse_stylesheet_classes(local_css, class_decls);
                }
            }
        }

        const bool doc_looks_minified = compute_looks_minified(class_decls);

        compute_merkle_hashes(dom);
        std::vector<uint32_t> dom_counts(interner.size(), 0);
        for (uint32_t cid : dom.class_token_ids) {
            if (cid < dom_counts.size()) {
                ++dom_counts[cid];
            }
        }
        auto saved_class_ids = dom.class_token_ids;
        const uint32_t masked_id = interner.intern("css-000000");
        for (uint32_t &cid : dom.class_token_ids) {
            const uint32_t occ = (cid < dom_counts.size()) ? dom_counts[cid] : 0;
            if (classify_class_token(interner.resolve(cid), occ, cfg.detect_minified, doc_looks_minified).is_obfuscated) {
                cid = masked_id;
            }
        }
        compute_simhashes(dom, interner, /*ignore_hashed_classes=*/true);
        dom.class_token_ids = std::move(saved_class_ids);

        for (uint32_t i = 0; i < dom.nodes.size(); ++i) {
            const FlatNode &node = dom.nodes[i];
            if (node.kind != FlatNodeKind::ELEMENT) continue;
            const std::string_view tag = interner.resolve(node.tag_id);
            std::string_view parent_tag;
            if (node.parent_idx != EIDOS_NO_NODE && node.parent_idx < dom.nodes.size()) {
                parent_tag = interner.resolve(dom.nodes[node.parent_idx].tag_id);
            }

            const uint32_t cls_end = node.class_span_offset + node.class_span_len;
            for (uint32_t c = node.class_span_offset; c < cls_end; ++c) {
                const std::string_view tok = interner.resolve(dom.class_token_ids[c]);
                if (!tok.empty()) {
                    usage_acc[std::string(tok)].add(tag, parent_tag, node.depth, node.simhash);
                }
            }
        }

        std::vector<std::vector<CssDeclaration>> parsed_inlines;
        detail::parse_inline_declarations_batch(inline_nodes, parsed_inlines);
        for (size_t idx = 0; idx < inline_nodes.size(); ++idx) {
            if (parsed_inlines[idx].empty()) {
                continue;
            }
            const auto &in = inline_nodes[idx];
            CssClassSignature sig;
            sig.class_name = "inline@" + in.tag + "#" + std::to_string(store.inline_signatures.size());
            sig.declarations = std::move(parsed_inlines[idx]);
            sig.prop_hash = compute_property_signature_hash(sig.declarations);
            sig.is_random_or_minified = true;
            sig.token_kind = "inline";
            usage_acc[sig.class_name].add(in.tag, in.parent_tag, in.depth, 0);
            store.inline_signatures.push_back(std::move(sig));
        }
    }

    for (auto &[cls, acc] : usage_acc) {
        store.class_usage.emplace(cls, acc.finalize());
    }

    const bool looks_minified = compute_looks_minified(class_decls);

    std::vector<std::string> sorted_classes;
    sorted_classes.reserve(class_decls.size());
    for (const auto &[cls, _] : class_decls) {
        sorted_classes.push_back(cls);
    }
    std::sort(sorted_classes.begin(), sorted_classes.end());

    for (const auto &cls : sorted_classes) {
        auto &decls = class_decls[cls];
        detail::canonicalize_declarations(decls);
        if (decls.empty()) continue;

        CssClassSignature sig;
        sig.class_name = cls;
        sig.declarations = decls;
        sig.prop_hash = compute_property_signature_hash(sig.declarations);
        const auto it_usage = store.class_usage.find(cls);
        const uint32_t dom_count =
            (it_usage != store.class_usage.end()) ? it_usage->second.occurrence_count : 0;
        if (classify_class_token(cls, dom_count, /*detect_minified=*/false, false).is_obfuscated) {
            sig.is_random_or_minified = true;
            sig.token_kind = "hashed";
        } else if (classify_class_token(cls, dom_count, cfg.detect_minified, looks_minified).is_obfuscated) {
            sig.is_random_or_minified = true;
            sig.token_kind = "minified";
        } else {
            sig.is_random_or_minified = false;
            sig.token_kind = "semantic";
        }
        store.signatures.push_back(std::move(sig));
    }

    std::vector<const CssClassSignature *> candidates;
    for (const auto &sig : store.signatures) {
        if (sig.is_random_or_minified) {
            candidates.push_back(&sig);
        }
    }
    std::sort(candidates.begin(), candidates.end(), [](const CssClassSignature *a, const CssClassSignature *b) {
        if (a->prop_hash != b->prop_hash) return a->prop_hash < b->prop_hash;
        return a->class_name < b->class_name;
    });

    const size_t n = candidates.size();
    std::vector<uint8_t> visited(n, 0);
    for (size_t i = 0; i < n; ++i) {
        if (visited[i]) continue;
        visited[i] = 1;

        const CssClassSignature *anchor = candidates[i];
        const auto it_ua = store.class_usage.find(anchor->class_name);
        const HtmlUsageProfile *ua = (it_ua != store.class_usage.end()) ? &it_ua->second : nullptr;

        std::vector<size_t> cluster{i};
        for (size_t j = i + 1; j < n; ++j) {
            if (visited[j]) continue;
            const CssClassSignature *sb = candidates[j];
            const bool anchor_prop_match =
                (anchor->prop_hash == sb->prop_hash) ||
                (compute_property_jaccard(anchor->declarations, sb->declarations) >= cfg.min_prop_jaccard);
            if (!anchor_prop_match) continue;

            const auto it_ub = store.class_usage.find(sb->class_name);
            const HtmlUsageProfile *ub = (it_ub != store.class_usage.end()) ? &it_ub->second : nullptr;
            if (!detail::html_usages_compatible(ua, ub, cfg.max_simhash_hamming)) {
                continue;
            }

            // Complete-linkage guard: ensure candidate `j` is also compatible with all existing cluster members.
            bool all_ok = true;
            for (size_t k_idx = 1; k_idx < cluster.size(); ++k_idx) {
                const CssClassSignature *sk = candidates[cluster[k_idx]];
                const bool pair_prop =
                    (sk->prop_hash == sb->prop_hash) ||
                    (compute_property_jaccard(sk->declarations, sb->declarations) >= cfg.min_prop_jaccard);
                if (!pair_prop) {
                    all_ok = false;
                    break;
                }
                const auto it_uk = store.class_usage.find(sk->class_name);
                const HtmlUsageProfile *uk = (it_uk != store.class_usage.end()) ? &it_uk->second : nullptr;
                if (!detail::html_usages_compatible(uk, ub, cfg.max_simhash_hamming)) {
                    all_ok = false;
                    break;
                }
            }
            if (!all_ok) continue;

            visited[j] = 1;
            cluster.push_back(j);
        }

        // Choose representative deterministically by (occurrence_count desc, decl_count desc, prop_hash asc, class_name asc)
        const CssClassSignature *rep = candidates[cluster.front()];
        uint32_t rep_occ = 0;
        if (const auto it_r = store.class_usage.find(rep->class_name); it_r != store.class_usage.end()) {
            rep_occ = it_r->second.occurrence_count;
        }
        for (size_t k_idx = 1; k_idx < cluster.size(); ++k_idx) {
            const CssClassSignature *cand = candidates[cluster[k_idx]];
            uint32_t cand_occ = 0;
            if (const auto it_c = store.class_usage.find(cand->class_name); it_c != store.class_usage.end()) {
                cand_occ = it_c->second.occurrence_count;
            }
            const bool better =
                (cand_occ != rep_occ) ? (cand_occ > rep_occ)
                : (cand->declarations.size() != rep->declarations.size())
                    ? (cand->declarations.size() > rep->declarations.size())
                    : (cand->prop_hash != rep->prop_hash)
                        ? (cand->prop_hash < rep->prop_hash)
                        : (cand->class_name < rep->class_name);
            if (better) {
                rep = cand;
                rep_occ = cand_occ;
            }
        }

        CssClassGroup grp;
        grp.prop_hash = rep->prop_hash;
        grp.representative_declarations = rep->declarations;
        for (size_t idx : cluster) {
            const auto *s = candidates[idx];
            grp.members.push_back(s->class_name);
            const auto it_u = store.class_usage.find(s->class_name);
            if (it_u != store.class_usage.end()) {
                detail::merge_usage_profiles(grp.usage, it_u->second);
            }
        }
        std::sort(grp.members.begin(), grp.members.end());

        std::string primary_tag = grp.usage.tag_counts.empty()
                                      ? "any"
                                      : grp.usage.tag_counts.front().first;
        grp.group_id = "grp_" + common::u64_to_hex(grp.prop_hash) + "_" + primary_tag;
        store.groups.push_back(std::move(grp));
    }

    // Disambiguate colliding group_ids deterministically using DOM context hash.
    std::map<std::string, std::vector<size_t>> id_indices;
    for (size_t gi = 0; gi < store.groups.size(); ++gi) {
        id_indices[store.groups[gi].group_id].push_back(gi);
    }
    for (auto &[gid, idxs] : id_indices) {
        if (idxs.size() <= 1) continue;
        std::sort(idxs.begin(), idxs.end(), [&](size_t a, size_t b) {
            const auto &ua = store.groups[a].usage;
            const auto &ub = store.groups[b].usage;
            const std::string_view pa = ua.parent_tag_counts.empty() ? std::string_view{} : std::string_view(ua.parent_tag_counts.front().first);
            const std::string_view pb = ub.parent_tag_counts.empty() ? std::string_view{} : std::string_view(ub.parent_tag_counts.front().first);
            if (pa != pb) return pa < pb;
            const int da = static_cast<int>(ua.avg_depth + 0.5f);
            const int db = static_cast<int>(ub.avg_depth + 0.5f);
            if (da != db) return da < db;
            if (ua.centroid_simhash != ub.centroid_simhash) {
                return ua.centroid_simhash < ub.centroid_simhash;
            }
            return store.groups[a].members < store.groups[b].members;
        });
        std::map<std::string, uint32_t> suffix_counts;
        for (size_t gi : idxs) {
            const uint64_t chash = detail::compute_group_context_hash(store.groups[gi].usage);
            std::string candidate_id = store.groups[gi].group_id + "_" + common::u64_to_hex(chash).substr(0, 8);
            const uint32_t seq = ++suffix_counts[candidate_id];
            if (seq > 1) {
                candidate_id += "_" + std::to_string(seq);
            }
            store.groups[gi].group_id = std::move(candidate_id);
        }
    }

    if (reference_store != nullptr && !reference_store->groups.empty()) {
        const auto matched = match_classes_to_groups(
            store, *reference_store, cfg.min_prop_jaccard, cfg.max_simhash_hamming);
        for (auto &grp : store.groups) {
            for (const auto &m : grp.members) {
                auto it = matched.find(m);
                if (it != matched.end()) {
                    grp.group_id = it->second;
                    break;
                }
            }
        }
    }

    return store;
}

} // namespace detail

CssSignatureStore analyze_css_and_html(
    const std::vector<std::string_view> &css_buffers,
    const std::vector<std::string_view> &html_docs,
    const CssSignatureStore *reference_store,
    const CssAnalyzeConfig &cfg) {
    StringInterner interner;
    std::vector<Document> parsed_docs;
    std::vector<const Document *> doc_ptrs;
    std::vector<FlatDom> doms;
    parsed_docs.reserve(html_docs.size());
    doc_ptrs.reserve(html_docs.size());
    doms.reserve(html_docs.size());

    for (std::string_view html : html_docs) {
        if (html.empty()) continue;
        Document doc;
        if (!doc.parseMemory(html) || !doc.isValid()) {
            continue;
        }
        FlatDom dom;
        if (!ingest_document(doc, interner, dom)) {
            continue;
        }
        parsed_docs.push_back(std::move(doc));
        doms.push_back(std::move(dom));
    }
    for (const auto &doc : parsed_docs) {
        doc_ptrs.push_back(&doc);
    }
    return detail::analyze_css_from_docs(
        css_buffers, doc_ptrs, doms, interner, reference_store, cfg);
}

std::unordered_map<std::string, std::string> match_classes_to_groups(
    const CssSignatureStore &observed,
    const CssSignatureStore &reference,
    float min_prop_jaccard,
    uint8_t max_simhash_hamming) {
    std::unordered_map<std::string, std::string> result;

    std::unordered_map<uint64_t, std::vector<size_t>> ref_groups_by_hash;
    ref_groups_by_hash.reserve(reference.groups.size());
    for (size_t gi = 0; gi < reference.groups.size(); ++gi) {
        ref_groups_by_hash[reference.groups[gi].prop_hash].push_back(gi);
    }

    std::unordered_map<uint64_t, std::vector<size_t>> ref_sigs_by_hash;
    ref_sigs_by_hash.reserve(reference.signatures.size());
    for (size_t si = 0; si < reference.signatures.size(); ++si) {
        if (reference.signatures[si].is_random_or_minified) {
            ref_sigs_by_hash[reference.signatures[si].prop_hash].push_back(si);
        }
    }

    for (const auto &sig : observed.signatures) {
        if (!sig.is_random_or_minified) {
            continue;
        }
        const auto it_obs_u = observed.class_usage.find(sig.class_name);
        const HtmlUsageProfile *obs_u =
            (it_obs_u != observed.class_usage.end()) ? &it_obs_u->second : nullptr;

        float best_score = -1.0f;
        uint64_t best_hamming = UINT64_MAX;
        std::string best_group_id;

        // 1. O(1) exact prop_hash fast path in reference.groups
        if (const auto it_exact = ref_groups_by_hash.find(sig.prop_hash);
            it_exact != ref_groups_by_hash.end()) {
            for (size_t gi : it_exact->second) {
                const auto &ref_grp = reference.groups[gi];
                if (!detail::html_usages_compatible(obs_u, &ref_grp.usage, max_simhash_hamming)) {
                    continue;
                }
                const uint64_t hd = detail::usage_hamming_or_zero(obs_u, &ref_grp.usage);
                if (best_group_id.empty() || hd < best_hamming) {
                    best_score = 1.0f;
                    best_hamming = hd;
                    best_group_id = ref_grp.group_id;
                }
            }
        }

        // 2. Jaccard fallback across reference.groups
        if (best_group_id.empty()) {
            for (const auto &ref_grp : reference.groups) {
                if (!detail::html_usages_compatible(obs_u, &ref_grp.usage, max_simhash_hamming)) {
                    continue;
                }
                const float score = (sig.prop_hash == ref_grp.prop_hash)
                                        ? 1.0f
                                        : compute_property_jaccard(
                                              sig.declarations, ref_grp.representative_declarations);
                if (score >= min_prop_jaccard) {
                    const uint64_t hd = detail::usage_hamming_or_zero(obs_u, &ref_grp.usage);
                    if (score > best_score || (score == best_score && hd < best_hamming)) {
                        best_score = score;
                        best_hamming = hd;
                        best_group_id = ref_grp.group_id;
                    }
                }
            }
        }

        // 3. Singleton fallback in reference.signatures (exact hash then Jaccard)
        if (best_group_id.empty()) {
            if (const auto it_exact_s = ref_sigs_by_hash.find(sig.prop_hash);
                it_exact_s != ref_sigs_by_hash.end()) {
                for (size_t si : it_exact_s->second) {
                    const auto &ref_sig = reference.signatures[si];
                    const auto it_ref_u = reference.class_usage.find(ref_sig.class_name);
                    const HtmlUsageProfile *ref_u =
                        (it_ref_u != reference.class_usage.end()) ? &it_ref_u->second : nullptr;
                    if (!detail::html_usages_compatible(obs_u, ref_u, max_simhash_hamming)) {
                        continue;
                    }
                    const uint64_t hd = detail::usage_hamming_or_zero(obs_u, ref_u);
                    if (best_group_id.empty() || hd < best_hamming) {
                        best_score = 1.0f;
                        best_hamming = hd;
                        best_group_id = "sig_" + common::u64_to_hex(ref_sig.prop_hash);
                    }
                }
            }
        }

        if (best_group_id.empty()) {
            for (const auto &ref_sig : reference.signatures) {
                if (!ref_sig.is_random_or_minified) {
                    continue;
                }
                const auto it_ref_u = reference.class_usage.find(ref_sig.class_name);
                const HtmlUsageProfile *ref_u =
                    (it_ref_u != reference.class_usage.end()) ? &it_ref_u->second : nullptr;
                if (!detail::html_usages_compatible(obs_u, ref_u, max_simhash_hamming)) {
                    continue;
                }
                const float score = (sig.prop_hash == ref_sig.prop_hash)
                                        ? 1.0f
                                        : compute_property_jaccard(
                                              sig.declarations, ref_sig.declarations);
                if (score >= min_prop_jaccard) {
                    const uint64_t hd = detail::usage_hamming_or_zero(obs_u, ref_u);
                    if (score > best_score || (score == best_score && hd < best_hamming)) {
                        best_score = score;
                        best_hamming = hd;
                        best_group_id = "sig_" + common::u64_to_hex(ref_sig.prop_hash);
                    }
                }
            }
        }

        if (!best_group_id.empty()) {
            result.emplace(sig.class_name, std::move(best_group_id));
        }
    }

    return result;
}

std::unordered_map<std::string, std::string> build_group_class_map(
    const CssSignatureStore &store) {
    std::unordered_map<std::string, std::string> result;
    for (const auto &grp : store.groups) {
        if (grp.group_id.empty()) {
            continue;
        }
        for (const auto &member : grp.members) {
            if (!member.empty()) {
                result.emplace(member, grp.group_id);
            }
        }
    }
    return result;
}

void canonicalize_flat_dom_classes(
    FlatDom &dom,
    StringInterner &interner,
    const std::unordered_map<std::string, std::string> &class_map) {
    if (class_map.empty()) {
        return;
    }
    for (uint32_t &cid : dom.class_token_ids) {
        const std::string_view tok = interner.resolve(cid);
        auto it = class_map.find(std::string(tok));
        if (it != class_map.end()) {
            cid = interner.intern("eidos-css:" + it->second);
        }
    }
}

} // namespace eidos::css
