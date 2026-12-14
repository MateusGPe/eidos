#include "eidos.h"
#ifdef EIDOS_HAS_CSS_SIGNATURES
#include "eidos_css.h"
#endif

#include <nanobind/nanobind.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/unordered_map.h>
#include <nanobind/stl/vector.h>

#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace nb = nanobind;

namespace {

struct ModelDeleter {
    void operator()(eidos_model_t *m) const noexcept { eidos_free_model(m); }
};
struct ContextDeleter {
    void operator()(eidos_context_t *c) const noexcept { eidos_context_free(c); }
};
using UniqueModel = std::unique_ptr<eidos_model_t, ModelDeleter>;
using UniqueContext = std::unique_ptr<eidos_context_t, ContextDeleter>;

#ifdef EIDOS_HAS_CSS_SIGNATURES
struct CssStoreDeleter {
    void operator()(eidos_css_store_t *s) const noexcept { eidos_css_store_free(s); }
};
using UniqueCssStore = std::unique_ptr<eidos_css_store_t, CssStoreDeleter>;
#endif

struct PyCssInputs {
    std::vector<const char *> ptrs;
    std::vector<size_t> lens;
#ifdef EIDOS_HAS_CSS_SIGNATURES
    UniqueCssStore store;
#endif
    const eidos_css_store_t *store_ptr = nullptr;

    void init(const std::vector<std::string> &css_buffers, const std::string &css_store_json) {
        ptrs.reserve(css_buffers.size());
        lens.reserve(css_buffers.size());
        for (const auto &s : css_buffers) {
            ptrs.push_back(s.data());
            lens.push_back(s.size());
        }
#ifdef EIDOS_HAS_CSS_SIGNATURES
        if (!css_store_json.empty()) {
            store.reset(eidos_css_import_json(css_store_json.data(), css_store_json.size()));
            if (!store) throw std::runtime_error("Invalid CSS store JSON");
            store_ptr = store.get();
        }
#else
        if (!css_store_json.empty()) {
            throw std::runtime_error("CSS store requires Lexbor backend");
        }
#endif
    }
};

class PyContext {
public:
    PyContext() : ctx_(eidos_context_create()) {
        if (!ctx_) throw std::runtime_error("Failed to create eidos context");
    }
    explicit PyContext(eidos_context_t *non_owning) : raw_non_owning_(non_owning) {
        if (!raw_non_owning_) throw std::runtime_error("Invalid eidos context");
    }

    static PyContext global() { return PyContext(eidos_global_context()); }

    bool load_json(const std::string &json, bool merge = true) {
        return eidos_context_load_json(raw(), json.data(), json.size(), merge);
    }

    std::string save_json() const {
        char *raw_s = eidos_context_save_json(raw());
        if (!raw_s) throw std::runtime_error("Context serialization failed");
        std::string out(raw_s);
        eidos_free_string(raw_s);
        return out;
    }

    void reset() { eidos_context_reset(raw()); }

    bool set_list(const std::string &key, const std::vector<std::string> &items) {
        std::vector<const char *> ptrs;
        ptrs.reserve(items.size());
        for (const auto &s : items) ptrs.push_back(s.c_str());
        return eidos_context_set_list(raw(), key.c_str(), ptrs.empty() ? nullptr : ptrs.data(), ptrs.size());
    }

    bool add_list_item(const std::string &key, const std::string &item) {
        return eidos_context_add_list_item(raw(), key.c_str(), item.c_str());
    }

    bool set_map_entry(const std::string &map_key, const std::string &key, const std::string &val) {
        return eidos_context_set_map_entry(raw(), map_key.c_str(), key.c_str(), val.c_str());
    }

    bool set_float(const std::string &key, float val) {
        return eidos_context_set_float(raw(), key.c_str(), val);
    }

    bool set_uint(const std::string &key, uint32_t val) {
        return eidos_context_set_uint(raw(), key.c_str(), val);
    }

