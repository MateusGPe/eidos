#include "eidos_css.h"
#include "eidos_css.hpp"

#include "css_parser.hpp"
#include "eidos.h"
#include "eidos_lxq.hpp"
#include "fingerprint.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"

#include <jsoncons/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace eidos::css {

namespace {

constexpr std::array<std::string_view, 24> kCommonShortSemanticTokens{
    "row", "col", "btn", "nav", "box", "img", "hdr", "ftr",
    "tag", "tab", "bar", "top", "sub", "cta", "ico", "svg",
    "msg", "err", "ok", "id", "ui", "hd", "bd", "ft"
};

bool is_common_short_semantic(std::string_view token) noexcept {
    for (std::string_view s : kCommonShortSemanticTokens) {
        if (token == s) {
            return true;
        }
    }
    return false;
}

std::string hex64(uint64_t v) {
    char buf[17];
    std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(v));
    return std::string(buf, 16);
}

bool read_local_css_file(
    const std::filesystem::path &base_dir,
    std::string_view href,
    std::string &out_css) {
    if (href.empty()) {
        return false;
    }
    // Reject URLs and protocol-relative paths.
    if (href.find("://") != std::string_view::npos || href.starts_with("//")) {
        return false;
    }
    // Strip query/fragment if present (e.g. "style.css?v=123").
    const size_t q = href.find_first_of("?#");
    if (q != std::string_view::npos) {
        href = href.substr(0, q);
    }
    if (href.empty()) {
        return false;
    }

    std::error_code ec;
    const std::filesystem::path rel(href);
    if (rel.is_absolute()) {
        return false;
    }
    const std::filesystem::path canon_base = std::filesystem::weakly_canonical(base_dir, ec);
    if (ec) {
        return false;
    }
    const std::filesystem::path target = std::filesystem::weakly_canonical(canon_base / rel, ec);
    if (ec) {
        return false;
    }
    // Ensure target stays within base_dir.
    auto b_it = canon_base.begin();
    auto t_it = target.begin();
    for (; b_it != canon_base.end(); ++b_it, ++t_it) {
        if (t_it == target.end() || *b_it != *t_it) {
            return false;
        }
    }
    if (!std::filesystem::is_regular_file(target, ec) || ec) {
        return false;
    }

    std::ifstream in(target, std::ios::binary);
    if (!in) {
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    out_css = ss.str();
    return true;
}

struct UsageAccumulator {
    std::unordered_map<std::string, uint32_t> tag_counts;
    std::unordered_map<std::string, uint32_t> parent_tag_counts;
    uint64_t depth_sum = 0;
    uint32_t count = 0;
    std::array<int32_t, 64> bit_votes{};

    void add(std::string_view tag, std::string_view parent_tag, uint16_t depth, uint64_t simhash) {
        ++tag_counts[std::string(tag)];
        if (!parent_tag.empty()) {
            ++parent_tag_counts[std::string(parent_tag)];
        }
        depth_sum += depth;
        ++count;
        for (int b = 0; b < 64; ++b) {
            if (((simhash >> b) & 1ULL) != 0) {
                ++bit_votes[static_cast<size_t>(b)];
            } else {
                --bit_votes[static_cast<size_t>(b)];
            }
        }
    }

    HtmlUsageProfile finalize() const {
        HtmlUsageProfile p;
        p.occurrence_count = count;
        p.avg_depth = (count > 0) ? static_cast<float>(depth_sum) / static_cast<float>(count) : 0.0f;

        p.tag_counts.reserve(tag_counts.size());
        for (const auto &[k, v] : tag_counts) {
            p.tag_counts.emplace_back(k, v);
        }
        std::sort(p.tag_counts.begin(), p.tag_counts.end(), [](const auto &a, const auto &b) {
            if (a.second != b.second) return a.second > b.second;
            return a.first < b.first;
        });

        p.parent_tag_counts.reserve(parent_tag_counts.size());
        for (const auto &[k, v] : parent_tag_counts) {
            p.parent_tag_counts.emplace_back(k, v);
        }
        std::sort(p.parent_tag_counts.begin(), p.parent_tag_counts.end(), [](const auto &a, const auto &b) {
            if (a.second != b.second) return a.second > b.second;
            return a.first < b.first;
        });

        uint64_t centroid = 0;
        for (int b = 0; b < 64; ++b) {
            if (bit_votes[static_cast<size_t>(b)] > 0) {
                centroid |= (1ULL << b);
            }
        }
        p.centroid_simhash = centroid;
        return p;
    }
};

void merge_usage_profiles(HtmlUsageProfile &dst, const HtmlUsageProfile &src) {
    std::unordered_map<std::string, uint32_t> tags;
    for (const auto &[k, v] : dst.tag_counts) tags[k] += v;
    for (const auto &[k, v] : src.tag_counts) tags[k] += v;

    std::unordered_map<std::string, uint32_t> ptags;
    for (const auto &[k, v] : dst.parent_tag_counts) ptags[k] += v;
    for (const auto &[k, v] : src.parent_tag_counts) ptags[k] += v;

    const uint32_t total = dst.occurrence_count + src.occurrence_count;
    if (total > 0) {
        dst.avg_depth = (dst.avg_depth * static_cast<float>(dst.occurrence_count) +
                         src.avg_depth * static_cast<float>(src.occurrence_count)) /
                        static_cast<float>(total);
        // Weighted bit blend for centroid_simhash
        uint64_t blended = 0;
        for (int b = 0; b < 64; ++b) {
            const uint32_t w_dst = ((dst.centroid_simhash >> b) & 1ULL) ? dst.occurrence_count : 0;
            const uint32_t w_src = ((src.centroid_simhash >> b) & 1ULL) ? src.occurrence_count : 0;
            if ((w_dst + w_src) * 2 >= total) {
                blended |= (1ULL << b);
            }
        }
        dst.centroid_simhash = blended;
    }
    dst.occurrence_count = total;

    dst.tag_counts.assign(tags.begin(), tags.end());
    std::sort(dst.tag_counts.begin(), dst.tag_counts.end(), [](const auto &a, const auto &b) {
        if (a.second != b.second) return a.second > b.second;
        return a.first < b.first;
    });

    dst.parent_tag_counts.assign(ptags.begin(), ptags.end());
    std::sort(dst.parent_tag_counts.begin(), dst.parent_tag_counts.end(), [](const auto &a, const auto &b) {
        if (a.second != b.second) return a.second > b.second;
        return a.first < b.first;
    });
}

bool html_usages_compatible(
    const HtmlUsageProfile *a,
    const HtmlUsageProfile *b,
    uint8_t max_simhash_hamming) noexcept {
    if (a == nullptr || b == nullptr || a->occurrence_count == 0 || b->occurrence_count == 0) {
        return true;
    }
    bool tag_overlap = false;
    for (const auto &[ta, _] : a->tag_counts) {
        for (const auto &[tb, __] : b->tag_counts) {
            if (ta == tb) {
                tag_overlap = true;
                break;
            }
        }
        if (tag_overlap) break;
    }
    if (!tag_overlap) {
        return false;
    }
    return eidos::hamming_distance(a->centroid_simhash, b->centroid_simhash) <= max_simhash_hamming;
}

jsoncons::json serialize_declarations(const std::vector<CssDeclaration> &decls) {
    jsoncons::json arr = jsoncons::json::array();
    for (const auto &d : decls) {
        jsoncons::json item;
        item["property"] = d.property;
        item["value"] = d.value;
        if (d.important) {
            item["important"] = true;
        }
        arr.push_back(std::move(item));
    }
    return arr;
}

std::vector<CssDeclaration> deserialize_declarations(const jsoncons::json &arr) {
    std::vector<CssDeclaration> decls;
    if (!arr.is_array()) {
        return decls;
    }
    for (const auto &item : arr.array_range()) {
        if (!item.is_object()) continue;
        CssDeclaration d;
        d.property = item.get_value_or<std::string>("property", "");
        d.value = item.get_value_or<std::string>("value", "");
        d.important = item.get_value_or<bool>("important", false);
        if (!d.property.empty() && !d.value.empty()) {
            decls.push_back(std::move(d));
        }
    }
    detail::canonicalize_declarations(decls);
    return decls;
}

jsoncons::json serialize_usage(const HtmlUsageProfile &u) {
    jsoncons::json obj;
    jsoncons::json tags = jsoncons::json::object();
    for (const auto &[k, v] : u.tag_counts) {
        tags[k] = v;
    }
    jsoncons::json ptags = jsoncons::json::object();
    for (const auto &[k, v] : u.parent_tag_counts) {
        ptags[k] = v;
    }
    obj["tags"] = std::move(tags);
    obj["parent_tags"] = std::move(ptags);
    obj["avg_depth"] = u.avg_depth;
    obj["centroid_simhash"] = hex64(u.centroid_simhash);
    obj["occurrence_count"] = u.occurrence_count;
    return obj;
}

HtmlUsageProfile deserialize_usage(const jsoncons::json &obj) {
    HtmlUsageProfile u;
    if (!obj.is_object()) {
        return u;
    }
    if (obj.contains("tags") && obj["tags"].is_object()) {
        for (const auto &kv : obj["tags"].object_range()) {
            u.tag_counts.emplace_back(std::string(kv.key()), kv.value().as<uint32_t>());
        }
        std::sort(u.tag_counts.begin(), u.tag_counts.end(), [](const auto &a, const auto &b) {
            if (a.second != b.second) return a.second > b.second;
            return a.first < b.first;
        });
    }
    if (obj.contains("parent_tags") && obj["parent_tags"].is_object()) {
        for (const auto &kv : obj["parent_tags"].object_range()) {
            u.parent_tag_counts.emplace_back(std::string(kv.key()), kv.value().as<uint32_t>());
        }
        std::sort(u.parent_tag_counts.begin(), u.parent_tag_counts.end(), [](const auto &a, const auto &b) {
            if (a.second != b.second) return a.second > b.second;
            return a.first < b.first;
        });
    }
    u.avg_depth = obj.get_value_or<float>("avg_depth", 0.0f);
    u.occurrence_count = obj.get_value_or<uint32_t>("occurrence_count", 0);
    const std::string sh = obj.get_value_or<std::string>("centroid_simhash", "0");
    u.centroid_simhash = std::strtoull(sh.c_str(), nullptr, 16);
    return u;
}

} // namespace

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

