#include "eidos.h"
#include "eidos_lxq.hpp"

#include <emscripten/bind.h>
#include <emscripten/val.h>

#include <memory>
#include <string>
#include <vector>

namespace {

struct ModelDeleter {
    void operator()(eidos_model_t *m) const noexcept { eidos_free_model(m); }
};
struct ContextDeleter {
    void operator()(eidos_context_t *c) const noexcept { eidos_context_free(c); }
};
using UniqueModel = std::unique_ptr<eidos_model_t, ModelDeleter>;
using UniqueContext = std::unique_ptr<eidos_context_t, ContextDeleter>;

struct WasmLabeledSeed {
    std::string slotName;
    std::vector<std::string> values;
};

struct WasmFitConfig {
    float similarityThreshold = 0.65f;
    uint32_t simhashMaxHamming = 12;
    bool ignoreHashedClasses = true;
    float minSlotEntropy = 0.05f;
    bool enableWrapperContraction = true;
    bool enableDbscanClustering = true;
    bool enableTokenLcs = true;
    bool enablePartialTreeAlignment = true;
    bool enableMinhashLsh = true;
    bool enableWeightedStm = true;
    bool enableLandmarkAnchoring = true;
    bool enableContextPropagation = true;
    int fitMode = 0;
    uint32_t topKRegions = 1;
    bool keepAllAttrs = false;
    bool enableCssCanonicalization = false;
    bool enableIterativeFullPage = false;
    bool deduplicateTextMirrorAttrs = true;
    bool enableAptedAlignment = false;
    bool enableDisjunctiveSchemas = false;
    bool enableUnorderedSiblingAlignment = false;
    uint32_t aptedMaxNodes = 512;
    bool enableRobustLocators = false;
    bool enableBipartiteSlotMatching = false;
    bool enableSaisSuffixArray = false;
    bool enableHdbscanClustering = false;
    bool enableMultipageExalgTrinity = false;
    bool enableCetdBoilerplateRemoval = false;
};

struct WasmDiagConfig {
    float minRequiredFillRate = 0.90f;
    float minTypeConformance = 0.80f;
    uint32_t maxSimhashHamming = 0;
    uint32_t minRecordCount = 1;
    float maxCardinalityDropRatio = 0.0f;
};

WasmFitConfig defaultFitConfig() {
    const eidos_config_t d = eidos_default_config();
    WasmFitConfig out;
    out.similarityThreshold = d.similarity_threshold;
    out.simhashMaxHamming = d.simhash_max_hamming;
    out.ignoreHashedClasses = d.ignore_hashed_classes;
    out.minSlotEntropy = d.min_slot_entropy;
    out.enableWrapperContraction = d.enable_wrapper_contraction;
    out.enableDbscanClustering = d.enable_dbscan_clustering;
    out.enableTokenLcs = d.enable_token_lcs;
    out.enablePartialTreeAlignment = d.enable_partial_tree_alignment;
    out.enableMinhashLsh = d.enable_minhash_lsh;
    out.enableWeightedStm = d.enable_weighted_stm;
    out.enableLandmarkAnchoring = d.enable_landmark_anchoring;
    out.enableContextPropagation = d.enable_context_propagation;
    out.fitMode = static_cast<int>(d.fit_mode);
    out.topKRegions = d.top_k_regions;
    out.keepAllAttrs = d.keep_all_attrs;
    out.enableCssCanonicalization = d.enable_css_canonicalization;
    out.enableIterativeFullPage = d.enable_iterative_full_page;
    out.deduplicateTextMirrorAttrs = d.deduplicate_text_mirror_attrs;
    out.enableAptedAlignment = d.enable_apted_alignment;
    out.enableDisjunctiveSchemas = d.enable_disjunctive_schemas;
    out.enableUnorderedSiblingAlignment = d.enable_unordered_sibling_alignment;
    out.aptedMaxNodes = d.apted_max_nodes;
    out.enableRobustLocators = d.enable_robust_locators;
    out.enableBipartiteSlotMatching = d.enable_bipartite_slot_matching;
    out.enableSaisSuffixArray = d.enable_sais_suffix_array;
    out.enableHdbscanClustering = d.enable_hdbscan_clustering;
    out.enableMultipageExalgTrinity = d.enable_multipage_exalg_trinity;
    out.enableCetdBoilerplateRemoval = d.enable_cetd_boilerplate_removal;
    return out;
}

WasmDiagConfig defaultDiagConfig() {
    const eidos_diag_config_t d = eidos_default_diag_config();
    WasmDiagConfig out;
    out.minRequiredFillRate = d.min_required_fill_rate;
    out.minTypeConformance = d.min_type_conformance;
    out.maxSimhashHamming = d.max_simhash_hamming;
    out.minRecordCount = d.min_record_count;
    out.maxCardinalityDropRatio = d.max_cardinality_drop_ratio;
    return out;
}

class WasmContext {
public:
    WasmContext() : ctx_(eidos_context_create()) {}

