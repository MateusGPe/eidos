#include "py_configs.hpp"
#include "py_handles.hpp"
#include "py_raii.hpp"

#include <nanobind/nanobind.h>
#include <nanobind/stl/map.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/vector.h>

#include <string>
#include <vector>

namespace nb = nanobind;
using namespace eidos_py;

namespace {

PyModel fit_html(const std::vector<nb::object> &html_docs,
                 const PyFitConfig &config,
                 EidosContext *context,
                 const std::vector<nb::object> &css_buffers,
#ifdef EIDOS_HAS_CSS_SIGNATURES
                 const PyCssStore *css_store,
                 const PyCssConfig *css_config,
#endif
                 nb::handle css_store_json) {
    std::vector<std::string> owned_docs = extract_buffer_list(html_docs);
    std::vector<const char *> ptrs;
    std::vector<size_t> lens;
    ptrs.reserve(owned_docs.size());
    lens.reserve(owned_docs.size());
    for (const auto &s : owned_docs) {
        ptrs.push_back(s.data());
        lens.push_back(s.size());
    }

    PreparedFitConfig prep(config);
    auto ctx_handle = context ? context->acquire_handle() : std::shared_ptr<eidos_context_t>{};
    prep.cfg.context = ctx_handle.get();

    PyCssInputs css;
    css.init(css_buffers,
#ifdef EIDOS_HAS_CSS_SIGNATURES
             css_store, css_config,
#endif
             css_store_json);
    prep.cfg.css_buffers = css.ptrs.empty() ? nullptr : css.ptrs.data();
    prep.cfg.css_lens = css.lens.empty() ? nullptr : css.lens.data();
    prep.cfg.css_buffers_count = css.ptrs.size();
    prep.cfg.css_store = css.store_ptr;
#ifdef EIDOS_HAS_CSS_SIGNATURES
    prep.cfg.css_config = css.has_css_cfg ? &css.css_cfg : nullptr;
#endif

    eidos_model_t *raw_model = nullptr;
    {
        nb::gil_scoped_release release;
        raw_model = eidos_fit_html(
            ptrs.empty() ? nullptr : ptrs.data(),
            lens.empty() ? nullptr : lens.data(),
            ptrs.size(),
            &prep.cfg);
    }
    return PyModel(UniqueModel(raw_model));
}

PyModel fit_trees(const std::vector<const PyDocument *> &docs,
                  const PyFitConfig &config,
                  EidosContext *context,
                  const std::vector<nb::object> &css_buffers,
#ifdef EIDOS_HAS_CSS_SIGNATURES
                  const PyCssStore *css_store,
                  const PyCssConfig *css_config,
#endif
                  nb::handle css_store_json) {
    std::vector<std::shared_ptr<const lq_document_t>> doc_handles;
    std::vector<const lq_document_t *> doc_ptrs;
    doc_handles.reserve(docs.size());
    doc_ptrs.reserve(docs.size());
    for (const PyDocument *doc : docs) {
        if (!doc) {
            throw nb::value_error("Document cannot be None");
        }
        auto h = doc->acquire_handle();
        doc_ptrs.push_back(h.get());
        doc_handles.push_back(std::move(h));
    }

    PreparedFitConfig prep(config);
    auto ctx_handle = context ? context->acquire_handle() : std::shared_ptr<eidos_context_t>{};
    prep.cfg.context = ctx_handle.get();

    PyCssInputs css;
    css.init(css_buffers,
#ifdef EIDOS_HAS_CSS_SIGNATURES
             css_store, css_config,
#endif
             css_store_json);
    prep.cfg.css_buffers = css.ptrs.empty() ? nullptr : css.ptrs.data();
    prep.cfg.css_lens = css.lens.empty() ? nullptr : css.lens.data();
    prep.cfg.css_buffers_count = css.ptrs.size();
    prep.cfg.css_store = css.store_ptr;
#ifdef EIDOS_HAS_CSS_SIGNATURES
    prep.cfg.css_config = css.has_css_cfg ? &css.css_cfg : nullptr;
#endif

    eidos_model_t *raw_model = nullptr;
    {
        nb::gil_scoped_release release;
        raw_model = eidos_fit_trees(
            doc_ptrs.empty() ? nullptr : doc_ptrs.data(),
            doc_ptrs.size(),
            &prep.cfg);
    }
    return PyModel(UniqueModel(raw_model));
}

std::string distill_html(nb::handle html_obj,
                         const PyDistillConfig &config,
                         EidosContext *context,
                         const std::vector<nb::object> &css_buffers,
#ifdef EIDOS_HAS_CSS_SIGNATURES
                         const PyCssStore *css_store,
                         const PyCssConfig *css_config,
#endif
                         nb::handle css_store_json) {
    std::string html = extract_bytes_or_str(html_obj);
    eidos_distill_config_t cfg = config.to_c();
    auto ctx_handle = context ? context->acquire_handle() : std::shared_ptr<eidos_context_t>{};
    cfg.context = ctx_handle.get();

    PyCssInputs css;
    css.init(css_buffers,
#ifdef EIDOS_HAS_CSS_SIGNATURES
             css_store, css_config,
#endif
             css_store_json);
    cfg.css_buffers = css.ptrs.empty() ? nullptr : css.ptrs.data();
    cfg.css_lens = css.lens.empty() ? nullptr : css.lens.data();
    cfg.css_buffers_count = css.ptrs.size();
    cfg.css_store = css.store_ptr;
#ifdef EIDOS_HAS_CSS_SIGNATURES
    cfg.css_config = css.has_css_cfg ? &css.css_cfg : nullptr;
#endif

    char *raw = nullptr;
    {
        nb::gil_scoped_release release;
        raw = eidos_distill_html(html.data(), html.size(), &cfg);
    }
    return take_c_string(raw, "Distillation failed");
}

std::string distill_tree(const PyDocument &doc,
                         const PyDistillConfig &config,
                         EidosContext *context,
                         const std::vector<nb::object> &css_buffers,
#ifdef EIDOS_HAS_CSS_SIGNATURES
                         const PyCssStore *css_store,
                         const PyCssConfig *css_config,
#endif
                         nb::handle css_store_json) {
    auto d = doc.acquire_handle();
    eidos_distill_config_t cfg = config.to_c();
    auto ctx_handle = context ? context->acquire_handle() : std::shared_ptr<eidos_context_t>{};
    cfg.context = ctx_handle.get();

    PyCssInputs css;
    css.init(css_buffers,
#ifdef EIDOS_HAS_CSS_SIGNATURES
             css_store, css_config,
#endif
             css_store_json);
    cfg.css_buffers = css.ptrs.empty() ? nullptr : css.ptrs.data();
    cfg.css_lens = css.lens.empty() ? nullptr : css.lens.data();
    cfg.css_buffers_count = css.ptrs.size();
    cfg.css_store = css.store_ptr;
#ifdef EIDOS_HAS_CSS_SIGNATURES
    cfg.css_config = css.has_css_cfg ? &css.css_cfg : nullptr;
#endif

    char *raw = nullptr;
    {
        nb::gil_scoped_release release;
        raw = eidos_distill_tree(d.get(), &cfg);
    }
    return take_c_string(raw, "Tree distillation failed");
}

PyModel load_rules_json(nb::handle rules_json_obj) {
    std::string rules_json = extract_bytes_or_str(rules_json_obj);
    eidos_model_t *raw = nullptr;
    {
        nb::gil_scoped_release release;
        raw = eidos_load_rules_json(rules_json.data(), rules_json.size());
    }
    return PyModel(UniqueModel(raw));
}

std::vector<std::string> collect_pack_ids(size_t (*count_fn)(void), const char *(*id_fn)(size_t)) {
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

std::vector<std::string> available_toolkits() {
    return collect_pack_ids(eidos_pack_toolkit_count, eidos_pack_toolkit_id);
}

std::vector<std::string> available_languages() {
    return collect_pack_ids(eidos_pack_language_count, eidos_pack_language_id);
}

#ifdef EIDOS_HAS_CSS_SIGNATURES
PyCssStore css_analyze(const std::vector<nb::object> &css_buffers,
                       const std::vector<nb::object> &html_docs,
                       const PyCssStore *reference_store,
                       const PyCssConfig &config) {
    std::vector<std::string> owned_css = extract_buffer_list(css_buffers);
    std::vector<std::string> owned_html = extract_buffer_list(html_docs);

    std::vector<const char *> css_ptrs;
    std::vector<size_t> css_lens;
    css_ptrs.reserve(owned_css.size());
    css_lens.reserve(owned_css.size());
    for (const auto &s : owned_css) {
        css_ptrs.push_back(s.data());
        css_lens.push_back(s.size());
    }

    std::vector<const char *> html_ptrs;
    std::vector<size_t> html_lens;
    html_ptrs.reserve(owned_html.size());
    html_lens.reserve(owned_html.size());
    for (const auto &s : owned_html) {
        html_ptrs.push_back(s.data());
        html_lens.push_back(s.size());
    }

    auto ref_handle = reference_store ? reference_store->acquire_handle()
                                      : std::shared_ptr<const eidos_css_store_t>{};
    const eidos_css_store_t *ref = ref_handle.get();
    const eidos_css_config_t cfg = config.to_c();
    eidos_css_store_t *raw = nullptr;
    {
        nb::gil_scoped_release release;
        raw = eidos_css_analyze(
            css_ptrs.empty() ? nullptr : css_ptrs.data(),
            css_lens.empty() ? nullptr : css_lens.data(),
            css_ptrs.size(),
            html_ptrs.empty() ? nullptr : html_ptrs.data(),
            html_lens.empty() ? nullptr : html_lens.data(),
            html_ptrs.size(),
            ref,
            &cfg);
    }
    return PyCssStore(UniqueCssStore(raw));
}
#endif

constexpr bool has_css_signatures() noexcept {
#ifdef EIDOS_HAS_CSS_SIGNATURES
    return true;
#else
    return false;
#endif
}

template <typename T>
nb::object make_config_with_kwargs(const nb::kwargs &kw) {
    nb::object obj = nb::cast(T{});
    for (auto [k, v] : kw) {
        if (!nb::hasattr(obj, k)) {
            throw nb::type_error("Unexpected keyword argument");
        }
        nb::setattr(obj, k, v);
    }
    return obj;
}

} // namespace

NB_MODULE(_eidos_py, m) {
    m.doc() = "Deterministic HTML Template Induction & Structured Extraction Engine";

    nb::enum_<eidos_fit_mode_t>(m, "FitMode")
        .value("AUTO", EIDOS_FIT_MODE_AUTO)
        .value("LIST", EIDOS_FIT_MODE_LIST)
        .value("PAGE", EIDOS_FIT_MODE_PAGE)
        .value("HYBRID", EIDOS_FIT_MODE_HYBRID);

    nb::enum_<eidos_template_dialect_t>(m, "TemplateDialect")
        .value("JINJA2", EIDOS_TEMPLATE_JINJA2)
        .value("MUSTACHE", EIDOS_TEMPLATE_MUSTACHE);

    nb::enum_<eidos_distill_format_t>(m, "DistillFormat")
        .value("HTML", EIDOS_DISTILL_HTML)
        .value("JSON", EIDOS_DISTILL_JSON)
        .value("OVERLAY_HTML", EIDOS_DISTILL_OVERLAY_HTML);

    nb::enum_<eidos_schema_format_t>(m, "SchemaFormat")
        .value("JSON_SCHEMA", EIDOS_SCHEMA_JSON_SCHEMA)
        .value("PYDANTIC", EIDOS_SCHEMA_PYDANTIC)
        .value("TYPESCRIPT", EIDOS_SCHEMA_TYPESCRIPT);

    nb::class_<PyFitConfig>(m, "FitConfig")
        .def(nb::init<>())
        .def(nb::new_(&make_config_with_kwargs<PyFitConfig>))
        .def_rw("similarity_threshold", &PyFitConfig::similarity_threshold)
        .def_rw("simhash_max_hamming", &PyFitConfig::simhash_max_hamming)
        .def_rw("ignore_hashed_classes", &PyFitConfig::ignore_hashed_classes)
        .def_rw("min_slot_entropy", &PyFitConfig::min_slot_entropy)
        .def_rw("wanted_seeds", &PyFitConfig::wanted_seeds)
        .def_rw("labeled_seeds", &PyFitConfig::labeled_seeds)
        .def_rw("enable_wrapper_contraction", &PyFitConfig::enable_wrapper_contraction)
        .def_rw("enable_dbscan_clustering", &PyFitConfig::enable_dbscan_clustering)
        .def_rw("enable_token_lcs", &PyFitConfig::enable_token_lcs)
        .def_rw("enable_partial_tree_alignment", &PyFitConfig::enable_partial_tree_alignment)
        .def_rw("enable_minhash_lsh", &PyFitConfig::enable_minhash_lsh)
        .def_rw("enable_weighted_stm", &PyFitConfig::enable_weighted_stm)
        .def_rw("enable_landmark_anchoring", &PyFitConfig::enable_landmark_anchoring)
        .def_rw("enable_context_propagation", &PyFitConfig::enable_context_propagation)
        .def_rw("fit_mode", &PyFitConfig::fit_mode)
        .def_rw("top_k_regions", &PyFitConfig::top_k_regions)
        .def_rw("keep_all_attrs", &PyFitConfig::keep_all_attrs)
        .def_rw("enable_css_canonicalization", &PyFitConfig::enable_css_canonicalization)
        .def_rw("enable_iterative_full_page", &PyFitConfig::enable_iterative_full_page)
        .def_rw("deduplicate_text_mirror_attrs", &PyFitConfig::deduplicate_text_mirror_attrs)
        .def_rw("enable_apted_alignment", &PyFitConfig::enable_apted_alignment)
        .def_rw("enable_disjunctive_schemas", &PyFitConfig::enable_disjunctive_schemas)
        .def_rw("enable_unordered_sibling_alignment", &PyFitConfig::enable_unordered_sibling_alignment)
        .def_rw("apted_max_nodes", &PyFitConfig::apted_max_nodes)
        .def_rw("enable_robust_locators", &PyFitConfig::enable_robust_locators)
        .def_rw("enable_bipartite_slot_matching", &PyFitConfig::enable_bipartite_slot_matching)
        .def_rw("enable_sais_suffix_array", &PyFitConfig::enable_sais_suffix_array)
        .def_rw("enable_hdbscan_clustering", &PyFitConfig::enable_hdbscan_clustering)
        .def_rw("enable_multipage_exalg_trinity", &PyFitConfig::enable_multipage_exalg_trinity)
        .def_rw("enable_cetd_boilerplate_removal", &PyFitConfig::enable_cetd_boilerplate_removal);

    nb::class_<PyDiagConfig>(m, "DiagConfig")
        .def(nb::init<>())
        .def(nb::new_(&make_config_with_kwargs<PyDiagConfig>))
        .def_rw("min_required_fill_rate", &PyDiagConfig::min_required_fill_rate)
        .def_rw("min_type_conformance", &PyDiagConfig::min_type_conformance)
        .def_rw("max_simhash_hamming", &PyDiagConfig::max_simhash_hamming)
        .def_rw("min_record_count", &PyDiagConfig::min_record_count)
        .def_rw("max_cardinality_drop_ratio", &PyDiagConfig::max_cardinality_drop_ratio);

    nb::class_<PyDistillConfig>(m, "DistillConfig")
        .def(nb::init<>())
        .def(nb::new_(&make_config_with_kwargs<PyDistillConfig>))
        .def_rw("top_k_containers", &PyDistillConfig::top_k_containers)
        .def_rw("max_instances_per_container", &PyDistillConfig::max_instances_per_container)
        .def_rw("max_text_chars", &PyDistillConfig::max_text_chars)
        .def_rw("max_output_bytes", &PyDistillConfig::max_output_bytes)
        .def_rw("ignore_hashed_classes", &PyDistillConfig::ignore_hashed_classes)
        .def_rw("format", &PyDistillConfig::format)
        .def_rw("enable_css_canonicalization", &PyDistillConfig::enable_css_canonicalization)
        .def_rw("enable_cetd_boilerplate_removal", &PyDistillConfig::enable_cetd_boilerplate_removal);

#ifdef EIDOS_HAS_CSS_SIGNATURES
    nb::class_<PyCssConfig>(m, "CssConfig")
        .def(nb::init<>())
        .def(nb::new_(&make_config_with_kwargs<PyCssConfig>))
        .def_rw("min_prop_jaccard", &PyCssConfig::min_prop_jaccard)
        .def_rw("max_simhash_hamming", &PyCssConfig::max_simhash_hamming)
        .def_rw("include_inline_styles", &PyCssConfig::include_inline_styles)
        .def_rw("resolve_local_links", &PyCssConfig::resolve_local_links)
        .def_rw("base_dir", &PyCssConfig::base_dir)
        .def_rw("detect_minified", &PyCssConfig::detect_minified);

    nb::class_<PyCssStore>(m, "CssStore")
        .def_static("import_json", &PyCssStore::import_json, nb::arg("json"))
        .def("export_json", &PyCssStore::export_json)
        .def("match_json", &PyCssStore::match_json,
             nb::arg("reference"),
             nb::arg("min_prop_jaccard") = 0.75f,
             nb::arg("max_simhash_hamming") = 14)
        .def("close", &PyCssStore::close)
        .def_prop_ro("is_closed", &PyCssStore::is_closed)
        .def("__enter__", [](PyCssStore &self) -> PyCssStore & {
            (void)self.acquire_handle();
            return self;
        }, nb::rv_policy::reference_internal)
        .def("__exit__", [](PyCssStore &self, nb::args) { self.close(); });
#endif

    nb::class_<EidosContext>(m, "Context")
        .def(nb::init<>())
        .def_static("global_context", &EidosContext::global)
        .def("close", &EidosContext::close)
        .def_prop_ro("is_closed", &EidosContext::is_closed)
        .def("__enter__", [](EidosContext &self) -> EidosContext & {
            (void)self.acquire_handle();
            return self;
        }, nb::rv_policy::reference_internal)
        .def("__exit__", [](EidosContext &self, nb::args) { self.close(); })
        .def("load_json", &EidosContext::load_json, nb::arg("json"), nb::arg("merge") = true)
        .def("save_json", &EidosContext::save_json)
        .def("reset", &EidosContext::reset)
        .def("set_list", &EidosContext::set_list, nb::arg("key"), nb::arg("items"))
        .def("add_list_item", &EidosContext::add_list_item, nb::arg("key"), nb::arg("item"))
        .def("set_map_entry", &EidosContext::set_map_entry, nb::arg("map_key"), nb::arg("key"), nb::arg("value"))
        .def("set_float", &EidosContext::set_float, nb::arg("key"), nb::arg("value"))
        .def("set_uint", &EidosContext::set_uint, nb::arg("key"), nb::arg("value"));

    nb::class_<PyDocument>(m, "Document")
        .def_static("parse", &PyDocument::parse, nb::arg("html"))
        .def("close", &PyDocument::close)
        .def_prop_ro("is_closed", &PyDocument::is_closed)
        .def("__enter__", [](PyDocument &self) -> PyDocument & {
            (void)self.acquire_handle();
            return self;
        }, nb::rv_policy::reference_internal)
        .def("__exit__", [](PyDocument &self, nb::args) { self.close(); });

    nb::class_<PyModel>(m, "Model")
        .def("close", &PyModel::close)
        .def_prop_ro("is_closed", &PyModel::is_closed)
        .def("__enter__", [](PyModel &self) -> PyModel & {
            (void)self.acquire_handle();
            return self;
        }, nb::rv_policy::reference_internal)
        .def("__exit__", [](PyModel &self, nb::args) { self.close(); })
        .def("extract_html_json", &PyModel::extract_html_json,
             nb::arg("html"),
             nb::arg("css_buffers") = std::vector<nb::object>{},
#ifdef EIDOS_HAS_CSS_SIGNATURES
             nb::arg("css_store") = nb::none(),
             nb::arg("css_config") = nb::none(),
#endif
             nb::arg("css_store_json") = nb::none(),
             nb::arg("normalize_values") = false,
             nb::arg("base_url") = nb::none())
        .def("extract_tree_json", &PyModel::extract_tree_json,
             nb::arg("doc"),
             nb::arg("css_buffers") = std::vector<nb::object>{},
#ifdef EIDOS_HAS_CSS_SIGNATURES
             nb::arg("css_store") = nb::none(),
             nb::arg("css_config") = nb::none(),
#endif
             nb::arg("css_store_json") = nb::none(),
             nb::arg("normalize_values") = false,
             nb::arg("base_url") = nb::none())
        .def("extract_html_with_diagnostics", &PyModel::extract_html_with_diagnostics,
             nb::arg("html"),
             nb::arg("diag_config") = PyDiagConfig{},
             nb::arg("css_buffers") = std::vector<nb::object>{},
#ifdef EIDOS_HAS_CSS_SIGNATURES
             nb::arg("css_store") = nb::none(),
             nb::arg("css_config") = nb::none(),
#endif
             nb::arg("css_store_json") = nb::none())
        .def("extract_tree_with_diagnostics", &PyModel::extract_tree_with_diagnostics,
             nb::arg("doc"),
             nb::arg("diag_config") = PyDiagConfig{},
             nb::arg("css_buffers") = std::vector<nb::object>{},
#ifdef EIDOS_HAS_CSS_SIGNATURES
             nb::arg("css_store") = nb::none(),
             nb::arg("css_config") = nb::none(),
#endif
             nb::arg("css_store_json") = nb::none())
        .def("bind_slots", &PyModel::bind_slots, nb::arg("mapping_json"))
        .def("emit_template", &PyModel::emit_template, nb::arg("dialect") = EIDOS_TEMPLATE_JINJA2)
        .def("save_rules_json", &PyModel::save_rules_json)
        .def("export_xsel2_spec", &PyModel::export_xsel2_spec)
        .def("export_schema", &PyModel::export_schema, nb::arg("format") = EIDOS_SCHEMA_JSON_SCHEMA)
        .def("inspect_html", &PyModel::inspect_html, nb::arg("html"))
        .def("inspect_tree", &PyModel::inspect_tree, nb::arg("doc"));

    m.def("has_css_signatures", &has_css_signatures);

    m.def("fit_html", &fit_html,
          nb::arg("html_docs"),
          nb::arg("config") = PyFitConfig{},
          nb::arg("context") = nb::none(),
          nb::arg("css_buffers") = std::vector<nb::object>{},
#ifdef EIDOS_HAS_CSS_SIGNATURES
          nb::arg("css_store") = nb::none(),
          nb::arg("css_config") = nb::none(),
#endif
          nb::arg("css_store_json") = nb::none());

    m.def("fit_trees", &fit_trees,
          nb::arg("docs"),
          nb::arg("config") = PyFitConfig{},
          nb::arg("context") = nb::none(),
          nb::arg("css_buffers") = std::vector<nb::object>{},
#ifdef EIDOS_HAS_CSS_SIGNATURES
          nb::arg("css_store") = nb::none(),
          nb::arg("css_config") = nb::none(),
#endif
          nb::arg("css_store_json") = nb::none());

    m.def("distill_html", &distill_html,
          nb::arg("html"),
          nb::arg("config") = PyDistillConfig{},
          nb::arg("context") = nb::none(),
          nb::arg("css_buffers") = std::vector<nb::object>{},
#ifdef EIDOS_HAS_CSS_SIGNATURES
          nb::arg("css_store") = nb::none(),
          nb::arg("css_config") = nb::none(),
#endif
          nb::arg("css_store_json") = nb::none());

    m.def("distill_tree", &distill_tree,
          nb::arg("doc"),
          nb::arg("config") = PyDistillConfig{},
          nb::arg("context") = nb::none(),
          nb::arg("css_buffers") = std::vector<nb::object>{},
#ifdef EIDOS_HAS_CSS_SIGNATURES
          nb::arg("css_store") = nb::none(),
          nb::arg("css_config") = nb::none(),
#endif
          nb::arg("css_store_json") = nb::none());

    m.def("load_rules_json", &load_rules_json, nb::arg("rules_json"));
    m.def("available_toolkits", &available_toolkits,
          "Return the IDs of built-in CSS toolkit packs compiled into Eidos.");
    m.def("available_languages", &available_languages,
          "Return the IDs of built-in language/locale packs compiled into Eidos.");

#ifdef EIDOS_HAS_CSS_SIGNATURES
    m.def("css_analyze", &css_analyze,
          nb::arg("css_buffers"),
          nb::arg("html_docs") = std::vector<nb::object>{},
          nb::arg("reference_store") = nb::none(),
          nb::arg("config") = PyCssConfig{});
#endif
}