    eidos_context_t *raw() const noexcept {
        return ctx_ ? ctx_.get() : raw_non_owning_;
    }

private:
    UniqueContext ctx_;
    eidos_context_t *raw_non_owning_ = nullptr;
};

class PyModel {
public:
    explicit PyModel(UniqueModel model) : model_(std::move(model)) {
        if (!model_) {
            throw std::runtime_error("Invalid eidos model");
        }
    }

    [[nodiscard]] std::string extract_html_json(
        const std::string &html,
        const std::vector<std::string> &css_buffers = {},
        const std::string &css_store_json = "") const {
        PyCssInputs css;
        css.init(css_buffers, css_store_json);
        eidos_extract_options_t opts = eidos_default_extract_options();
        opts.css_buffers = css.ptrs.empty() ? nullptr : css.ptrs.data();
        opts.css_lens = css.lens.empty() ? nullptr : css.lens.data();
        opts.css_buffers_count = css.ptrs.size();
        opts.css_store = css.store_ptr;
        char *raw = eidos_extract_html_with_options(model_.get(), html.data(), html.size(), &opts);
        if (!raw) throw std::runtime_error("Extraction failed");
        std::string out(raw);
        eidos_free_string(raw);
        return out;
    }

    [[nodiscard]] std::string extract_html_with_diagnostics(
        const std::string &html,
        float min_required_fill_rate,
        float min_type_conformance,
        uint8_t max_simhash_hamming,
        uint32_t min_record_count,
        float max_cardinality_drop_ratio,
        const std::vector<std::string> &css_buffers = {},
        const std::string &css_store_json = "") const {
        eidos_diag_config_t dcfg = eidos_default_diag_config();
        dcfg.min_required_fill_rate = min_required_fill_rate;
        dcfg.min_type_conformance = min_type_conformance;
        dcfg.max_simhash_hamming = max_simhash_hamming;
        dcfg.min_record_count = min_record_count;
        dcfg.max_cardinality_drop_ratio = max_cardinality_drop_ratio;
        PyCssInputs css;
        css.init(css_buffers, css_store_json);
        eidos_extract_options_t opts = eidos_default_extract_options();
        opts.css_buffers = css.ptrs.empty() ? nullptr : css.ptrs.data();
        opts.css_lens = css.lens.empty() ? nullptr : css.lens.data();
        opts.css_buffers_count = css.ptrs.size();
        opts.css_store = css.store_ptr;
        opts.diag_cfg = &dcfg;
        char *raw = eidos_extract_html_with_diag_options(model_.get(), html.data(), html.size(), &opts);
        if (!raw) throw std::runtime_error("Diagnostic extraction failed");
        std::string out(raw);
        eidos_free_string(raw);
        return out;
    }

    [[nodiscard]] PyModel bind_slots(const std::string &mapping_json) const {
        return PyModel(UniqueModel(eidos_bind_slots(model_.get(), mapping_json.data(), mapping_json.size())));
    }

    [[nodiscard]] std::string emit_template(const std::string &dialect) const {
        const auto d = (dialect == "mustache") ? EIDOS_TEMPLATE_MUSTACHE : EIDOS_TEMPLATE_JINJA2;
        char *raw = eidos_emit_template(model_.get(), d);
        if (!raw) throw std::runtime_error("Template emission failed");
        std::string out(raw);
        eidos_free_string(raw);
        return out;
    }

    [[nodiscard]] std::string save_rules_json() const {
        char *raw = eidos_save_rules_json(model_.get());
        if (!raw) throw std::runtime_error("Rule serialization failed");
        std::string out(raw);
        eidos_free_string(raw);
        return out;
    }

