#include "eidos.h"
#include "eidos_lxq.hpp"
#include "aligner_stm.hpp"
#include "classifier.hpp"
#include "distiller.hpp"
#include "evaluator.hpp"
#include "fingerprint.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"
#include "mdr_cluster.hpp"
#include "model.hpp"
#include "rule_compiler.hpp"
#include "template_emitter.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

bool is_ascii_blank(std::string_view s) noexcept {
    for (unsigned char c : s) {
        if (!std::isspace(c)) {
            return false;
        }
    }
    return true;
}

char *alloc_c_string(std::string_view s) noexcept {
    char *buf = static_cast<char *>(std::malloc(s.size() + 1));
    if (buf == nullptr) {
        return nullptr;
    }
    if (!s.empty()) {
        std::memcpy(buf, s.data(), s.size());
    }
    buf[s.size()] = '\0';
    return buf;
}

eidos::ModelBaseline compute_baseline(
    const std::vector<eidos::FlatDom> &doms,
    const eidos::ContainerCandidate &cand) {
    eidos::ModelBaseline base;
    base.train_doc_count = static_cast<uint32_t>(doms.size());
    base.train_record_count_total = static_cast<uint32_t>(cand.instances.size());

    if (doms.empty() || cand.instances.empty()) {
        return base;
    }

    std::vector<uint32_t> per_doc_counts(doms.size(), 0);
    std::array<uint32_t, 64> bit_ones{};
    for (const auto &inst : cand.instances) {
        if (inst.doc_idx < per_doc_counts.size()) {
            per_doc_counts[inst.doc_idx] += 1;
        }
        uint64_t sig = 0;
        const auto &dom = doms[inst.doc_idx];
        for (size_t j = 0; j < inst.root_node_indices.size(); ++j) {
            const uint32_t ridx = inst.root_node_indices[j];
            if (ridx < dom.nodes.size()) {
                const uint64_t node_sh = dom.nodes[ridx].simhash;
                sig ^= (j == 0) ? node_sh : eidos::mix64(node_sh ^ static_cast<uint64_t>(j));
            }
        }
        for (int b = 0; b < 64; ++b) {
            if ((sig >> b) & 1ULL) {
                bit_ones[static_cast<size_t>(b)] += 1;
            }
        }
    }

    uint32_t min_cnt = std::numeric_limits<uint32_t>::max();
    uint32_t max_cnt = 0;
    for (uint32_t c : per_doc_counts) {
        min_cnt = std::min(min_cnt, c);
        max_cnt = std::max(max_cnt, c);
    }
    base.train_record_count_min = (min_cnt == std::numeric_limits<uint32_t>::max()) ? 0 : min_cnt;
    base.train_record_count_max = max_cnt;

    const uint32_t threshold = static_cast<uint32_t>(cand.instances.size() / 2);
    uint64_t centroid = 0;
    for (int b = 0; b < 64; ++b) {
        if (bit_ones[static_cast<size_t>(b)] > threshold) {
            centroid |= (1ULL << b);
        }
    }
    base.centroid_simhash = centroid;
    base.has_baseline = true;
    return base;
}

