#include "eidos.h"
#include "eidos_lxq.hpp"
#include "aligner_stm.hpp"
#include "classifier.hpp"
#include "evaluator.hpp"
#include "fingerprint.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"
#include "mdr_cluster.hpp"
#include "model.hpp"
#include "rule_compiler.hpp"
#include "template_emitter.hpp"

#include <cctype>
#include <cstdlib>
#include <cstring>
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

    eidos::MdrConfig mdr_cfg;
    mdr_cfg.similarity_threshold = cfg.similarity_threshold;
    mdr_cfg.simhash_max_hamming = cfg.simhash_max_hamming;
    mdr_cfg.ignore_hashed_classes = cfg.ignore_hashed_classes;
    mdr_cfg.wanted_seeds = seeds;

    const auto cand = eidos::discover_records(doms, interner, mdr_cfg);
    if (!cand.has_value() || cand->instances.empty()) {
        return nullptr;
    }

    eidos::SchemaNode schema = eidos::align_records(doms, interner, *cand, cfg.ignore_hashed_classes);

    eidos::ClassifierConfig cls_cfg;
    cls_cfg.ignore_hashed_classes = cfg.ignore_hashed_classes;
    cls_cfg.min_slot_entropy = cfg.min_slot_entropy;
    cls_cfg.wanted_seeds = std::move(seeds);

    auto slots = eidos::classify_schema(
        schema, interner, cls_cfg, static_cast<uint32_t>(cand->instances.size()));

    auto compiled = std::make_unique<eidos::CompiledModel>();
    compiled->similarity_threshold = cfg.similarity_threshold;
    compiled->simhash_max_hamming = cfg.simhash_max_hamming;
    compiled->ignore_hashed_classes = cfg.ignore_hashed_classes;
    compiled->min_slot_entropy = cfg.min_slot_entropy;
    compiled->stride = cand->stride;
    compiled->is_doc_root_fallback = cand->is_doc_root_fallback;
    compiled->container = eidos::build_container_spec(doms, interner, *cand, cfg.ignore_hashed_classes);
    compiled->record_schema = std::move(schema);
    compiled->slots = std::move(slots);

    auto *model = new eidos_model{std::move(compiled)};
    return model;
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

void eidos_free_model(eidos_model_t *model) {
    delete model;
}

void eidos_free_string(char *str) {
    std::free(str);
}

} // extern "C"