    bool loadJson(const std::string &json, bool merge) {
        return ctx_ && eidos_context_load_json(ctx_.get(), json.data(), json.size(), merge);
    }

    std::string saveJson() const {
        if (!ctx_) return {};
        char *raw = eidos_context_save_json(ctx_.get());
        if (!raw) return {};
        std::string out(raw);
        eidos_free_string(raw);
        return out;
    }

    void reset() {
        if (ctx_) eidos_context_reset(ctx_.get());
    }

    bool setList(const std::string &key, const std::vector<std::string> &items) {
        if (!ctx_) return false;
        std::vector<const char *> ptrs;
        ptrs.reserve(items.size());
        for (const auto &s : items) ptrs.push_back(s.c_str());
        return eidos_context_set_list(
            ctx_.get(), key.c_str(), ptrs.empty() ? nullptr : ptrs.data(), ptrs.size());
    }

    bool addListItem(const std::string &key, const std::string &item) {
        return ctx_ && eidos_context_add_list_item(ctx_.get(), key.c_str(), item.c_str());
    }

    eidos_context_t *raw() const noexcept { return ctx_.get(); }

private:
    UniqueContext ctx_;
};

class WasmModel {
public:
    explicit WasmModel(UniqueModel model) : model_(std::move(model)) {}

    [[nodiscard]] std::string extractHtmlJson(const std::string &html) const {
        char *raw = eidos_extract_html_json(model_.get(), html.data(), html.size());
        if (!raw) return "{\"records\":[]}";
        std::string out(raw);
        eidos_free_string(raw);
        return out;
    }

    [[nodiscard]] std::string extractHtmlWithCss(
        const std::string &html,
        const std::vector<std::string> &css_buffers) const {
        std::vector<const char *> ptrs;
        std::vector<size_t> lens;
        ptrs.reserve(css_buffers.size());
        lens.reserve(css_buffers.size());
        for (const auto &s : css_buffers) {
            ptrs.push_back(s.data());
            lens.push_back(s.size());
        }
        eidos_extract_options_t opts = eidos_default_extract_options();
        opts.css_buffers = ptrs.empty() ? nullptr : ptrs.data();
        opts.css_lens = lens.empty() ? nullptr : lens.data();
        opts.css_buffers_count = ptrs.size();
        char *raw = eidos_extract_html_with_options(model_.get(), html.data(), html.size(), &opts);
        if (!raw) return "{\"records\":[]}";
        std::string out(raw);
        eidos_free_string(raw);
        return out;
    }