bool is_random_or_minified_class(
    std::string_view token,
    bool detect_minified,
    bool stylesheet_looks_minified) noexcept {
    if (token.empty()) {
        return false;
    }
    if (eidos::is_hashed_class(token)) {
        return true;
    }
    if (!detect_minified) {
        return false;
    }

    // 1-char class names (e.g. .a, .b, .Z) are almost always minified.
    if (token.size() == 1) {
        return std::isalnum(static_cast<unsigned char>(token[0])) != 0;
    }

    // 2-3 char tokens: check for minified patterns (leading '_', digits, mixed case, or
    // dense minified stylesheet) while sparing common short semantic tokens.
    if (token.size() <= 3) {
        if (is_common_short_semantic(token)) {
            return false;
        }
        bool has_digit = false;
        bool has_upper = false;
        bool has_lower = false;
        for (unsigned char c : token) {
            if (std::isdigit(c) != 0) has_digit = true;
            else if (std::isupper(c) != 0) has_upper = true;
            else if (std::islower(c) != 0) has_lower = true;
        }
        if (token[0] == '_' || has_digit || (has_upper && has_lower)) {
            return true;
        }
        if (stylesheet_looks_minified && token.size() == 2 && has_lower && !has_upper) {
            return true;
        }
    }

    return false;
}

