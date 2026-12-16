#include "eidos.h"
#include "eidos_lxq.hpp"
#include "api/api_helpers.hpp"
#include "common/c_str_utils.hpp"
#include "distiller.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"

#include <string_view>

namespace {

eidos::DistillConfig to_cpp_distill_cfg(const eidos_distill_config_t *cfg) noexcept {
    const eidos_distill_config_t eff = (cfg != nullptr) ? *cfg : eidos_default_distill_config();
    eidos::DistillConfig out;
    out.top_k_containers = eff.top_k_containers;
    out.max_instances_per_container = eff.max_instances_per_container;
    out.max_text_chars = eff.max_text_chars;
    out.max_output_bytes = eff.max_output_bytes;
    out.ignore_hashed_classes = eff.ignore_hashed_classes;
    out.enable_cetd_boilerplate_removal = eff.enable_cetd_boilerplate_removal;
    if (eff.format == EIDOS_DISTILL_JSON) {
        out.format = eidos::DistillFormat::JSON;
    } else if (eff.format == EIDOS_DISTILL_OVERLAY_HTML) {
        out.format = eidos::DistillFormat::OVERLAY_HTML;
    } else {
        out.format = eidos::DistillFormat::HTML;
    }
    return out;
}

} // namespace

extern "C" {

eidos_distill_config_t eidos_default_distill_config(void) {
    eidos_distill_config_t cfg{};
    cfg.top_k_containers = 3;
    cfg.max_instances_per_container = 2;
    cfg.max_text_chars = 120;
    cfg.max_output_bytes = 16384;
    cfg.ignore_hashed_classes = true;
    cfg.format = EIDOS_DISTILL_HTML;
    cfg.context = nullptr;
    cfg.enable_css_canonicalization = false;
    cfg.css_buffers = nullptr;
    cfg.css_lens = nullptr;
    cfg.css_buffers_count = 0;
    cfg.css_store = nullptr;
    cfg.css_config = nullptr;
    cfg.enable_cetd_boilerplate_removal = false;
    return cfg;
}

namespace {

char *distill_doc_impl(const Document &doc, const eidos_distill_config_t *cfg) {
    const eidos_distill_config_t eff = (cfg != nullptr) ? *cfg : eidos_default_distill_config();
    auto &scratch = eidos::api::thread_extract_scratch();
    if (!eidos::ingest_document(doc, scratch.interner, scratch.flat, scratch.ingest)) {
        return nullptr;
    }
#ifdef EIDOS_HAS_CSS_SIGNATURES
    const bool use_css = eff.enable_css_canonicalization ||
                         (eff.css_buffers_count > 0 && eff.css_buffers != nullptr) ||
                         (eff.css_store != nullptr);
    if (use_css) {
        const eidos::css::CssSignatureStore *ref_store =
            (eff.css_store != nullptr) ? &eff.css_store->impl : nullptr;
        const eidos::css::CssAnalyzeConfig css_cfg = eidos::api::to_cpp_css_cfg(eff.css_config);
        eidos::api::canonicalize_single_dom(
            eff.css_buffers, eff.css_lens, eff.css_buffers_count,
            ref_store, css_cfg, doc, scratch.flat, scratch.interner);
    }
#endif
    return eidos::common::dup_cstr(
        eidos::distill_dom(scratch.flat, scratch.interner, to_cpp_distill_cfg(&eff)));
}

} // namespace

char *eidos_distill_html(const char *html, size_t len, const eidos_distill_config_t *cfg) {
    if (html == nullptr || len == 0) {
        return nullptr;
    }
    try {
        const std::string_view sv(html, len);
        if (eidos::common::is_ascii_blank(sv)) {
            return nullptr;
        }
        Document doc;
        if (!doc.parseMemory(sv) || !doc.isValid()) {
            return nullptr;
        }
        return distill_doc_impl(doc, cfg);
    } catch (...) {
        return nullptr;
    }
}

char *eidos_distill_tree(const lq_document_t *doc, const eidos_distill_config_t *cfg) {
    if (doc == nullptr || doc->doc == nullptr || !doc->doc->isValid()) {
        return nullptr;
    }
    try {
        return distill_doc_impl(*doc->doc, cfg);
    } catch (...) {
        return nullptr;
    }
}

} // extern "C"