    [[nodiscard]] std::string extractHtmlConfigured(
        const std::string &html,
        const std::vector<std::string> &css_buffers,
        bool normalize_values,
        const std::string &base_url,
        bool enable_bipartite_slot_matching) const {
        std::vector<const char *> ptrs;
        std::vector<size_t> lens;
        ptrs.reserve(css_buffers.size());
        lens.reserve(css_buffers.size());
        for (const auto &s : css_buffers) {
            ptrs.push_back(s.data());
            lens.push_back(s.size());
        }
        eidos_extract_options_t opts = eidos_default_extract_options();
        opts.css_buffers = ptrs.empty() ? nullptr : ptrs.data();
        opts.css_lens = lens.empty() ? nullptr : lens.data();
        opts.css_buffers_count = ptrs.size();
        opts.normalize_values = normalize_values;
        opts.base_url = base_url.empty() ? nullptr : base_url.c_str();
        opts.enable_bipartite_slot_matching = enable_bipartite_slot_matching;
        char *raw = eidos_extract_html_with_options(model_.get(), html.data(), html.size(), &opts);
        if (!raw) return "{\"records\":[]}";
        std::string out(raw);
        eidos_free_string(raw);
        return out;
    }

    [[nodiscard]] std::string extractHtmlWithOptions(
        const std::string &html,
        const std::vector<std::string> &css_buffers,
        bool normalize_values,
        const std::string &base_url) const {
        return extractHtmlConfigured(html, css_buffers, normalize_values, base_url, false);
    }

    [[nodiscard]] std::string extractHtmlWithDiagnostics(const std::string &html) const {
        char *raw = eidos_extract_html_with_diag(model_.get(), html.data(), html.size(), nullptr);
        if (!raw) return "{\"records\":[],\"diagnostics\":{\"healthy\":false}}";
        std::string out(raw);
        eidos_free_string(raw);
        return out;
    }

    [[nodiscard]] std::string extractHtmlWithDiagConfigured(
        const std::string &html,
        const std::vector<std::string> &css_buffers,
        bool normalize_values,
        const std::string &base_url,
        bool enable_bipartite_slot_matching,
        const WasmDiagConfig &diag_cfg) const {
        std::vector<const char *> ptrs;
        std::vector<size_t> lens;
        ptrs.reserve(css_buffers.size());
        lens.reserve(css_buffers.size());
        for (const auto &s : css_buffers) {
            ptrs.push_back(s.data());
            lens.push_back(s.size());
        }
        eidos_diag_config_t dcfg = eidos_default_diag_config();
        dcfg.min_required_fill_rate = diag_cfg.minRequiredFillRate;
        dcfg.min_type_conformance = diag_cfg.minTypeConformance;
        dcfg.max_simhash_hamming = static_cast<uint8_t>(
            diag_cfg.maxSimhashHamming > 64 ? 64 : diag_cfg.maxSimhashHamming);
        dcfg.min_record_count = diag_cfg.minRecordCount;
        dcfg.max_cardinality_drop_ratio = diag_cfg.maxCardinalityDropRatio;

        eidos_extract_options_t opts = eidos_default_extract_options();
        opts.css_buffers = ptrs.empty() ? nullptr : ptrs.data();
        opts.css_lens = lens.empty() ? nullptr : lens.data();
        opts.css_buffers_count = ptrs.size();
        opts.diag_cfg = &dcfg;
        opts.normalize_values = normalize_values;
        opts.base_url = base_url.empty() ? nullptr : base_url.c_str();
        opts.enable_bipartite_slot_matching = enable_bipartite_slot_matching;
        char *raw = eidos_extract_html_with_diag_options(model_.get(), html.data(), html.size(), &opts);
        if (!raw) return "{\"records\":[],\"diagnostics\":{\"healthy\":false}}";
        std::string out(raw);
        eidos_free_string(raw);
        return out;
    }

    [[nodiscard]] std::string extractHtmlWithDiagOptions(
        const std::string &html,
        const std::vector<std::string> &css_buffers,
        bool normalize_values,
        const std::string &base_url,
        const WasmDiagConfig &diag_cfg) const {
        return extractHtmlWithDiagConfigured(
            html, css_buffers, normalize_values, base_url, false, diag_cfg);
    }