eidos_model_t *fit_from_flat_doms(
    std::vector<eidos::FlatDom> &doms,
    eidos::StringInterner &interner,
    const eidos_config_t &cfg) {
    if (doms.empty()) {
        return nullptr;
    }

    for (auto &dom : doms) {
        eidos::compute_merkle_hashes(dom);
        eidos::compute_simhashes(dom, interner, cfg.ignore_hashed_classes);
    }

    std::vector<std::string> seeds;
    if (cfg.wanted_seeds != nullptr && cfg.wanted_seeds_count > 0) {
        seeds.reserve(cfg.wanted_seeds_count);
        for (size_t i = 0; i < cfg.wanted_seeds_count; ++i) {
            if (cfg.wanted_seeds[i] != nullptr) {
                seeds.emplace_back(cfg.wanted_seeds[i]);
            }
        }
    }

    std::vector<eidos::LabeledSeed> labeled;
    if (cfg.labeled_seeds != nullptr && cfg.labeled_seeds_count > 0) {
        labeled.reserve(cfg.labeled_seeds_count);
        for (size_t i = 0; i < cfg.labeled_seeds_count; ++i) {
            const auto &ls = cfg.labeled_seeds[i];
            if (ls.slot_name == nullptr || ls.values == nullptr || ls.values_count == 0) {
                continue;
            }
            eidos::LabeledSeed item;
            item.slot_name = ls.slot_name;
            item.values.reserve(ls.values_count);
            for (size_t j = 0; j < ls.values_count; ++j) {
                if (ls.values[j] != nullptr) {
                    item.values.emplace_back(ls.values[j]);
                    seeds.emplace_back(ls.values[j]);
                }
            }
            if (!item.values.empty()) {
                labeled.push_back(std::move(item));
            }
        }
    }

    eidos::MdrConfig mdr_cfg;
    mdr_cfg.similarity_threshold = cfg.similarity_threshold;
    mdr_cfg.simhash_max_hamming = cfg.simhash_max_hamming;
    mdr_cfg.ignore_hashed_classes = cfg.ignore_hashed_classes;
    mdr_cfg.wanted_seeds = seeds;
    mdr_cfg.enable_dbscan_clustering = cfg.enable_dbscan_clustering;
    mdr_cfg.enable_minhash_lsh = cfg.enable_minhash_lsh;

    const auto cand = eidos::discover_records(doms, interner, mdr_cfg);
    if (!cand.has_value() || cand->instances.empty()) {
        return nullptr;
    }

    eidos::AlignerConfig align_cfg;
    align_cfg.ignore_hashed_classes = cfg.ignore_hashed_classes;
    align_cfg.enable_wrapper_contraction = cfg.enable_wrapper_contraction;
    align_cfg.enable_partial_tree_alignment = cfg.enable_partial_tree_alignment;
    align_cfg.enable_weighted_stm = cfg.enable_weighted_stm;
    eidos::SchemaNode schema = eidos::align_records(doms, interner, *cand, align_cfg);

    eidos::ClassifierConfig cls_cfg;
    cls_cfg.ignore_hashed_classes = cfg.ignore_hashed_classes;
    cls_cfg.min_slot_entropy = cfg.min_slot_entropy;
    cls_cfg.wanted_seeds = std::move(seeds);
    cls_cfg.labeled_seeds = std::move(labeled);
    cls_cfg.enable_token_lcs = cfg.enable_token_lcs;
    cls_cfg.enable_context_propagation = cfg.enable_context_propagation;

    std::vector<std::pair<std::string, std::string>> aliases;
    auto slots = eidos::classify_schema(
        schema, interner, cls_cfg, static_cast<uint32_t>(cand->instances.size()), &aliases);

    auto compiled = std::make_unique<eidos::CompiledModel>();
    compiled->similarity_threshold = cfg.similarity_threshold;
    compiled->simhash_max_hamming = cfg.simhash_max_hamming;
    compiled->ignore_hashed_classes = cfg.ignore_hashed_classes;
    compiled->min_slot_entropy = cfg.min_slot_entropy;
    compiled->enable_wrapper_contraction = cfg.enable_wrapper_contraction;
    compiled->enable_weighted_stm = cfg.enable_weighted_stm;
    compiled->enable_landmark_anchoring = cfg.enable_landmark_anchoring;
    compiled->stride = cand->stride;
    compiled->is_doc_root_fallback = cand->is_doc_root_fallback;
    compiled->container = eidos::build_container_spec(doms, interner, *cand, cfg.ignore_hashed_classes);
    compiled->record_schema = std::move(schema);
    compiled->slots = std::move(slots);
    compiled->baseline = compute_baseline(doms, *cand);
    compiled->metadata.slot_aliases = std::move(aliases);
    compiled->metadata.version_hash = eidos::compute_model_version_hash(*compiled);

    auto *model = new eidos_model{std::move(compiled)};
    return model;
}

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

