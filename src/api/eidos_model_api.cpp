#include "eidos.h"
#include "eidos_lxq.hpp"
#include "api/api_helpers.hpp"
#include "api/fit_orchestrator.hpp"
#include "common/c_str_utils.hpp"
#include "evaluator.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"
#include "model.hpp"
#include "rule_compiler.hpp"
#include "eval/inspector.hpp"
#include "rules/schema_exporter.hpp"
#include "rules/selector_exporter.hpp"
#include "template_emitter.hpp"

#include <cstring>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace {

using eidos::common::dup_cstr;
using eidos::common::is_ascii_blank;

eidos::DiagConfig to_cpp_diag_cfg(const eidos_diag_config_t *diag_cfg) noexcept {
    const eidos_diag_config_t eff = (diag_cfg != nullptr) ? *diag_cfg : eidos_default_diag_config();
    eidos::DiagConfig out;
    out.min_required_fill_rate = eff.min_required_fill_rate;
    out.min_type_conformance = eff.min_type_conformance;
    out.max_simhash_hamming = eff.max_simhash_hamming;
    out.min_record_count = eff.min_record_count;
    out.max_cardinality_drop_ratio = eff.max_cardinality_drop_ratio;
    return out;
}

} // namespace

extern "C" {

eidos_config_t eidos_default_config(void) {
    eidos_config_t cfg{};
    cfg.similarity_threshold = 0.65f;
    cfg.simhash_max_hamming = 12;
    cfg.ignore_hashed_classes = true;
    cfg.min_slot_entropy = 0.05f;
    cfg.wanted_seeds = nullptr;
    cfg.wanted_seeds_count = 0;
    cfg.labeled_seeds = nullptr;
    cfg.labeled_seeds_count = 0;
    cfg.enable_wrapper_contraction = true;
    cfg.enable_dbscan_clustering = true;
    cfg.enable_token_lcs = true;
    cfg.enable_partial_tree_alignment = true;
    cfg.enable_minhash_lsh = true;
    cfg.enable_weighted_stm = true;
    cfg.enable_landmark_anchoring = true;
    cfg.enable_context_propagation = true;
    cfg.fit_mode = EIDOS_FIT_MODE_AUTO;
    cfg.top_k_regions = 1;
    cfg.keep_all_attrs = false;
    cfg.context = nullptr;
    cfg.enable_css_canonicalization = false;
    cfg.css_buffers = nullptr;
    cfg.css_lens = nullptr;
    cfg.css_buffers_count = 0;
    cfg.css_store = nullptr;
    cfg.css_config = nullptr;
    cfg.enable_iterative_full_page = false;
    cfg.deduplicate_text_mirror_attrs = true;
    cfg.enable_apted_alignment = false;
    cfg.enable_disjunctive_schemas = false;
    cfg.enable_unordered_sibling_alignment = false;
    cfg.apted_max_nodes = 512;
    cfg.enable_robust_locators = false;
    cfg.enable_bipartite_slot_matching = false;
    cfg.enable_sais_suffix_array = false;
    cfg.enable_hdbscan_clustering = false;
    cfg.enable_multipage_exalg_trinity = false;
    cfg.enable_cetd_boilerplate_removal = false;
    return cfg;
}

namespace {

bool should_canonicalize_css(const eidos_config_t &cfg) noexcept {
    return cfg.enable_css_canonicalization ||
           (cfg.css_buffers_count > 0 && cfg.css_buffers != nullptr) ||
           (cfg.css_store != nullptr);
}

#ifdef EIDOS_HAS_CSS_SIGNATURES
void prepare_fit_css(
    const eidos_config_t &cfg,
    std::span<const Document *const> docs,
    std::span<eidos::FlatDom> doms,
    eidos::StringInterner &interner,
    eidos::css::CssAnalyzeConfig &out_cfg,
    eidos::css::CssSignatureStore &out_store) {
    eidos::api::canonicalize_fit_doms(
        cfg.css_buffers, cfg.css_lens, cfg.css_buffers_count,
        cfg.css_store, cfg.css_config, docs, doms, interner, out_cfg, out_store);
    if (cfg.css_store != nullptr && !cfg.css_store->impl.groups.empty()) {
        out_store = cfg.css_store->impl;
    }
}

void maybe_canonicalize_extract(
    const eidos::CompiledModel &model,
    const eidos_extract_options_t *opts,
    const Document &doc,
    eidos::FlatDom &flat,
    eidos::StringInterner &interner) {
    const bool has_opt_css = opts != nullptr &&
                             ((opts->css_buffers_count > 0 && opts->css_buffers != nullptr) ||
                              opts->css_store != nullptr);
    if (!model.enable_css_canonicalization && !has_opt_css) {
        return;
    }
    const eidos::css::CssSignatureStore *ref_store =
        (opts != nullptr && opts->css_store != nullptr)
            ? &opts->css_store->impl
            : (model.enable_css_canonicalization ? &model.css_store : nullptr);
    const eidos::css::CssAnalyzeConfig css_cfg =
        (opts != nullptr && opts->css_config != nullptr)
            ? eidos::api::to_cpp_css_cfg(opts->css_config)
            : model.css_config;
    const char **bufs = (opts != nullptr) ? opts->css_buffers : nullptr;
    const size_t *lens = (opts != nullptr) ? opts->css_lens : nullptr;
    const size_t cnt = (opts != nullptr) ? opts->css_buffers_count : 0;
    eidos::api::canonicalize_single_dom(bufs, lens, cnt, ref_store, css_cfg, doc, flat, interner);
}
#endif

inline void apply_extract_options(
    eidos::eval::EvalWorkspace &ws,
    const eidos_extract_options_t *opts) noexcept {
    ws.enable_bipartite_slot_matching = (opts != nullptr) && opts->enable_bipartite_slot_matching;
#if EIDOS_HAS_VALUE_NORMALIZATION
    ws.normalize_values = (opts != nullptr) && opts->normalize_values;
    ws.base_url = (opts != nullptr && opts->base_url != nullptr)
        ? std::string_view(opts->base_url)
        : std::string_view{};
#else
    (void)opts;
    ws.normalize_values = false;
    ws.base_url = {};
#endif
}

char *extract_doc_json_impl(
    const eidos_model_t *model,
    const Document &doc,
    const eidos_extract_options_t *opts) {
    auto &scratch = eidos::api::thread_extract_scratch();
    if (!eidos::ingest_document(doc, scratch.interner, scratch.flat, scratch.ingest)) {
        return dup_cstr("{\"records\":[]}");
    }
#ifdef EIDOS_HAS_CSS_SIGNATURES
    maybe_canonicalize_extract(*model->compiled, opts, doc, scratch.flat, scratch.interner);
#else
    (void)opts;
#endif
    apply_extract_options(scratch.eval_ws, opts);
    return dup_cstr(eidos::extract_to_json_into(
        *model->compiled, scratch.flat, scratch.interner, scratch.eval_ws));
}

char *extract_doc_diag_impl(
    const eidos_model_t *model,
    const Document &doc,
    const eidos_extract_options_t *opts) {
    const eidos_diag_config_t *diag_cfg = (opts != nullptr) ? opts->diag_cfg : nullptr;
    auto &scratch = eidos::api::thread_extract_scratch();
    if (!eidos::ingest_document(doc, scratch.interner, scratch.flat, scratch.ingest)) {
        return dup_cstr(eidos::build_unhealthy_diag_json(*model->compiled, "ingest_failed"));
    }
#ifdef EIDOS_HAS_CSS_SIGNATURES
    maybe_canonicalize_extract(*model->compiled, opts, doc, scratch.flat, scratch.interner);
#endif
    return dup_cstr(eidos::extract_with_diagnostics_json(
        *model->compiled, scratch.flat, scratch.interner, to_cpp_diag_cfg(diag_cfg)));
}

} // namespace

eidos_model_t *eidos_fit_html(
    const char **html_docs,
    const size_t *html_lens,
    size_t doc_count,
    const eidos_config_t *cfg) {
    if (html_docs == nullptr || html_lens == nullptr || doc_count == 0) {
        return nullptr;
    }
    try {
        const eidos_config_t eff_cfg = (cfg != nullptr) ? *cfg : eidos_default_config();
        const bool use_css = should_canonicalize_css(eff_cfg);
        eidos::StringInterner interner;
        std::vector<eidos::FlatDom> doms;
        std::vector<Document> parsed_docs;
        doms.reserve(doc_count);
        if (use_css) {
            parsed_docs.reserve(doc_count);
        }

        for (size_t i = 0; i < doc_count; ++i) {
            if (html_docs[i] == nullptr || html_lens[i] == 0) {
                continue;
            }
            const std::string_view sv(html_docs[i], html_lens[i]);
            if (is_ascii_blank(sv)) {
                continue;
            }
            Document doc;
            if (!doc.parseMemory(sv) || !doc.isValid()) {
                continue;
            }
            eidos::FlatDom flat;
            if (eidos::ingest_document(doc, interner, flat)) {
                doms.push_back(std::move(flat));
                if (use_css) {
                    parsed_docs.push_back(std::move(doc));
                }
            }
        }

#ifdef EIDOS_HAS_CSS_SIGNATURES
        eidos::css::CssAnalyzeConfig css_cfg;
        eidos::css::CssSignatureStore css_store;
        if (use_css && !doms.empty()) {
            std::vector<const Document *> doc_ptrs;
            doc_ptrs.reserve(parsed_docs.size());
            for (const auto &d : parsed_docs) {
                doc_ptrs.push_back(&d);
            }
            prepare_fit_css(eff_cfg, doc_ptrs, doms, interner, css_cfg, css_store);
        }
#endif
        eidos_model_t *model = eidos::api::fit_from_flat_doms(doms, interner, eff_cfg);
#ifdef EIDOS_HAS_CSS_SIGNATURES
        if (use_css && model != nullptr && model->compiled != nullptr) {
            model->compiled->enable_css_canonicalization = true;
            model->compiled->css_config = std::move(css_cfg);
            model->compiled->css_store = std::move(css_store);
        }
#endif
        return model;
    } catch (...) {
        return nullptr;
    }
}

eidos_model_t *eidos_fit_trees(
    const lq_document_t *const *docs,
    size_t doc_count,
    const eidos_config_t *cfg) {
    if (docs == nullptr || doc_count == 0) {
        return nullptr;
    }
    try {
        const eidos_config_t eff_cfg = (cfg != nullptr) ? *cfg : eidos_default_config();
        const bool use_css = should_canonicalize_css(eff_cfg);
        eidos::StringInterner interner;
        std::vector<eidos::FlatDom> doms;
        std::vector<const Document *> doc_ptrs;
        doms.reserve(doc_count);
        if (use_css) {
            doc_ptrs.reserve(doc_count);
        }

        for (size_t i = 0; i < doc_count; ++i) {
            if (docs[i] == nullptr || docs[i]->doc == nullptr || !docs[i]->doc->isValid()) {
                continue;
            }
            eidos::FlatDom flat;
            if (eidos::ingest_document(*docs[i]->doc, interner, flat)) {
                doms.push_back(std::move(flat));
                if (use_css) {
                    doc_ptrs.push_back(docs[i]->doc);
                }
            }
        }

#ifdef EIDOS_HAS_CSS_SIGNATURES
        eidos::css::CssAnalyzeConfig css_cfg;
        eidos::css::CssSignatureStore css_store;
        if (use_css && !doms.empty()) {
            prepare_fit_css(eff_cfg, doc_ptrs, doms, interner, css_cfg, css_store);
        }
#endif
        eidos_model_t *model = eidos::api::fit_from_flat_doms(doms, interner, eff_cfg);
#ifdef EIDOS_HAS_CSS_SIGNATURES
        if (use_css && model != nullptr && model->compiled != nullptr) {
            model->compiled->enable_css_canonicalization = true;
            model->compiled->css_config = std::move(css_cfg);
            model->compiled->css_store = std::move(css_store);
        }
#endif
        return model;
    } catch (...) {
        return nullptr;
    }
}

eidos_extract_options_t eidos_default_extract_options(void) {
    eidos_extract_options_t opts{};
    opts.css_buffers = nullptr;
    opts.css_lens = nullptr;
    opts.css_buffers_count = 0;
    opts.css_store = nullptr;
    opts.css_config = nullptr;
    opts.diag_cfg = nullptr;
    opts.normalize_values = false;
    opts.base_url = nullptr;
    opts.enable_bipartite_slot_matching = false;
    return opts;
}

char *eidos_extract_html_json(const eidos_model_t *model, const char *html, size_t len) {
    return eidos_extract_html_with_options(model, html, len, nullptr);
}

char *eidos_extract_tree_json(const eidos_model_t *model, const lq_document_t *doc) {
    return eidos_extract_tree_with_options(model, doc, nullptr);
}

char *eidos_extract_html_with_options(
    const eidos_model_t *model,
    const char *html,
    size_t len,
    const eidos_extract_options_t *opts) {
    if (model == nullptr || model->compiled == nullptr || html == nullptr || len == 0) {
        return nullptr;
    }
    try {
        const std::string_view sv(html, len);
        if (is_ascii_blank(sv)) {
            return dup_cstr("{\"records\":[]}");
        }
        Document doc;
        if (!doc.parseMemory(sv) || !doc.isValid()) {
            return dup_cstr("{\"records\":[]}");
        }
        return extract_doc_json_impl(model, doc, opts);
    } catch (...) {
        return nullptr;
    }
}

char *eidos_extract_tree_with_options(
    const eidos_model_t *model,
    const lq_document_t *doc,
    const eidos_extract_options_t *opts) {
    if (model == nullptr || model->compiled == nullptr ||
        doc == nullptr || doc->doc == nullptr || !doc->doc->isValid()) {
        return nullptr;
    }
    try {
        return extract_doc_json_impl(model, *doc->doc, opts);
    } catch (...) {
        return nullptr;
    }
}

eidos_diag_config_t eidos_default_diag_config(void) {
    eidos_diag_config_t cfg{};
    cfg.min_required_fill_rate = 0.90f;
    cfg.min_type_conformance = 0.80f;
    cfg.max_simhash_hamming = 0;
    cfg.min_record_count = 1;
    cfg.max_cardinality_drop_ratio = 0.0f;
    return cfg;
}

char *eidos_extract_html_with_diag(
    const eidos_model_t *model,
    const char *html,
    size_t len,
    const eidos_diag_config_t *diag_cfg) {
    eidos_extract_options_t opts = eidos_default_extract_options();
    opts.diag_cfg = diag_cfg;
    return eidos_extract_html_with_diag_options(model, html, len, &opts);
}

char *eidos_extract_tree_with_diag(
    const eidos_model_t *model,
    const lq_document_t *doc,
    const eidos_diag_config_t *diag_cfg) {
    eidos_extract_options_t opts = eidos_default_extract_options();
    opts.diag_cfg = diag_cfg;
    return eidos_extract_tree_with_diag_options(model, doc, &opts);
}

char *eidos_extract_html_with_diag_options(
    const eidos_model_t *model,
    const char *html,
    size_t len,
    const eidos_extract_options_t *opts) {
    if (model == nullptr || model->compiled == nullptr || html == nullptr || len == 0) {
        return nullptr;
    }
    try {
        const std::string_view sv(html, len);
        if (is_ascii_blank(sv)) {
            return dup_cstr(eidos::build_unhealthy_diag_json(*model->compiled, "blank_html"));
        }
        Document doc;
        if (!doc.parseMemory(sv) || !doc.isValid()) {
            return dup_cstr(eidos::build_unhealthy_diag_json(*model->compiled, "invalid_html"));
        }
        return extract_doc_diag_impl(model, doc, opts);
    } catch (...) {
        return nullptr;
    }
}

char *eidos_extract_tree_with_diag_options(
    const eidos_model_t *model,
    const lq_document_t *doc,
    const eidos_extract_options_t *opts) {
    if (model == nullptr || model->compiled == nullptr ||
        doc == nullptr || doc->doc == nullptr || !doc->doc->isValid()) {
        return nullptr;
    }
    try {
        return extract_doc_diag_impl(model, *doc->doc, opts);
    } catch (...) {
        return nullptr;
    }
}

char *eidos_emit_template(const eidos_model_t *model, eidos_template_dialect_t dialect) {
    if (model == nullptr || model->compiled == nullptr) {
        return nullptr;
    }
    static_assert(sizeof(eidos_template_dialect_t) == sizeof(int),
                  "eidos_template_dialect_t must match int width for C ABI");
    int raw_dialect = -1;
    std::memcpy(&raw_dialect, &dialect, sizeof(raw_dialect));
    if (raw_dialect != static_cast<int>(EIDOS_TEMPLATE_JINJA2) &&
        raw_dialect != static_cast<int>(EIDOS_TEMPLATE_MUSTACHE)) {
        return nullptr;
    }
    const auto safe_dialect = static_cast<eidos_template_dialect_t>(raw_dialect);
    try {
        return dup_cstr(eidos::emit_template(*model->compiled, safe_dialect));
    } catch (...) {
        return nullptr;
    }
}

char *eidos_save_rules_json(const eidos_model_t *model) {
    if (model == nullptr || model->compiled == nullptr) {
        return nullptr;
    }
    try {
        return dup_cstr(eidos::save_rules_json(*model->compiled));
    } catch (...) {
        return nullptr;
    }
}

char *eidos_export_xsel2_spec(const eidos_model_t *model) {
    if (model == nullptr || model->compiled == nullptr) {
        return nullptr;
    }
    try {
        return dup_cstr(eidos::export_xsel2_spec(*model->compiled));
    } catch (...) {
        return nullptr;
    }
}

char *eidos_export_schema(const eidos_model_t *model, eidos_schema_format_t format) {
#if !EIDOS_HAS_SCHEMA_EXPORT
    (void)model;
    (void)format;
    return nullptr;
#else
    if (model == nullptr || model->compiled == nullptr) {
        return nullptr;
    }
    static_assert(sizeof(eidos_schema_format_t) == sizeof(int),
                  "eidos_schema_format_t must match int width for C ABI");
    int raw_format = 0;
    std::memcpy(&raw_format, &format, sizeof(raw_format));
    try {
        auto fmt = eidos::rules::SchemaExportFormat::JSON_SCHEMA;
        if (raw_format == static_cast<int>(EIDOS_SCHEMA_PYDANTIC)) {
            fmt = eidos::rules::SchemaExportFormat::PYDANTIC;
        } else if (raw_format == static_cast<int>(EIDOS_SCHEMA_TYPESCRIPT)) {
            fmt = eidos::rules::SchemaExportFormat::TYPESCRIPT;
        }
        return dup_cstr(eidos::rules::export_model_schema(*model->compiled, fmt));
    } catch (...) {
        return nullptr;
    }
#endif
}

eidos_selector_options_t eidos_default_selector_options(void) {
    eidos_selector_options_t opts{};
    opts.format = EIDOS_SELECTOR_JSON;
    opts.include_xpath = false;
    return opts;
}

char *eidos_export_selectors(
    const eidos_model_t *model,
    const eidos_selector_options_t *opts) {
    if (model == nullptr || model->compiled == nullptr) {
        return nullptr;
    }
    const eidos_selector_options_t eff =
        (opts != nullptr) ? *opts : eidos_default_selector_options();
    static_assert(sizeof(eidos_selector_format_t) == sizeof(int),
                  "eidos_selector_format_t must match int width for C ABI");
    int raw_format = 0;
    std::memcpy(&raw_format, &eff.format, sizeof(raw_format));
    try {
        eidos::rules::SelectorExportOptions cpp_opts;
        cpp_opts.format = (raw_format == static_cast<int>(EIDOS_SELECTOR_TEXT))
            ? eidos::rules::SelectorExportFormat::TEXT
            : eidos::rules::SelectorExportFormat::JSON;
        cpp_opts.include_xpath = eff.include_xpath;
        return dup_cstr(eidos::rules::export_model_selectors(*model->compiled, cpp_opts));
    } catch (...) {
        return nullptr;
    }
}

namespace {

char *inspect_doc_impl(
    const eidos_model_t *model,
    const Document &doc,
    const eidos_extract_options_t *opts) {
    auto &scratch = eidos::api::thread_extract_scratch();
    if (!eidos::ingest_document(doc, scratch.interner, scratch.flat, scratch.ingest)) {
        return nullptr;
    }
#ifdef EIDOS_HAS_CSS_SIGNATURES
    maybe_canonicalize_extract(*model->compiled, opts, doc, scratch.flat, scratch.interner);
#else
    (void)opts;
#endif
    return dup_cstr(eidos::eval::inspect_dom_html(*model->compiled, scratch.flat, scratch.interner));
}

} // namespace

char *eidos_inspect_html(
    const eidos_model_t *model,
    const char *html,
    size_t len,
    const eidos_extract_options_t *opts) {
#if !EIDOS_HAS_INSPECT_OVERLAY
    (void)model;
    (void)html;
    (void)len;
    (void)opts;
    return nullptr;
#else
    if (model == nullptr || model->compiled == nullptr || html == nullptr || len == 0) {
        return nullptr;
    }
    try {
        const std::string_view sv(html, len);
        Document doc;
        if (!doc.parseMemory(sv) || !doc.isValid()) {
            return nullptr;
        }
        return inspect_doc_impl(model, doc, opts);
    } catch (...) {
        return nullptr;
    }
#endif
}

char *eidos_inspect_tree(
    const eidos_model_t *model,
    const lq_document_t *doc,
    const eidos_extract_options_t *opts) {
#if !EIDOS_HAS_INSPECT_OVERLAY
    (void)model;
    (void)doc;
    (void)opts;
    return nullptr;
#else
    if (model == nullptr || model->compiled == nullptr ||
        doc == nullptr || doc->doc == nullptr || !doc->doc->isValid()) {
        return nullptr;
    }
    try {
        return inspect_doc_impl(model, *doc->doc, opts);
    } catch (...) {
        return nullptr;
    }
#endif
}

eidos_model_t *eidos_load_rules_json(const char *rules_json, size_t len) {
    if (rules_json == nullptr || len == 0) {
        return nullptr;
    }
    try {
        auto compiled = eidos::load_rules_json(std::string_view(rules_json, len));
        if (!compiled) {
            return nullptr;
        }
        return new eidos_model{std::move(compiled)};
    } catch (...) {
        return nullptr;
    }
}

eidos_model_t *eidos_bind_slots(
    const eidos_model_t *model,
    const char *mapping_json,
    size_t len) {
    if (model == nullptr || model->compiled == nullptr || mapping_json == nullptr || len == 0) {
        return nullptr;
    }
    try {
        auto bound = eidos::bind_slots(*model->compiled, std::string_view(mapping_json, len));
        if (!bound) {
            return nullptr;
        }
        return new eidos_model{std::move(bound)};
    } catch (...) {
        return nullptr;
    }
}

} // extern "C"