CssSignatureStore analyze_css_and_html(
    const std::vector<std::string_view> &css_buffers,
    const std::vector<std::string_view> &html_docs,
    const CssSignatureStore *reference_store,
    const CssAnalyzeConfig &cfg) {
    CssSignatureStore store;
    std::unordered_map<std::string, std::vector<CssDeclaration>> class_decls;

    for (std::string_view css : css_buffers) {
        (void)detail::parse_stylesheet_classes(css, class_decls);
    }

    StringInterner interner;
    std::unordered_map<std::string, UsageAccumulator> usage_acc;
    std::unordered_set<std::string> resolved_hrefs;

    for (std::string_view html : html_docs) {
        if (html.empty()) continue;
        lq_document_t *raw_doc = eidos_doc_parse_html(html.data(), html.size());
        if (raw_doc == nullptr) continue;

        std::vector<std::string> style_blocks;
        std::vector<std::string> hrefs;
        std::vector<detail::InlineStyleNode> inline_nodes;
        if (raw_doc->doc != nullptr) {
            detail::extract_doc_css_sources(
                *raw_doc->doc, cfg.include_inline_styles, style_blocks, hrefs, inline_nodes);
        }

        FlatDom dom;
        const bool ok = (raw_doc->doc != nullptr) && ingest_document(*raw_doc->doc, interner, dom);
        eidos_doc_free(raw_doc);
        if (!ok) continue;

        compute_merkle_hashes(dom);
        // Temporarily mask random/minified class tokens as hashed so compute_simhashes
        // produces a structural SimHash invariant to both CSS-in-JS and minified names.
        auto saved_class_ids = dom.class_token_ids;
        const uint32_t masked_id = interner.intern("css-000000");
        for (uint32_t &cid : dom.class_token_ids) {
            if (is_random_or_minified_class(interner.resolve(cid), cfg.detect_minified, true)) {
                cid = masked_id;
            }
        }
        compute_simhashes(dom, interner, /*ignore_hashed_classes=*/true);
        dom.class_token_ids = std::move(saved_class_ids);

        for (const auto &css_block : style_blocks) {
            (void)detail::parse_stylesheet_classes(css_block, class_decls);
        }
        if (cfg.resolve_local_links && !cfg.base_dir.empty()) {
            const std::filesystem::path base(cfg.base_dir);
            for (const auto &href : hrefs) {
                if (!resolved_hrefs.insert(href).second) continue;
                std::string local_css;
                if (read_local_css_file(base, href, local_css)) {
                    (void)detail::parse_stylesheet_classes(local_css, class_decls);
                }
            }
        }

        // Collect HTML usage profiles for class tokens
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

        // Parse inline style="..." signatures collected from raw_doc->doc
        for (size_t idx = 0; idx < inline_nodes.size(); ++idx) {
            const auto &in = inline_nodes[idx];
            std::vector<CssDeclaration> inline_decls;
            if (detail::parse_inline_declarations(in.style_attr, inline_decls) &&
                !inline_decls.empty()) {
                CssClassSignature sig;
                sig.class_name = "inline@" + in.tag + "#" + std::to_string(store.inline_signatures.size());
                sig.declarations = std::move(inline_decls);
                sig.prop_hash = compute_property_signature_hash(sig.declarations);
                sig.is_random_or_minified = true;
                sig.token_kind = "inline";
                usage_acc[sig.class_name].add(in.tag, in.parent_tag, in.depth, 0);
                store.inline_signatures.push_back(std::move(sig));
            }
        }
    }

    for (auto &[cls, acc] : usage_acc) {
        store.class_usage.emplace(cls, acc.finalize());
    }

    // Estimate whether stylesheet looks minified (>= 30% short <=3 char tokens or >= 4 short tokens)
    size_t short_count = 0;
    for (const auto &[cls, _] : class_decls) {
        if (cls.size() <= 3 && !is_common_short_semantic(cls)) {
            ++short_count;
        }
    }
    const bool looks_minified =
        !class_decls.empty() &&
        (short_count >= 4 || short_count * 10 >= class_decls.size() * 3);

    // Build canonical signatures sorted by class_name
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
        if (eidos::is_hashed_class(cls)) {
            sig.is_random_or_minified = true;
            sig.token_kind = "hashed";
        } else if (is_random_or_minified_class(cls, cfg.detect_minified, looks_minified)) {
            sig.is_random_or_minified = true;
            sig.token_kind = "minified";
        } else {
            sig.is_random_or_minified = false;
            sig.token_kind = "semantic";
        }
        store.signatures.push_back(std::move(sig));
    }

    // Group candidate random/minified classes by CSS property signature + HTML similar use.
    std::vector<const CssClassSignature *> candidates;
    for (const auto &sig : store.signatures) {
        if (sig.is_random_or_minified) {
            candidates.push_back(&sig);
        }
    }

    const size_t n = candidates.size();
    std::vector<uint8_t> visited(n, 0);
    for (size_t i = 0; i < n; ++i) {
        if (visited[i]) continue;
        visited[i] = 1;

        std::vector<size_t> cluster{i};
        std::vector<size_t> queue{i};
        while (!queue.empty()) {
            const size_t cur = queue.back();
            queue.pop_back();
            const CssClassSignature *sa = candidates[cur];
            const auto it_ua = store.class_usage.find(sa->class_name);
            const HtmlUsageProfile *ua = (it_ua != store.class_usage.end()) ? &it_ua->second : nullptr;

            for (size_t j = 0; j < n; ++j) {
                if (visited[j]) continue;
                const CssClassSignature *sb = candidates[j];
                const bool prop_match =
                    (sa->prop_hash == sb->prop_hash) ||
                    (compute_property_jaccard(sa->declarations, sb->declarations) >= cfg.min_prop_jaccard);
                if (!prop_match) continue;

                const auto it_ub = store.class_usage.find(sb->class_name);
                const HtmlUsageProfile *ub = (it_ub != store.class_usage.end()) ? &it_ub->second : nullptr;
                if (!html_usages_compatible(ua, ub, cfg.max_simhash_hamming)) {
                    continue;
                }

                visited[j] = 1;
                cluster.push_back(j);
                queue.push_back(j);
            }
        }

        CssClassGroup grp;
        grp.prop_hash = candidates[i]->prop_hash;
        grp.representative_declarations = candidates[i]->declarations;
        for (size_t idx : cluster) {
            const auto *s = candidates[idx];
            grp.members.push_back(s->class_name);
            const auto it_u = store.class_usage.find(s->class_name);
            if (it_u != store.class_usage.end()) {
                merge_usage_profiles(grp.usage, it_u->second);
            }
        }
        std::sort(grp.members.begin(), grp.members.end());

        std::string primary_tag = grp.usage.tag_counts.empty()
                                      ? "any"
                                      : grp.usage.tag_counts.front().first;
        grp.group_id = "grp_" + hex64(grp.prop_hash) + "_" + primary_tag;
        store.groups.push_back(std::move(grp));
    }

    // If a reference_store was provided, align group_ids to matching reference groups where possible.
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