    [[nodiscard]] std::string export_xsel2_spec() const {
        char *raw = eidos_export_xsel2_spec(model_.get());
        if (!raw) throw std::runtime_error("xsel2 export failed");
        std::string out(raw);
        eidos_free_string(raw);
        return out;
    }

private:
    UniqueModel model_;
};

PyModel fit_html(const std::vector<std::string> &html_docs,
                 float similarity_threshold,
                 uint8_t simhash_max_hamming,
                 bool ignore_hashed_classes,
                 float min_slot_entropy,
                 const std::vector<std::string> &wanted_seeds,
                 const std::unordered_map<std::string, std::vector<std::string>> &labeled_seeds,
                 PyContext *context,
                 bool enable_css_canonicalization,
                 const std::vector<std::string> &css_buffers,
                 const std::string &css_store_json,
                 bool enable_iterative_full_page) {
    eidos_config_t cfg = eidos_default_config();
    cfg.similarity_threshold = similarity_threshold;
    cfg.simhash_max_hamming = simhash_max_hamming;
    cfg.ignore_hashed_classes = ignore_hashed_classes;
    cfg.min_slot_entropy = min_slot_entropy;
    cfg.enable_iterative_full_page = enable_iterative_full_page;
    cfg.context = context ? context->raw() : nullptr;

    PyCssInputs css;
    css.init(css_buffers, css_store_json);
    cfg.enable_css_canonicalization = enable_css_canonicalization;
    cfg.css_buffers = css.ptrs.empty() ? nullptr : css.ptrs.data();
    cfg.css_lens = css.lens.empty() ? nullptr : css.lens.data();
    cfg.css_buffers_count = css.ptrs.size();
    cfg.css_store = css.store_ptr;

    std::vector<const char *> seed_ptrs;
    seed_ptrs.reserve(wanted_seeds.size());
    for (const auto &s : wanted_seeds) seed_ptrs.push_back(s.c_str());
    cfg.wanted_seeds = seed_ptrs.empty() ? nullptr : seed_ptrs.data();
    cfg.wanted_seeds_count = seed_ptrs.size();

    std::vector<std::vector<const char *>> labeled_val_ptrs;
    std::vector<eidos_labeled_seed_t> labeled_structs;
    labeled_val_ptrs.reserve(labeled_seeds.size());
    labeled_structs.reserve(labeled_seeds.size());
    for (const auto &[k, vals] : labeled_seeds) {
        std::vector<const char *> vptrs;
        vptrs.reserve(vals.size());
        for (const auto &v : vals) vptrs.push_back(v.c_str());
        labeled_val_ptrs.push_back(std::move(vptrs));
        eidos_labeled_seed_t ls{};
        ls.slot_name = k.c_str();
        ls.values = labeled_val_ptrs.back().data();
        ls.values_count = labeled_val_ptrs.back().size();
        labeled_structs.push_back(ls);
    }
    cfg.labeled_seeds = labeled_structs.empty() ? nullptr : labeled_structs.data();
    cfg.labeled_seeds_count = labeled_structs.size();

    std::vector<const char *> ptrs;
    std::vector<size_t> lens;
    ptrs.reserve(html_docs.size());
    lens.reserve(html_docs.size());
    for (const auto &s : html_docs) {
        ptrs.push_back(s.data());
        lens.push_back(s.size());
    }
    return PyModel(UniqueModel(eidos_fit_html(ptrs.data(), lens.data(), ptrs.size(), &cfg)));
}

std::string distill_html(const std::string &html,
                         uint32_t top_k_containers,
                         uint32_t max_instances_per_container,
                         uint32_t max_text_chars,
                         size_t max_output_bytes,
                         bool ignore_hashed_classes,
                         const std::string &format,
                         PyContext *context,
                         bool enable_css_canonicalization,
                         const std::vector<std::string> &css_buffers,
                         const std::string &css_store_json) {
    eidos_distill_config_t cfg = eidos_default_distill_config();
    cfg.top_k_containers = top_k_containers;
    cfg.max_instances_per_container = max_instances_per_container;
    cfg.max_text_chars = max_text_chars;
    cfg.max_output_bytes = max_output_bytes;
    cfg.ignore_hashed_classes = ignore_hashed_classes;
    cfg.format = (format == "json") ? EIDOS_DISTILL_JSON : EIDOS_DISTILL_HTML;
    cfg.context = context ? context->raw() : nullptr;

    PyCssInputs css;
    css.init(css_buffers, css_store_json);
    cfg.enable_css_canonicalization = enable_css_canonicalization;
    cfg.css_buffers = css.ptrs.empty() ? nullptr : css.ptrs.data();
    cfg.css_lens = css.lens.empty() ? nullptr : css.lens.data();
    cfg.css_buffers_count = css.ptrs.size();
    cfg.css_store = css.store_ptr;
    char *raw = eidos_distill_html(html.data(), html.size(), &cfg);
    if (!raw) throw std::runtime_error("Distillation failed");
    std::string out(raw);
    eidos_free_string(raw);
    return out;
}

PyModel load_rules_json(const std::string &rules_json) {
    return PyModel(UniqueModel(eidos_load_rules_json(rules_json.data(), rules_json.size())));
}

} // namespace

