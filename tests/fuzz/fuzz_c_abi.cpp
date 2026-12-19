#include "eidos.h"
#include "fuzz_common.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (data == nullptr || size == 0 || size > eidos::fuzz::kMaxFuzzInputSize) {
        return 0;
    }

    eidos::fuzz::FuzzedInput in(data, size);
    const uint8_t flags = in.consume_byte();
    const std::string_view ctx_json = in.consume_delimited('\0');
    const std::string_view html = in.remaining();

    // Exercise C context lifecycle and JSON loading.
    eidos_context_t *ctx = eidos_context_create();
    if (ctx != nullptr) {
        (void)eidos_context_load_json(ctx, ctx_json.data(), ctx_json.size(), (flags & 0x01u) != 0u);
        char *saved = eidos_context_save_json(ctx);
        eidos_free_string(saved);
        (void)eidos_context_set_float(ctx, "min_slot_entropy", 0.05f);
        (void)eidos_context_set_uint(ctx, "top_k_regions", 1u);
        eidos_context_reset(ctx);
    }

    // Exercise doc parse -> fit_trees -> extract_tree_with_diag_options -> inspect -> distill.
    lq_document_t *doc = eidos_doc_parse_html(html.data(), html.size());
    if (doc != nullptr) {
        eidos_config_t cfg = eidos_default_config();
        cfg.context = (flags & 0x02u) != 0u ? ctx : nullptr;
        cfg.enable_bipartite_slot_matching = (flags & 0x04u) != 0u;
        cfg.enable_multipage_exalg_trinity = (flags & 0x08u) != 0u;
        cfg.enable_iterative_full_page = (flags & 0x10u) != 0u;
        cfg.keep_all_attrs = (flags & 0x20u) != 0u;

        const lq_document_t *docs[1] = {doc};
        eidos_model_t *model = eidos_fit_trees(docs, 1, &cfg);
        if (model != nullptr) {
            eidos_diag_config_t dcfg = eidos_default_diag_config();
            eidos_extract_options_t eopts = eidos_default_extract_options();
            eopts.diag_cfg = &dcfg;
            eopts.normalize_values = (flags & 0x40u) != 0u;
            eopts.enable_bipartite_slot_matching = (flags & 0x04u) != 0u;
            eopts.base_url = "https://example.com/list/";

            char *ext = eidos_extract_tree_with_diag_options(model, doc, &eopts);
            eidos_free_string(ext);

            char *insp = eidos_inspect_tree(model, doc, &eopts);
            eidos_free_string(insp);

            eidos_free_model(model);
        }

        eidos_distill_config_t dist_cfg = eidos_default_distill_config();
        dist_cfg.context = (flags & 0x02u) != 0u ? ctx : nullptr;
        dist_cfg.max_output_bytes = 8u * 1024u;
        char *dist = eidos_distill_tree(doc, &dist_cfg);
        eidos_free_string(dist);

        eidos_doc_free(doc);
    }

    if (ctx != nullptr) {
        eidos_context_free(ctx);
    }
    return 0;
}