    [[nodiscard]] WasmModel bindSlots(const std::string &mappingJson) const {
        return WasmModel(UniqueModel(eidos_bind_slots(model_.get(), mappingJson.data(), mappingJson.size())));
    }

    [[nodiscard]] std::string exportSchema(int format) const {
        eidos_schema_format_t fmt = EIDOS_SCHEMA_JSON_SCHEMA;
        if (format == 1) fmt = EIDOS_SCHEMA_PYDANTIC;
        else if (format == 2) fmt = EIDOS_SCHEMA_TYPESCRIPT;
        char *raw = eidos_export_schema(model_.get(), fmt);
        if (!raw) return {};
        std::string out(raw);
        eidos_free_string(raw);
        return out;
    }

    [[nodiscard]] std::string emitTemplate(int dialect) const {
        const auto d = (dialect == 1) ? EIDOS_TEMPLATE_MUSTACHE : EIDOS_TEMPLATE_JINJA2;
        char *raw = eidos_emit_template(model_.get(), d);
        if (!raw) return {};
        std::string out(raw);
        eidos_free_string(raw);
        return out;
    }

    [[nodiscard]] std::string saveRulesJson() const {
        char *raw = eidos_save_rules_json(model_.get());
        if (!raw) return {};
        std::string out(raw);
        eidos_free_string(raw);
        return out;
    }