eidos::DistillConfig to_cpp_distill_cfg(const eidos_distill_config_t *cfg) noexcept {
    const eidos_distill_config_t eff = (cfg != nullptr) ? *cfg : eidos_default_distill_config();
    eidos::DistillConfig out;
    out.top_k_containers = eff.top_k_containers;
    out.max_instances_per_container = eff.max_instances_per_container;
    out.max_text_chars = eff.max_text_chars;
    out.max_output_bytes = eff.max_output_bytes;
    out.ignore_hashed_classes = eff.ignore_hashed_classes;
    out.format = (eff.format == EIDOS_DISTILL_JSON) ? eidos::DistillFormat::JSON : eidos::DistillFormat::HTML;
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
    return cfg;
}

lq_document_t *eidos_doc_parse_html(const char *html, size_t len) {
    if (html == nullptr || len == 0) {
        return nullptr;
    }
    try {
        std::string_view sv(html, len);
        if (is_ascii_blank(sv)) {
            return nullptr;
        }
        auto doc = std::make_unique<Document>();
        if (!doc->parseMemory(sv) || !doc->isValid()) {
            return nullptr;
        }
        return new lq_document{doc.release(), true};
    } catch (...) {
        return nullptr;
    }
}

void eidos_doc_free(lq_document_t *doc) {
    if (doc == nullptr) {
        return;
    }
    if (doc->owned && doc->doc != nullptr) {
        delete doc->doc;
    }
    delete doc;
}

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
        eidos::StringInterner interner;
        std::vector<eidos::FlatDom> doms;
        doms.reserve(doc_count);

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
            }
        }
        return fit_from_flat_doms(doms, interner, eff_cfg);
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
        eidos::StringInterner interner;
        std::vector<eidos::FlatDom> doms;
        doms.reserve(doc_count);

        for (size_t i = 0; i < doc_count; ++i) {
            if (docs[i] == nullptr || docs[i]->doc == nullptr || !docs[i]->doc->isValid()) {
                continue;
            }
            eidos::FlatDom flat;
            if (eidos::ingest_document(*docs[i]->doc, interner, flat)) {
                doms.push_back(std::move(flat));
            }
        }
        return fit_from_flat_doms(doms, interner, eff_cfg);
    } catch (...) {
        return nullptr;
    }
}

char *eidos_extract_html_json(const eidos_model_t *model, const char *html, size_t len) {
    if (model == nullptr || model->compiled == nullptr || html == nullptr || len == 0) {
        return nullptr;
    }
    try {
        const std::string_view sv(html, len);
        if (is_ascii_blank(sv)) {
            return alloc_c_string("{\"records\":[]}");
        }
        Document doc;
        if (!doc.parseMemory(sv) || !doc.isValid()) {
            return alloc_c_string("{\"records\":[]}");
        }
        eidos::StringInterner interner;
        eidos::FlatDom flat;
        if (!eidos::ingest_document(doc, interner, flat)) {
            return alloc_c_string("{\"records\":[]}");
        }
        const std::string json = eidos::extract_to_json(*model->compiled, flat, interner);
        return alloc_c_string(json);
    } catch (...) {
        return nullptr;
    }
}