NB_MODULE(eidos_py, m) {
    m.doc() = "Deterministic HTML Template Induction & Structured Extraction Engine";

    nb::class_<PyContext>(m, "Context")
        .def(nb::init<>())
        .def_static("global_context", &PyContext::global)
        .def("load_json", &PyContext::load_json, nb::arg("json"), nb::arg("merge") = true)
        .def("save_json", &PyContext::save_json)
        .def("reset", &PyContext::reset)
        .def("set_list", &PyContext::set_list, nb::arg("key"), nb::arg("items"))
        .def("add_list_item", &PyContext::add_list_item, nb::arg("key"), nb::arg("item"))
        .def("set_map_entry", &PyContext::set_map_entry, nb::arg("map_key"), nb::arg("key"), nb::arg("value"))
        .def("set_float", &PyContext::set_float, nb::arg("key"), nb::arg("value"))
        .def("set_uint", &PyContext::set_uint, nb::arg("key"), nb::arg("value"));

    nb::class_<PyModel>(m, "Model")
        .def("extract_html_json", &PyModel::extract_html_json,
             nb::arg("html"),
             nb::arg("css_buffers") = std::vector<std::string>{},
             nb::arg("css_store_json") = "")
        .def("extract_html_with_diagnostics", &PyModel::extract_html_with_diagnostics,
             nb::arg("html"),
             nb::arg("min_required_fill_rate") = 0.90f,
             nb::arg("min_type_conformance") = 0.80f,
             nb::arg("max_simhash_hamming") = 0,
             nb::arg("min_record_count") = 1,
             nb::arg("max_cardinality_drop_ratio") = 0.0f,
             nb::arg("css_buffers") = std::vector<std::string>{},
             nb::arg("css_store_json") = "")
        .def("bind_slots", &PyModel::bind_slots, nb::arg("mapping_json"))
        .def("emit_template", &PyModel::emit_template, nb::arg("dialect") = "jinja2")
        .def("save_rules_json", &PyModel::save_rules_json)
        .def("export_xsel2_spec", &PyModel::export_xsel2_spec);

    m.def("fit_html", &fit_html,
          nb::arg("html_docs"),
          nb::arg("similarity_threshold") = 0.65f,
          nb::arg("simhash_max_hamming") = 12,
          nb::arg("ignore_hashed_classes") = true,
          nb::arg("min_slot_entropy") = 0.05f,
          nb::arg("wanted_seeds") = std::vector<std::string>{},
          nb::arg("labeled_seeds") = std::unordered_map<std::string, std::vector<std::string>>{},
          nb::arg("context") = nb::none(),
          nb::arg("enable_css_canonicalization") = false,
          nb::arg("css_buffers") = std::vector<std::string>{},
          nb::arg("css_store_json") = "",
          nb::arg("enable_iterative_full_page") = false);
    m.def("distill_html", &distill_html,
          nb::arg("html"),
          nb::arg("top_k_containers") = 3,
          nb::arg("max_instances_per_container") = 2,
          nb::arg("max_text_chars") = 120,
          nb::arg("max_output_bytes") = 16384,
          nb::arg("ignore_hashed_classes") = true,
          nb::arg("format") = "html",
          nb::arg("context") = nb::none(),
          nb::arg("enable_css_canonicalization") = false,
          nb::arg("css_buffers") = std::vector<std::string>{},
          nb::arg("css_store_json") = "",
          nb::arg("enable_iterative_full_page") = false);
    m.def("load_rules_json", &load_rules_json, nb::arg("rules_json"));
}