std::unordered_map<std::string, std::string> match_classes_to_groups(
    const CssSignatureStore &observed,
    const CssSignatureStore &reference,
    float min_prop_jaccard,
    uint8_t max_simhash_hamming) {
    std::unordered_map<std::string, std::string> result;

    for (const auto &sig : observed.signatures) {
        const auto it_obs_u = observed.class_usage.find(sig.class_name);
        const HtmlUsageProfile *obs_u =
            (it_obs_u != observed.class_usage.end()) ? &it_obs_u->second : nullptr;

        float best_score = -1.0f;
        std::string best_group_id;

        for (const auto &ref_grp : reference.groups) {
            if (!html_usages_compatible(obs_u, &ref_grp.usage, max_simhash_hamming)) {
                continue;
            }
            const float score = (sig.prop_hash == ref_grp.prop_hash)
                                    ? 1.0f
                                    : compute_property_jaccard(
                                          sig.declarations, ref_grp.representative_declarations);
            if (score >= min_prop_jaccard && score > best_score) {
                best_score = score;
                best_group_id = ref_grp.group_id;
            }
        }

        // Fallback: match against individual reference signatures if no group matched.
        if (best_group_id.empty()) {
            for (const auto &ref_sig : reference.signatures) {
                const auto it_ref_u = reference.class_usage.find(ref_sig.class_name);
                const HtmlUsageProfile *ref_u =
                    (it_ref_u != reference.class_usage.end()) ? &it_ref_u->second : nullptr;
                if (!html_usages_compatible(obs_u, ref_u, max_simhash_hamming)) {
                    continue;
                }
                const float score = (sig.prop_hash == ref_sig.prop_hash)
                                        ? 1.0f
                                        : compute_property_jaccard(
                                              sig.declarations, ref_sig.declarations);
                if (score >= min_prop_jaccard && score > best_score) {
                    best_score = score;
                    best_group_id = "sig_" + hex64(ref_sig.prop_hash);
                }
            }
        }

        if (!best_group_id.empty()) {
            result.emplace(sig.class_name, std::move(best_group_id));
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

std::string export_signatures_json(const CssSignatureStore &store) {
    jsoncons::json root;
    root["schema_version"] = store.schema_version;

    jsoncons::json sigs = jsoncons::json::array();
    for (const auto &s : store.signatures) {
        jsoncons::json obj;
        obj["class_name"] = s.class_name;
        obj["prop_hash"] = hex64(s.prop_hash);
        obj["is_random_or_minified"] = s.is_random_or_minified;
        obj["token_kind"] = s.token_kind;
        obj["declarations"] = serialize_declarations(s.declarations);
        auto it_u = store.class_usage.find(s.class_name);
        if (it_u != store.class_usage.end()) {
            obj["html_usage"] = serialize_usage(it_u->second);
        }
        sigs.push_back(std::move(obj));
    }
    root["signatures"] = std::move(sigs);

    jsoncons::json groups = jsoncons::json::array();
    for (const auto &g : store.groups) {
        jsoncons::json obj;
        obj["group_id"] = g.group_id;
        obj["prop_hash"] = hex64(g.prop_hash);
        obj["members"] = g.members;
        obj["representative_declarations"] = serialize_declarations(g.representative_declarations);
        obj["html_usage"] = serialize_usage(g.usage);
        groups.push_back(std::move(obj));
    }
    root["groups"] = std::move(groups);

    if (!store.inline_signatures.empty()) {
        jsoncons::json inlines = jsoncons::json::array();
        for (const auto &s : store.inline_signatures) {
            jsoncons::json obj;
            obj["node_label"] = s.class_name;
            obj["prop_hash"] = hex64(s.prop_hash);
            obj["declarations"] = serialize_declarations(s.declarations);
            auto it_u = store.class_usage.find(s.class_name);
            if (it_u != store.class_usage.end()) {
                obj["html_usage"] = serialize_usage(it_u->second);
            }
            inlines.push_back(std::move(obj));
        }
        root["inline_signatures"] = std::move(inlines);
    }

    std::string out;
    root.dump_pretty(out);
    out.push_back('\n');
    return out;
}

bool import_signatures_json(
    std::string_view json_text,
    CssSignatureStore &out,
    std::string *error) {
    out = CssSignatureStore{};
    try {
        jsoncons::json root = jsoncons::json::parse(json_text);
        if (!root.is_object()) {
            if (error) *error = "Expected JSON object";
            return false;
        }
        const int ver = root.get_value_or<int>("schema_version", 0);
        if (ver != 1) {
            if (error) *error = "Unsupported schema_version (expected 1)";
            return false;
        }
        out.schema_version = ver;

        if (root.contains("signatures") && root["signatures"].is_array()) {
            for (const auto &item : root["signatures"].array_range()) {
                if (!item.is_object()) continue;
                CssClassSignature s;
                s.class_name = item.get_value_or<std::string>("class_name", "");
                if (s.class_name.empty()) continue;
                s.declarations = deserialize_declarations(item.get_value_or<jsoncons::json>(
                    "declarations", jsoncons::json::array()));
                const std::string ph = item.get_value_or<std::string>("prop_hash", "");
                s.prop_hash = ph.empty()
                                  ? compute_property_signature_hash(s.declarations)
                                  : std::strtoull(ph.c_str(), nullptr, 16);
                s.is_random_or_minified = item.get_value_or<bool>("is_random_or_minified", false);
                s.token_kind = item.get_value_or<std::string>("token_kind", "semantic");
                if (item.contains("html_usage")) {
                    out.class_usage[s.class_name] = deserialize_usage(item["html_usage"]);
                }
                out.signatures.push_back(std::move(s));
            }
        }

        if (root.contains("groups") && root["groups"].is_array()) {
            for (const auto &item : root["groups"].array_range()) {
                if (!item.is_object()) continue;
                CssClassGroup g;
                g.group_id = item.get_value_or<std::string>("group_id", "");
                if (g.group_id.empty()) continue;
                g.representative_declarations = deserialize_declarations(
                    item.get_value_or<jsoncons::json>(
                        "representative_declarations", jsoncons::json::array()));
                const std::string ph = item.get_value_or<std::string>("prop_hash", "");
                g.prop_hash = ph.empty()
                                  ? compute_property_signature_hash(g.representative_declarations)
                                  : std::strtoull(ph.c_str(), nullptr, 16);
                if (item.contains("members") && item["members"].is_array()) {
                    for (const auto &m : item["members"].array_range()) {
                        if (m.is_string()) {
                            g.members.push_back(m.as<std::string>());
                        }
                    }
                }
                if (item.contains("html_usage")) {
                    g.usage = deserialize_usage(item["html_usage"]);
                }
                out.groups.push_back(std::move(g));
            }
        }

        if (root.contains("inline_signatures") && root["inline_signatures"].is_array()) {
            for (const auto &item : root["inline_signatures"].array_range()) {
                if (!item.is_object()) continue;
                CssClassSignature s;
                s.class_name = item.get_value_or<std::string>("node_label", "");
                s.declarations = deserialize_declarations(item.get_value_or<jsoncons::json>(
                    "declarations", jsoncons::json::array()));
                const std::string ph = item.get_value_or<std::string>("prop_hash", "");
                s.prop_hash = ph.empty()
                                  ? compute_property_signature_hash(s.declarations)
                                  : std::strtoull(ph.c_str(), nullptr, 16);
                s.is_random_or_minified = true;
                s.token_kind = "inline";
                if (item.contains("html_usage") && !s.class_name.empty()) {
                    out.class_usage[s.class_name] = deserialize_usage(item["html_usage"]);
                }
                out.inline_signatures.push_back(std::move(s));
            }
        }

        return true;
    } catch (const std::exception &ex) {
        if (error) *error = ex.what();
        return false;
    }
}

} // namespace eidos::css

// ── C11 ABI ──────────────────────────────────────────────────────────────────

struct eidos_css_store {
    eidos::css::CssSignatureStore impl;
};

namespace {
char *dup_cstr(const std::string &s) {
    char *p = static_cast<char *>(std::malloc(s.size() + 1));
    if (p != nullptr) {
        std::memcpy(p, s.data(), s.size());
        p[s.size()] = '\0';
    }
    return p;
}
} // namespace

extern "C" {

eidos_css_config_t eidos_css_default_config(void) {
    eidos_css_config_t cfg{};
    cfg.min_prop_jaccard = 0.75f;
    cfg.max_simhash_hamming = 14;
    cfg.include_inline_styles = true;
    cfg.resolve_local_links = false;
    cfg.base_dir = nullptr;
    cfg.detect_minified = true;
    return cfg;
}

eidos_css_store_t *eidos_css_analyze(
    const char **css_buffers,
    const size_t *css_lens,
    size_t css_count,
    const char **html_docs,
    const size_t *html_lens,
    size_t html_count,
    const eidos_css_store_t *reference_store,
    const eidos_css_config_t *cfg) {
    std::vector<std::string_view> css_views;
    css_views.reserve(css_count);
    for (size_t i = 0; i < css_count; ++i) {
        if (css_buffers && css_buffers[i]) {
            const size_t len = (css_lens != nullptr) ? css_lens[i] : std::strlen(css_buffers[i]);
            css_views.emplace_back(css_buffers[i], len);
        }
    }

    std::vector<std::string_view> html_views;
    html_views.reserve(html_count);
    for (size_t i = 0; i < html_count; ++i) {
        if (html_docs && html_docs[i]) {
            const size_t len = (html_lens != nullptr) ? html_lens[i] : std::strlen(html_docs[i]);
            html_views.emplace_back(html_docs[i], len);
        }
    }

    eidos::css::CssAnalyzeConfig cpp_cfg;
    if (cfg != nullptr) {
        cpp_cfg.min_prop_jaccard = cfg->min_prop_jaccard;
        cpp_cfg.max_simhash_hamming = cfg->max_simhash_hamming;
        cpp_cfg.include_inline_styles = cfg->include_inline_styles;
        cpp_cfg.resolve_local_links = cfg->resolve_local_links;
        if (cfg->base_dir != nullptr) {
            cpp_cfg.base_dir = cfg->base_dir;
        }
        cpp_cfg.detect_minified = cfg->detect_minified;
    }

    auto *out = new eidos_css_store();
    out->impl = eidos::css::analyze_css_and_html(
        css_views,
        html_views,
        reference_store ? &reference_store->impl : nullptr,
        cpp_cfg);
    return out;
}

char *eidos_css_export_json(const eidos_css_store_t *store) {
    if (store == nullptr) return nullptr;
    return dup_cstr(eidos::css::export_signatures_json(store->impl));
}

eidos_css_store_t *eidos_css_import_json(const char *json, size_t len) {
    if (json == nullptr) return nullptr;
    const size_t actual_len = (len > 0) ? len : std::strlen(json);
    auto *out = new eidos_css_store();
    if (!eidos::css::import_signatures_json(std::string_view(json, actual_len), out->impl)) {
        delete out;
        return nullptr;
    }
    return out;
}

char *eidos_css_match_json(
    const eidos_css_store_t *observed,
    const eidos_css_store_t *reference,
    float min_prop_jaccard,
    uint8_t max_simhash_hamming) {
    if (observed == nullptr || reference == nullptr) return nullptr;
    const auto matched = eidos::css::match_classes_to_groups(
        observed->impl, reference->impl, min_prop_jaccard, max_simhash_hamming);
    jsoncons::json obj = jsoncons::json::object();
    for (const auto &[k, v] : matched) {
        obj[k] = v;
    }
    std::string out;
    obj.dump_pretty(out);
    out.push_back('\n');
    return dup_cstr(out);
}

void eidos_css_free_string(char *s) {
    std::free(s);
}

void eidos_css_store_free(eidos_css_store_t *store) {
    delete store;
}

} // extern "C"