char *eidos_extract_tree_json(const eidos_model_t *model, const lq_document_t *doc) {
    if (model == nullptr || model->compiled == nullptr ||
        doc == nullptr || doc->doc == nullptr || !doc->doc->isValid()) {
        return nullptr;
    }
    try {
        eidos::StringInterner interner;
        eidos::FlatDom flat;
        if (!eidos::ingest_document(*doc->doc, interner, flat)) {
            return alloc_c_string("{\"records\":[]}");
        }
        const std::string json = eidos::extract_to_json(*model->compiled, flat, interner);
        return alloc_c_string(json);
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
    if (model == nullptr || model->compiled == nullptr || html == nullptr || len == 0) {
        return nullptr;
    }
    try {
        const std::string_view sv(html, len);
        if (is_ascii_blank(sv)) {
            return alloc_c_string(eidos::build_unhealthy_diag_json(*model->compiled, "blank_html"));
        }
        Document doc;
        if (!doc.parseMemory(sv) || !doc.isValid()) {
            return alloc_c_string(eidos::build_unhealthy_diag_json(*model->compiled, "invalid_html"));
        }
        eidos::StringInterner interner;
        eidos::FlatDom flat;
        if (!eidos::ingest_document(doc, interner, flat)) {
            return alloc_c_string(eidos::build_unhealthy_diag_json(*model->compiled, "ingest_failed"));
        }
        const std::string json = eidos::extract_with_diagnostics_json(
            *model->compiled, flat, interner, to_cpp_diag_cfg(diag_cfg));
        return alloc_c_string(json);
    } catch (...) {
        return nullptr;
    }
}

char *eidos_extract_tree_with_diag(
    const eidos_model_t *model,
    const lq_document_t *doc,
    const eidos_diag_config_t *diag_cfg) {
    if (model == nullptr || model->compiled == nullptr ||
        doc == nullptr || doc->doc == nullptr || !doc->doc->isValid()) {
        return nullptr;
    }
    try {
        eidos::StringInterner interner;
        eidos::FlatDom flat;
        if (!eidos::ingest_document(*doc->doc, interner, flat)) {
            return alloc_c_string(eidos::build_unhealthy_diag_json(*model->compiled, "ingest_failed"));
        }
        const std::string json = eidos::extract_with_diagnostics_json(
            *model->compiled, flat, interner, to_cpp_diag_cfg(diag_cfg));
        return alloc_c_string(json);
    } catch (...) {
        return nullptr;
    }
}

char *eidos_emit_template(const eidos_model_t *model, eidos_template_dialect_t dialect) {
    if (model == nullptr || model->compiled == nullptr) {
        return nullptr;
    }
    if (dialect != EIDOS_TEMPLATE_JINJA2 && dialect != EIDOS_TEMPLATE_MUSTACHE) {
        return nullptr;
    }
    try {
        return alloc_c_string(eidos::emit_template(*model->compiled, dialect));
    } catch (...) {
        return nullptr;
    }
}

char *eidos_save_rules_json(const eidos_model_t *model) {
    if (model == nullptr || model->compiled == nullptr) {
        return nullptr;
    }
    try {
        return alloc_c_string(eidos::save_rules_json(*model->compiled));
    } catch (...) {
        return nullptr;
    }
}

char *eidos_export_xsel2_spec(const eidos_model_t *model) {
    if (model == nullptr || model->compiled == nullptr) {
        return nullptr;
    }
    try {
        return alloc_c_string(eidos::export_xsel2_spec(*model->compiled));
    } catch (...) {
        return nullptr;
    }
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

eidos_distill_config_t eidos_default_distill_config(void) {
    eidos_distill_config_t cfg{};
    cfg.top_k_containers = 3;
    cfg.max_instances_per_container = 2;
    cfg.max_text_chars = 120;
    cfg.max_output_bytes = 16384;
    cfg.ignore_hashed_classes = true;
    cfg.format = EIDOS_DISTILL_HTML;
    return cfg;
}

char *eidos_distill_html(const char *html, size_t len, const eidos_distill_config_t *cfg) {
    if (html == nullptr || len == 0) {
        return nullptr;
    }
    try {
        const std::string_view sv(html, len);
        if (is_ascii_blank(sv)) {
            return nullptr;
        }
        Document doc;
        if (!doc.parseMemory(sv) || !doc.isValid()) {
            return nullptr;
        }
        eidos::StringInterner interner;
        eidos::FlatDom flat;
        if (!eidos::ingest_document(doc, interner, flat)) {
            return nullptr;
        }
        return alloc_c_string(eidos::distill_dom(flat, interner, to_cpp_distill_cfg(cfg)));
    } catch (...) {
        return nullptr;
    }
}

char *eidos_distill_tree(const lq_document_t *doc, const eidos_distill_config_t *cfg) {
    if (doc == nullptr || doc->doc == nullptr || !doc->doc->isValid()) {
        return nullptr;
    }
    try {
        eidos::StringInterner interner;
        eidos::FlatDom flat;
        if (!eidos::ingest_document(*doc->doc, interner, flat)) {
            return nullptr;
        }
        return alloc_c_string(eidos::distill_dom(flat, interner, to_cpp_distill_cfg(cfg)));
    } catch (...) {
        return nullptr;
    }
}

void eidos_free_model(eidos_model_t *model) {
    delete model;
}

void eidos_free_string(char *str) {
    std::free(str);
}

} // extern "C"