    [[nodiscard]] std::string exportXsel2Spec() const {
        char *raw = eidos_export_xsel2_spec(model_.get());
        if (!raw) return {};
        std::string out(raw);
        eidos_free_string(raw);
        return out;
    }

private:
    UniqueModel model_;
};

WasmModel fitHtmlBatchWithContext(const std::vector<std::string> &html_docs, const WasmContext *ctx) {
    std::vector<const char *> ptrs;
    std::vector<size_t> lens;
    ptrs.reserve(html_docs.size());
    lens.reserve(html_docs.size());
    for (const auto &s : html_docs) {
        ptrs.push_back(s.data());
        lens.push_back(s.size());
    }
    eidos_config_t cfg = eidos_default_config();
    cfg.context = ctx ? ctx->raw() : nullptr;
    return WasmModel(UniqueModel(eidos_fit_html(ptrs.data(), lens.data(), ptrs.size(), &cfg)));
}

WasmModel fitHtmlBatch(const std::vector<std::string> &html_docs) {
    return fitHtmlBatchWithContext(html_docs, nullptr);
}

WasmModel fitHtmlBatchWithCss(
    const std::vector<std::string> &html_docs,
    const std::vector<std::string> &css_buffers,
    bool enable_css_canonicalization,
    const WasmContext *ctx) {
    std::vector<const char *> ptrs;
    std::vector<size_t> lens;
    ptrs.reserve(html_docs.size());
    lens.reserve(html_docs.size());
    for (const auto &s : html_docs) {
        ptrs.push_back(s.data());
        lens.push_back(s.size());
    }
    std::vector<const char *> css_ptrs;
    std::vector<size_t> css_lens;
    css_ptrs.reserve(css_buffers.size());
    css_lens.reserve(css_buffers.size());
    for (const auto &s : css_buffers) {
        css_ptrs.push_back(s.data());
        css_lens.push_back(s.size());
    }
    eidos_config_t cfg = eidos_default_config();
    cfg.context = ctx ? ctx->raw() : nullptr;
    cfg.enable_css_canonicalization = enable_css_canonicalization;
    cfg.css_buffers = css_ptrs.empty() ? nullptr : css_ptrs.data();
    cfg.css_lens = css_lens.empty() ? nullptr : css_lens.data();
    cfg.css_buffers_count = css_ptrs.size();
    return WasmModel(UniqueModel(eidos_fit_html(ptrs.data(), lens.data(), ptrs.size(), &cfg)));
}

WasmModel fitHtmlBatchFullPage(
    const std::vector<std::string> &html_docs,
    bool enable_iterative_full_page,
    const WasmContext *ctx) {
    std::vector<const char *> ptrs;
    std::vector<size_t> lens;
    ptrs.reserve(html_docs.size());
    lens.reserve(html_docs.size());
    for (const auto &s : html_docs) {
        ptrs.push_back(s.data());
        lens.push_back(s.size());
    }
    eidos_config_t cfg = eidos_default_config();
    cfg.context = ctx ? ctx->raw() : nullptr;
    cfg.enable_iterative_full_page = enable_iterative_full_page;
    return WasmModel(UniqueModel(eidos_fit_html(ptrs.data(), lens.data(), ptrs.size(), &cfg)));
}

WasmModel fitHtmlBatchConfigured(
    const std::vector<std::string> &html_docs,
    const std::vector<std::string> &css_buffers,
    const WasmFitConfig &fit_cfg,
    const std::vector<std::string> &wanted_seeds,
    const std::vector<WasmLabeledSeed> &labeled_seeds,
    const WasmContext *ctx) {
    std::vector<const char *> ptrs;
    std::vector<size_t> lens;
    ptrs.reserve(html_docs.size());
    lens.reserve(html_docs.size());
    for (const auto &s : html_docs) {
        ptrs.push_back(s.data());
        lens.push_back(s.size());
    }
    std::vector<const char *> css_ptrs;
    std::vector<size_t> css_lens;
    css_ptrs.reserve(css_buffers.size());
    css_lens.reserve(css_buffers.size());
    for (const auto &s : css_buffers) {
        css_ptrs.push_back(s.data());
        css_lens.push_back(s.size());
    }
    std::vector<const char *> wanted_ptrs;
    wanted_ptrs.reserve(wanted_seeds.size());
    for (const auto &s : wanted_seeds) {
        if (!s.empty()) wanted_ptrs.push_back(s.c_str());
    }
    std::vector<std::vector<const char *>> labeled_val_ptrs(labeled_seeds.size());
    std::vector<eidos_labeled_seed_t> c_labeled;
    c_labeled.reserve(labeled_seeds.size());
    for (size_t i = 0; i < labeled_seeds.size(); ++i) {
        if (labeled_seeds[i].slotName.empty() || labeled_seeds[i].values.empty()) continue;
        labeled_val_ptrs[i].reserve(labeled_seeds[i].values.size());
        for (const auto &v : labeled_seeds[i].values) {
            if (!v.empty()) labeled_val_ptrs[i].push_back(v.c_str());
        }
        if (!labeled_val_ptrs[i].empty()) {
            c_labeled.push_back(eidos_labeled_seed_t{
                labeled_seeds[i].slotName.c_str(),
                labeled_val_ptrs[i].data(),
                labeled_val_ptrs[i].size(),
            });
        }
    }

    eidos_config_t cfg = eidos_default_config();
    cfg.context = ctx ? ctx->raw() : nullptr;
    cfg.similarity_threshold = fit_cfg.similarityThreshold;
    cfg.simhash_max_hamming = static_cast<uint8_t>(
        fit_cfg.simhashMaxHamming > 64 ? 64 : fit_cfg.simhashMaxHamming);
    cfg.ignore_hashed_classes = fit_cfg.ignoreHashedClasses;
    cfg.min_slot_entropy = fit_cfg.minSlotEntropy;
    cfg.enable_wrapper_contraction = fit_cfg.enableWrapperContraction;
    cfg.enable_dbscan_clustering = fit_cfg.enableDbscanClustering;
    cfg.enable_token_lcs = fit_cfg.enableTokenLcs;
    cfg.enable_partial_tree_alignment = fit_cfg.enablePartialTreeAlignment;
    cfg.enable_minhash_lsh = fit_cfg.enableMinhashLsh;
    cfg.enable_weighted_stm = fit_cfg.enableWeightedStm;
    cfg.enable_landmark_anchoring = fit_cfg.enableLandmarkAnchoring;
    cfg.enable_context_propagation = fit_cfg.enableContextPropagation;
    if (fit_cfg.fitMode >= 0 && fit_cfg.fitMode <= 3) {
        cfg.fit_mode = static_cast<eidos_fit_mode_t>(fit_cfg.fitMode);
    }
    cfg.top_k_regions = fit_cfg.topKRegions;
    cfg.keep_all_attrs = fit_cfg.keepAllAttrs;
    cfg.enable_css_canonicalization = fit_cfg.enableCssCanonicalization;
    cfg.enable_iterative_full_page = fit_cfg.enableIterativeFullPage;
    cfg.deduplicate_text_mirror_attrs = fit_cfg.deduplicateTextMirrorAttrs;
    cfg.enable_apted_alignment = fit_cfg.enableAptedAlignment;
    cfg.enable_disjunctive_schemas = fit_cfg.enableDisjunctiveSchemas;
    cfg.enable_unordered_sibling_alignment = fit_cfg.enableUnorderedSiblingAlignment;
    cfg.apted_max_nodes = fit_cfg.aptedMaxNodes;
    cfg.enable_robust_locators = fit_cfg.enableRobustLocators;
    cfg.enable_bipartite_slot_matching = fit_cfg.enableBipartiteSlotMatching;
    cfg.enable_sais_suffix_array = fit_cfg.enableSaisSuffixArray;
    cfg.enable_hdbscan_clustering = fit_cfg.enableHdbscanClustering;
    cfg.enable_multipage_exalg_trinity = fit_cfg.enableMultipageExalgTrinity;
    cfg.enable_cetd_boilerplate_removal = fit_cfg.enableCetdBoilerplateRemoval;
    cfg.css_buffers = css_ptrs.empty() ? nullptr : css_ptrs.data();
    cfg.css_lens = css_lens.empty() ? nullptr : css_lens.data();
    cfg.css_buffers_count = css_ptrs.size();
    cfg.wanted_seeds = wanted_ptrs.empty() ? nullptr : wanted_ptrs.data();
    cfg.wanted_seeds_count = wanted_ptrs.size();
    cfg.labeled_seeds = c_labeled.empty() ? nullptr : c_labeled.data();
    cfg.labeled_seeds_count = c_labeled.size();

    return WasmModel(UniqueModel(eidos_fit_html(ptrs.data(), lens.data(), ptrs.size(), &cfg)));
}

std::string distillHtmlWithContext(const std::string &html, const std::string &format, const WasmContext *ctx) {
    eidos_distill_config_t cfg = eidos_default_distill_config();
    cfg.format = (format == "json") ? EIDOS_DISTILL_JSON : EIDOS_DISTILL_HTML;
    cfg.context = ctx ? ctx->raw() : nullptr;
    char *raw = eidos_distill_html(html.data(), html.size(), &cfg);
    if (!raw) return {};
    std::string out(raw);
    eidos_free_string(raw);
    return out;
}

std::string distillHtml(const std::string &html, const std::string &format) {
    return distillHtmlWithContext(html, format, nullptr);
}

std::string distillHtmlConfigured(
    const std::string &html,
    const std::string &format,
    const std::vector<std::string> &css_buffers,
    bool enable_css_canonicalization,
    bool enable_cetd_boilerplate_removal,
    const WasmContext *ctx) {
    std::vector<const char *> css_ptrs;
    std::vector<size_t> css_lens;
    css_ptrs.reserve(css_buffers.size());
    css_lens.reserve(css_buffers.size());
    for (const auto &s : css_buffers) {
        css_ptrs.push_back(s.data());
        css_lens.push_back(s.size());
    }
    eidos_distill_config_t cfg = eidos_default_distill_config();
    cfg.format = (format == "json") ? EIDOS_DISTILL_JSON : EIDOS_DISTILL_HTML;
    cfg.context = ctx ? ctx->raw() : nullptr;
    cfg.enable_css_canonicalization = enable_css_canonicalization;
    cfg.enable_cetd_boilerplate_removal = enable_cetd_boilerplate_removal;
    cfg.css_buffers = css_ptrs.empty() ? nullptr : css_ptrs.data();
    cfg.css_lens = css_lens.empty() ? nullptr : css_lens.data();
    cfg.css_buffers_count = css_ptrs.size();
    char *raw = eidos_distill_html(html.data(), html.size(), &cfg);
    if (!raw) return {};
    std::string out(raw);
    eidos_free_string(raw);
    return out;
}

std::string distillHtmlWithCss(
    const std::string &html,
    const std::string &format,
    const std::vector<std::string> &css_buffers,
    bool enable_css_canonicalization,
    const WasmContext *ctx) {
    return distillHtmlConfigured(
        html, format, css_buffers, enable_css_canonicalization, false, ctx);
}

std::vector<std::string> collectPackIds(size_t (*count_fn)(void), const char *(*id_fn)(size_t)) {
    std::vector<std::string> out;
    const size_t n = count_fn();
    out.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        if (const char *id = id_fn(i)) {
            out.emplace_back(id);
        }
    }
    return out;
}

