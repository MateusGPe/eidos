#include "eidos.h"
#include "fuzz_common.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr size_t kHeaderBytes = 3u;
constexpr size_t kMaxParts = 4u; // [ctx_json]\0[html1]\0[html2]\0[optional_css_or_seed]

constexpr std::array<std::string_view, 12> kCtxJsonTokens = {
    R"({"toolkits":["tailwind"]})",
    R"({"languages":["en","pt"]})",
    R"({"currency_prefixes":["$","R$","€"]})",
    R"({"locale":"pt-BR","decimal_separator":",","thousands_separator":"."})",
    R"({"type_inference_min_ratio":0.6})",
    R"({"css_obfuscation_threshold":0.5})",
    R"({"css_min_hash_length":6})",
    R"({"css_max_utility_length":12})",
    R"({"tag_slot_names":{"h2":"title"}})",
    R"({"type_pattern_regexes":{"price":["\\$[0-9]+"]}})",
    R"({"default_phone_country":"BR"})",
    R"({})",
};

constexpr std::array<std::string_view, 10> kHtmlTokens = {
    "<div class=\"item\"><h2>A</h2><span class=\"price\">$10</span></div>",
    "<ul><li>X</li><li>Y</li><li>Z</li></ul>",
    "<dl><dt>K</dt><dd>V</dd></dl>",
    "<table><tr><td>1</td><td>2</td></tr></table>",
    "<style>.item{display:flex}.price{color:red}</style>",
    "<head><meta property=\"og:title\" content=\"T\"></head>",
    "<div><div><div>nested</div></div></div>",
    "<p>broken",
    "$10",
    "R$ 99,90",
};

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (data == nullptr || size <= kHeaderBytes || size > eidos::fuzz::kMaxFuzzInputSize) {
        return 0;
    }

    const uint8_t flags = data[0];
    const uint8_t edge_sel = data[1];
    const uint8_t mode_byte = data[2];

    std::string_view cursor(reinterpret_cast<const char *>(data + kHeaderBytes), size - kHeaderBytes);
    const std::string_view ctx_json = eidos::fuzz::consume_delimited(cursor, '\0');

    std::vector<std::string_view> html_parts;
    while (!cursor.empty() && html_parts.size() < 3u) {
        std::string_view p = eidos::fuzz::consume_delimited(cursor, '\0');
        if (!p.empty()) {
            html_parts.push_back(p);
        }
    }

    // Exercise C context lifecycle, JSON loading, and boundary scalar setters.
    eidos_context_t *ctx = eidos_context_create();
    if (ctx != nullptr) {
        (void)eidos_context_load_json(ctx, ctx_json.data(), ctx_json.size(), (flags & 0x01u) != 0u);
        char *saved = eidos_context_save_json(ctx);
        eidos_free_string(saved);
        (void)eidos_context_set_float(ctx, "type_inference_min_ratio", eidos::fuzz::pick_boundary_float(edge_sel, 0.55f));
        (void)eidos_context_set_uint(ctx, "css_min_hash_length", eidos::fuzz::pick_boundary_u32(edge_sel, 6u));
        (void)eidos_context_set_float(ctx, "nonexistent_key", 1.0f);
        (void)eidos_context_add_list_item(ctx, "currency_prefixes", "$");
        (void)eidos_context_set_map_entry(ctx, "tag_slot_names", "h2", "heading");
        if ((flags & 0x80u) != 0u) {
            eidos_context_reset(ctx);
        }
    }

    // Exercise NULL / empty C ABI error paths safely.
    if ((edge_sel & 0x10u) != 0u) {
        (void)eidos_fit_trees(nullptr, 0, nullptr);
        (void)eidos_doc_parse_html(nullptr, 0);
        (void)eidos_extract_tree_with_diag_options(nullptr, nullptr, nullptr);
        (void)eidos_inspect_tree(nullptr, nullptr, nullptr);
        (void)eidos_distill_tree(nullptr, nullptr);
    }

    // Parse 1..2 HTML documents into lq_document_t trees.
    std::vector<lq_document_t *> owned_docs;
    std::vector<const lq_document_t *> doc_ptrs;
    std::vector<const char *> css_bufs;
    std::vector<size_t> css_lens;
    std::string css_storage;

    if ((edge_sel & 0x04u) != 0u && html_parts.size() >= 2u) {
        css_storage.assign(html_parts.back());
        css_bufs.push_back(css_storage.data());
        css_lens.push_back(css_storage.size());
        html_parts.pop_back();
    }

    for (std::string_view h : html_parts) {
        lq_document_t *doc = eidos_doc_parse_html(h.data(), h.size());
        if (doc != nullptr) {
            owned_docs.push_back(doc);
            doc_ptrs.push_back(doc);
        }
    }

    if (!doc_ptrs.empty()) {
        eidos_config_t cfg = eidos_default_config();
        cfg.context = (flags & 0x02u) != 0u ? ctx : nullptr;
        cfg.fit_mode = static_cast<eidos_fit_mode_t>(mode_byte % 4u);
        cfg.enable_bipartite_slot_matching = (flags & 0x04u) != 0u;
        cfg.enable_multipage_exalg_trinity = (flags & 0x08u) != 0u;
        cfg.enable_iterative_full_page = (flags & 0x10u) != 0u;
        cfg.keep_all_attrs = (flags & 0x20u) != 0u;
        cfg.enable_cetd_boilerplate_removal = (mode_byte & 0x20u) != 0u;
        cfg.enable_robust_locators = (mode_byte & 0x40u) != 0u;
        cfg.similarity_threshold = eidos::fuzz::pick_boundary_float(edge_sel, 0.65f);
        cfg.simhash_max_hamming = eidos::fuzz::pick_boundary_hamming(static_cast<uint8_t>(edge_sel >> 2));
        cfg.top_k_regions = 1u + (mode_byte % 3u);
        if (!css_bufs.empty()) {
            cfg.enable_css_canonicalization = true;
            cfg.css_buffers = css_bufs.data();
            cfg.css_lens = css_lens.data();
            cfg.css_buffers_count = css_bufs.size();
        }

        eidos_model_t *model = eidos_fit_trees(doc_ptrs.data(), doc_ptrs.size(), &cfg);
        if (model != nullptr) {
            eidos_diag_config_t dcfg = eidos_default_diag_config();
            dcfg.min_required_fill_rate = eidos::fuzz::pick_boundary_float(static_cast<uint8_t>(edge_sel >> 1), 0.90f);
            dcfg.max_cardinality_drop_ratio = eidos::fuzz::pick_boundary_float(static_cast<uint8_t>(edge_sel >> 3), 0.0f);

            eidos_extract_options_t eopts = eidos_default_extract_options();
            eopts.diag_cfg = &dcfg;
            eopts.normalize_values = (flags & 0x40u) != 0u;
            eopts.enable_bipartite_slot_matching = (flags & 0x04u) != 0u;
            eopts.base_url = "https://example.com/list/";
            if (!css_bufs.empty()) {
                eopts.css_buffers = css_bufs.data();
                eopts.css_lens = css_lens.data();
                eopts.css_buffers_count = css_bufs.size();
            }

            char *ext = eidos_extract_tree_with_diag_options(model, doc_ptrs[0], &eopts);
            eidos_free_string(ext);

            char *insp = eidos_inspect_tree(model, doc_ptrs[0], &eopts);
            eidos_free_string(insp);

            eidos_free_model(model);
        }

        eidos_distill_config_t dist_cfg = eidos_default_distill_config();
        dist_cfg.context = (flags & 0x02u) != 0u ? ctx : nullptr;
        dist_cfg.format = static_cast<eidos_distill_format_t>(mode_byte % 3u);
        dist_cfg.max_output_bytes = 8u * 1024u;
        char *dist = eidos_distill_tree(doc_ptrs[0], &dist_cfg);
        eidos_free_string(dist);
    }

    for (lq_document_t *d : owned_docs) {
        eidos_doc_free(d);
    }
    if (ctx != nullptr) {
        eidos_context_free(ctx);
    }
    return 0;
}

#if defined(EIDOS_FUZZ_LIBFUZZER)
extern "C" size_t LLVMFuzzerCustomMutator(
    uint8_t *data,
    size_t size,
    size_t max_size,
    unsigned int seed) {
    return eidos::fuzz::custom_mutate_delimited(
        data, size, max_size, seed,
        kHeaderBytes, '\0', kMaxParts,
        kCtxJsonTokens, kHtmlTokens);
}

extern "C" size_t LLVMFuzzerCustomCrossOver(
    const uint8_t *data1,
    size_t size1,
    const uint8_t *data2,
    size_t size2,
    uint8_t *out,
    size_t max_out_size,
    unsigned int seed) {
    return eidos::fuzz::custom_crossover_delimited(
        data1, size1, data2, size2, out, max_out_size, seed,
        kHeaderBytes, '\0', kMaxParts);
}
#endif