std::vector<std::string> availableToolkits() {
    return collectPackIds(eidos_pack_toolkit_count, eidos_pack_toolkit_id);
}

std::vector<std::string> availableLanguages() {
    return collectPackIds(eidos_pack_language_count, eidos_pack_language_id);
}

} // namespace

EMSCRIPTEN_BINDINGS(eidos_wasm) {
    emscripten::register_vector<std::string>("StringList");
    emscripten::value_object<WasmLabeledSeed>("LabeledSeed")
        .field("slotName", &WasmLabeledSeed::slotName)
        .field("values", &WasmLabeledSeed::values);
    emscripten::register_vector<WasmLabeledSeed>("LabeledSeedList");
    emscripten::value_object<WasmFitConfig>("FitConfig")
        .field("similarityThreshold", &WasmFitConfig::similarityThreshold)
        .field("simhashMaxHamming", &WasmFitConfig::simhashMaxHamming)
        .field("ignoreHashedClasses", &WasmFitConfig::ignoreHashedClasses)
        .field("minSlotEntropy", &WasmFitConfig::minSlotEntropy)
        .field("enableWrapperContraction", &WasmFitConfig::enableWrapperContraction)
        .field("enableDbscanClustering", &WasmFitConfig::enableDbscanClustering)
        .field("enableTokenLcs", &WasmFitConfig::enableTokenLcs)
        .field("enablePartialTreeAlignment", &WasmFitConfig::enablePartialTreeAlignment)
        .field("enableMinhashLsh", &WasmFitConfig::enableMinhashLsh)
        .field("enableWeightedStm", &WasmFitConfig::enableWeightedStm)
        .field("enableLandmarkAnchoring", &WasmFitConfig::enableLandmarkAnchoring)
        .field("enableContextPropagation", &WasmFitConfig::enableContextPropagation)
        .field("fitMode", &WasmFitConfig::fitMode)
        .field("topKRegions", &WasmFitConfig::topKRegions)
        .field("keepAllAttrs", &WasmFitConfig::keepAllAttrs)
        .field("enableCssCanonicalization", &WasmFitConfig::enableCssCanonicalization)
        .field("enableIterativeFullPage", &WasmFitConfig::enableIterativeFullPage)
        .field("deduplicateTextMirrorAttrs", &WasmFitConfig::deduplicateTextMirrorAttrs)
        .field("enableAptedAlignment", &WasmFitConfig::enableAptedAlignment)
        .field("enableDisjunctiveSchemas", &WasmFitConfig::enableDisjunctiveSchemas)
        .field("enableUnorderedSiblingAlignment", &WasmFitConfig::enableUnorderedSiblingAlignment)
        .field("aptedMaxNodes", &WasmFitConfig::aptedMaxNodes)
        .field("enableRobustLocators", &WasmFitConfig::enableRobustLocators)
        .field("enableBipartiteSlotMatching", &WasmFitConfig::enableBipartiteSlotMatching)
        .field("enableSaisSuffixArray", &WasmFitConfig::enableSaisSuffixArray)
        .field("enableHdbscanClustering", &WasmFitConfig::enableHdbscanClustering)
        .field("enableMultipageExalgTrinity", &WasmFitConfig::enableMultipageExalgTrinity)
        .field("enableCetdBoilerplateRemoval", &WasmFitConfig::enableCetdBoilerplateRemoval);
    emscripten::value_object<WasmDiagConfig>("DiagConfig")
        .field("minRequiredFillRate", &WasmDiagConfig::minRequiredFillRate)
        .field("minTypeConformance", &WasmDiagConfig::minTypeConformance)
        .field("maxSimhashHamming", &WasmDiagConfig::maxSimhashHamming)
        .field("minRecordCount", &WasmDiagConfig::minRecordCount)
        .field("maxCardinalityDropRatio", &WasmDiagConfig::maxCardinalityDropRatio);
    emscripten::function("defaultFitConfig", &defaultFitConfig);
    emscripten::function("defaultDiagConfig", &defaultDiagConfig);
    emscripten::class_<WasmContext>("EidosContext")
        .constructor<>()
        .function("loadJson", &WasmContext::loadJson)
        .function("saveJson", &WasmContext::saveJson)
        .function("reset", &WasmContext::reset)
        .function("setList", &WasmContext::setList)
        .function("addListItem", &WasmContext::addListItem);
    emscripten::class_<WasmModel>("EidosModel")
        .function("extractHtmlJson", &WasmModel::extractHtmlJson)
        .function("extractHtmlWithCss", &WasmModel::extractHtmlWithCss)
        .function("extractHtmlWithOptions", &WasmModel::extractHtmlWithOptions)
        .function("extractHtmlConfigured", &WasmModel::extractHtmlConfigured)
        .function("extractHtmlWithDiagnostics", &WasmModel::extractHtmlWithDiagnostics)
        .function("extractHtmlWithDiagOptions", &WasmModel::extractHtmlWithDiagOptions)
        .function("extractHtmlWithDiagConfigured", &WasmModel::extractHtmlWithDiagConfigured)
        .function("bindSlots", &WasmModel::bindSlots, emscripten::return_value_policy::take_ownership())
        .function("exportSchema", &WasmModel::exportSchema)
        .function("emitTemplate", &WasmModel::emitTemplate)
        .function("saveRulesJson", &WasmModel::saveRulesJson)
        .function("exportXsel2Spec", &WasmModel::exportXsel2Spec);
    emscripten::function("fitHtmlBatch", &fitHtmlBatch, emscripten::return_value_policy::take_ownership());
    emscripten::function("fitHtmlBatchWithContext", &fitHtmlBatchWithContext, emscripten::allow_raw_pointers(), emscripten::return_value_policy::take_ownership());
    emscripten::function("fitHtmlBatchWithCss", &fitHtmlBatchWithCss, emscripten::allow_raw_pointers(), emscripten::return_value_policy::take_ownership());
    emscripten::function("fitHtmlBatchFullPage", &fitHtmlBatchFullPage, emscripten::allow_raw_pointers(), emscripten::return_value_policy::take_ownership());
    emscripten::function("fitHtmlBatchConfigured", &fitHtmlBatchConfigured, emscripten::allow_raw_pointers(), emscripten::return_value_policy::take_ownership());
    emscripten::function("distillHtml", &distillHtml);
    emscripten::function("distillHtmlWithContext", &distillHtmlWithContext, emscripten::allow_raw_pointers());
    emscripten::function("distillHtmlWithCss", &distillHtmlWithCss, emscripten::allow_raw_pointers());
    emscripten::function("distillHtmlConfigured", &distillHtmlConfigured, emscripten::allow_raw_pointers());
    emscripten::function("availableToolkits", &availableToolkits);
    emscripten::function("availableLanguages", &availableLanguages);
}
