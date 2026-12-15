#pragma once

#include "py_configs.hpp"
#include "py_raii.hpp"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace eidos_py {

class EidosContext {
public:
    EidosContext() : ctx_(make_owned()) {
        if (ctx_.is_null()) {
            throw std::runtime_error("Failed to create eidos context");
        }
    }

    static EidosContext global() {
        eidos_context_t *g = eidos_global_context();
        if (!g) {
            throw std::runtime_error("Invalid global eidos context");
        }
        return EidosContext(SharedHandle<eidos_context_t, ContextDeleter>::non_owning(g));
    }

    void close() noexcept {
        ctx_.reset();
    }

    [[nodiscard]] bool is_closed() const noexcept {
        return ctx_.is_null();
    }

    [[nodiscard]] std::shared_ptr<eidos_context_t> acquire_handle() const {
        return ctx_.acquire("Context is closed");
    }

    bool load_json(nb::handle json_obj, bool merge = true) {
        auto c = acquire_handle();
        std::string json = extract_bytes_or_str(json_obj);
        nb::gil_scoped_release release;
        return eidos_context_load_json(c.get(), json.data(), json.size(), merge);
    }

    [[nodiscard]] std::string save_json() const {
        auto c = acquire_handle();
        char *raw_s = nullptr;
        {
            nb::gil_scoped_release release;
            raw_s = eidos_context_save_json(c.get());
        }
        return take_c_string(raw_s, "Context serialization failed");
    }

    void reset() {
        auto c = acquire_handle();
        eidos_context_reset(c.get());
    }

    bool set_list(const std::string &key, const std::vector<std::string> &items) {
        auto c = acquire_handle();
        std::vector<const char *> ptrs;
        ptrs.reserve(items.size());
        for (const auto &s : items) {
            ptrs.push_back(s.c_str());
        }
        return eidos_context_set_list(c.get(), key.c_str(), ptrs.empty() ? nullptr : ptrs.data(), ptrs.size());
    }

    bool add_list_item(const std::string &key, const std::string &item) {
        auto c = acquire_handle();
        return eidos_context_add_list_item(c.get(), key.c_str(), item.c_str());
    }

    bool set_map_entry(const std::string &map_key, const std::string &key, const std::string &val) {
        auto c = acquire_handle();
        return eidos_context_set_map_entry(c.get(), map_key.c_str(), key.c_str(), val.c_str());
    }

    bool set_float(const std::string &key, float val) {
        auto c = acquire_handle();
        return eidos_context_set_float(c.get(), key.c_str(), val);
    }

    bool set_uint(const std::string &key, uint32_t val) {
        auto c = acquire_handle();
        return eidos_context_set_uint(c.get(), key.c_str(), val);
    }

private:
    static eidos_context_t *make_owned() {
        eidos_context_t *raw = eidos_context_create();
        if (!raw) {
            throw std::runtime_error("Failed to create eidos context");
        }
        return raw;
    }

    explicit EidosContext(SharedHandle<eidos_context_t, ContextDeleter> handle) noexcept
        : ctx_(std::move(handle)) {}

    SharedHandle<eidos_context_t, ContextDeleter> ctx_;
};

class PyDocument {
public:
    explicit PyDocument(UniqueDoc doc) : doc_(doc.release()) {
        if (doc_.is_null()) {
            throw std::runtime_error("Failed to parse HTML document");
        }
    }

    static PyDocument parse(nb::handle html_obj) {
        std::string html = extract_bytes_or_str(html_obj);
        lq_document_t *raw_doc = nullptr;
        {
            nb::gil_scoped_release release;
            raw_doc = eidos_doc_parse_html(html.data(), html.size());
        }
        return PyDocument(UniqueDoc(raw_doc));
    }

    void close() noexcept {
        doc_.reset();
    }

    [[nodiscard]] bool is_closed() const noexcept {
        return doc_.is_null();
    }

    [[nodiscard]] std::shared_ptr<const lq_document_t> acquire_handle() const {
        return doc_.acquire("Document is closed");
    }

private:
    SharedHandle<lq_document_t, DocDeleter> doc_;
};

#ifdef EIDOS_HAS_CSS_SIGNATURES
class PyCssStore {
public:
    explicit PyCssStore(UniqueCssStore store) : store_(store.release()) {
        if (store_.is_null()) {
            throw std::runtime_error("Invalid CSS store");
        }
    }

    static PyCssStore import_json(nb::handle json_obj) {
        std::string json = extract_bytes_or_str(json_obj);
        eidos_css_store_t *raw = nullptr;
        {
            nb::gil_scoped_release release;
            raw = eidos_css_import_json(json.data(), json.size());
        }
        if (!raw) {
            throw std::runtime_error("Invalid CSS store JSON");
        }
        return PyCssStore(UniqueCssStore(raw));
    }

    [[nodiscard]] std::string export_json() const {
        auto s = acquire_handle();
        char *raw = nullptr;
        {
            nb::gil_scoped_release release;
            raw = eidos_css_export_json(s.get());
        }
        return take_css_c_string(raw, "CSS store export failed");
    }

    [[nodiscard]] std::string match_json(const PyCssStore &reference,
                                         float min_prop_jaccard = 0.75f,
                                         uint8_t max_simhash_hamming = 14) const {
        auto obs = acquire_handle();
        auto ref = reference.acquire_handle();
        char *raw = nullptr;
        {
            nb::gil_scoped_release release;
            raw = eidos_css_match_json(obs.get(), ref.get(), min_prop_jaccard, max_simhash_hamming);
        }
        return take_css_c_string(raw, "CSS store matching failed");
    }

    void close() noexcept {
        store_.reset();
    }

    [[nodiscard]] bool is_closed() const noexcept {
        return store_.is_null();
    }

    [[nodiscard]] std::shared_ptr<const eidos_css_store_t> acquire_handle() const {
        return store_.acquire("CssStore is closed");
    }

private:
    SharedHandle<eidos_css_store_t, CssStoreDeleter> store_;
};
#endif

struct PyCssInputs {
    std::vector<std::string> owned_buffers;
    std::vector<const char *> ptrs;
    std::vector<size_t> lens;
#ifdef EIDOS_HAS_CSS_SIGNATURES
    std::shared_ptr<const eidos_css_store_t> pinned_store;
    UniqueCssStore owned_store;
    eidos_css_config_t css_cfg{};
    bool has_css_cfg = false;
#endif
    const eidos_css_store_t *store_ptr = nullptr;

    void init(const std::vector<nb::object> &css_buffers,
#ifdef EIDOS_HAS_CSS_SIGNATURES
              const PyCssStore *css_store,
              const PyCssConfig *css_config,
#endif
              nb::handle css_store_json_obj) {
        owned_buffers = extract_buffer_list(css_buffers);
        ptrs.reserve(owned_buffers.size());
        lens.reserve(owned_buffers.size());
        for (const auto &s : owned_buffers) {
            ptrs.push_back(s.data());
            lens.push_back(s.size());
        }

        std::string css_store_json;
        if (!css_store_json_obj.is_none()) {
            css_store_json = extract_bytes_or_str(css_store_json_obj);
        }

#ifdef EIDOS_HAS_CSS_SIGNATURES
        if (css_store) {
            pinned_store = css_store->acquire_handle();
            store_ptr = pinned_store.get();
        } else if (!css_store_json.empty()) {
            owned_store.reset(eidos_css_import_json(css_store_json.data(), css_store_json.size()));
            if (!owned_store) {
                throw std::runtime_error("Invalid CSS store JSON");
            }
            store_ptr = owned_store.get();
        }
        if (css_config) {
            css_cfg = css_config->to_c();
            has_css_cfg = true;
        }
#else
        if (!css_store_json.empty()) {
            throw std::runtime_error("CSS store requires Lexbor backend");
        }
#endif
    }

    [[nodiscard]] eidos_extract_options_t to_extract_options(const eidos_diag_config_t *diag = nullptr) noexcept {
        eidos_extract_options_t opts = eidos_default_extract_options();
        opts.css_buffers = ptrs.empty() ? nullptr : ptrs.data();
        opts.css_lens = lens.empty() ? nullptr : lens.data();
        opts.css_buffers_count = ptrs.size();
        opts.css_store = store_ptr;
#ifdef EIDOS_HAS_CSS_SIGNATURES
        opts.css_config = has_css_cfg ? &css_cfg : nullptr;
#endif
        opts.diag_cfg = diag;
        return opts;
    }
};

class PyModel {
public:
    explicit PyModel(UniqueModel model) : model_(model.release()) {
        if (model_.is_null()) {
            throw std::runtime_error("Invalid eidos model");
        }
    }

    void close() noexcept {
        model_.reset();
    }

    [[nodiscard]] bool is_closed() const noexcept {
        return model_.is_null();
    }

    [[nodiscard]] std::shared_ptr<const eidos_model_t> acquire_handle() const {
        return model_.acquire("Model is closed");
    }

    [[nodiscard]] std::string extract_html_json(
        nb::handle html_obj,
        const std::vector<nb::object> &css_buffers = {},
#ifdef EIDOS_HAS_CSS_SIGNATURES
        const PyCssStore *css_store = nullptr,
        const PyCssConfig *css_config = nullptr,
#endif
        nb::handle css_store_json = nb::none(),
        bool normalize_values = false,
        nb::handle base_url_obj = nb::none()) const {
        auto m = acquire_handle();
        std::string html = extract_bytes_or_str(html_obj);
        std::string base_url = base_url_obj.is_none() ? std::string{} : extract_bytes_or_str(base_url_obj);
        PyCssInputs css;
        css.init(css_buffers,
#ifdef EIDOS_HAS_CSS_SIGNATURES
                 css_store, css_config,
#endif
                 css_store_json);
        eidos_extract_options_t opts = css.to_extract_options();
        opts.normalize_values = normalize_values;
        opts.base_url = base_url.empty() ? nullptr : base_url.c_str();
        char *raw = nullptr;
        {
            nb::gil_scoped_release release;
            raw = eidos_extract_html_with_options(m.get(), html.data(), html.size(), &opts);
        }
        return take_c_string(raw, "Extraction failed");
    }

    [[nodiscard]] std::string extract_tree_json(
        const PyDocument &doc,
        const std::vector<nb::object> &css_buffers = {},
#ifdef EIDOS_HAS_CSS_SIGNATURES
        const PyCssStore *css_store = nullptr,
        const PyCssConfig *css_config = nullptr,
#endif
        nb::handle css_store_json = nb::none(),
        bool normalize_values = false,
        nb::handle base_url_obj = nb::none()) const {
        auto m = acquire_handle();
        auto d = doc.acquire_handle();
        std::string base_url = base_url_obj.is_none() ? std::string{} : extract_bytes_or_str(base_url_obj);
        PyCssInputs css;
        css.init(css_buffers,
#ifdef EIDOS_HAS_CSS_SIGNATURES
                 css_store, css_config,
#endif
                 css_store_json);
        eidos_extract_options_t opts = css.to_extract_options();
        opts.normalize_values = normalize_values;
        opts.base_url = base_url.empty() ? nullptr : base_url.c_str();
        char *raw = nullptr;
        {
            nb::gil_scoped_release release;
            raw = eidos_extract_tree_with_options(m.get(), d.get(), &opts);
        }
        return take_c_string(raw, "Tree extraction failed");
    }

    [[nodiscard]] std::string extract_html_with_diagnostics(
        nb::handle html_obj,
        const PyDiagConfig &diag_cfg = PyDiagConfig{},
        const std::vector<nb::object> &css_buffers = {},
#ifdef EIDOS_HAS_CSS_SIGNATURES
        const PyCssStore *css_store = nullptr,
        const PyCssConfig *css_config = nullptr,
#endif
        nb::handle css_store_json = nb::none()) const {
        auto m = acquire_handle();
        std::string html = extract_bytes_or_str(html_obj);
        const eidos_diag_config_t dcfg = diag_cfg.to_c();
        PyCssInputs css;
        css.init(css_buffers,
#ifdef EIDOS_HAS_CSS_SIGNATURES
                 css_store, css_config,
#endif
                 css_store_json);
        eidos_extract_options_t opts = css.to_extract_options(&dcfg);
        char *raw = nullptr;
        {
            nb::gil_scoped_release release;
            raw = eidos_extract_html_with_diag_options(m.get(), html.data(), html.size(), &opts);
        }
        return take_c_string(raw, "Diagnostic extraction failed");
    }

    [[nodiscard]] std::string extract_tree_with_diagnostics(
        const PyDocument &doc,
        const PyDiagConfig &diag_cfg = PyDiagConfig{},
        const std::vector<nb::object> &css_buffers = {},
#ifdef EIDOS_HAS_CSS_SIGNATURES
        const PyCssStore *css_store = nullptr,
        const PyCssConfig *css_config = nullptr,
#endif
        nb::handle css_store_json = nb::none()) const {
        auto m = acquire_handle();
        auto d = doc.acquire_handle();
        const eidos_diag_config_t dcfg = diag_cfg.to_c();
        PyCssInputs css;
        css.init(css_buffers,
#ifdef EIDOS_HAS_CSS_SIGNATURES
                 css_store, css_config,
#endif
                 css_store_json);
        eidos_extract_options_t opts = css.to_extract_options(&dcfg);
        char *raw = nullptr;
        {
            nb::gil_scoped_release release;
            raw = eidos_extract_tree_with_diag_options(m.get(), d.get(), &opts);
        }
        return take_c_string(raw, "Diagnostic tree extraction failed");
    }

    [[nodiscard]] PyModel bind_slots(nb::handle mapping_json_obj) const {
        auto m = acquire_handle();
        std::string mapping_json = extract_bytes_or_str(mapping_json_obj);
        eidos_model_t *bound = nullptr;
        {
            nb::gil_scoped_release release;
            bound = eidos_bind_slots(m.get(), mapping_json.data(), mapping_json.size());
        }
        return PyModel(UniqueModel(bound));
    }

    [[nodiscard]] std::string emit_template(eidos_template_dialect_t dialect = EIDOS_TEMPLATE_JINJA2) const {
        auto m = acquire_handle();
        char *raw = nullptr;
        {
            nb::gil_scoped_release release;
            raw = eidos_emit_template(m.get(), dialect);
        }
        return take_c_string(raw, "Template emission failed");
    }

    [[nodiscard]] std::string save_rules_json() const {
        auto m = acquire_handle();
        char *raw = nullptr;
        {
            nb::gil_scoped_release release;
            raw = eidos_save_rules_json(m.get());
        }
        return take_c_string(raw, "Rule serialization failed");
    }

    [[nodiscard]] std::string export_xsel2_spec() const {
        auto m = acquire_handle();
        char *raw = nullptr;
        {
            nb::gil_scoped_release release;
            raw = eidos_export_xsel2_spec(m.get());
        }
        return take_c_string(raw, "xsel2 export failed");
    }

    [[nodiscard]] std::string export_schema(eidos_schema_format_t format) const {
        auto m = acquire_handle();
        char *raw = nullptr;
        {
            nb::gil_scoped_release release;
            raw = eidos_export_schema(m.get(), format);
        }
        return take_c_string(raw, "Schema export failed or disabled");
    }

    [[nodiscard]] std::string inspect_html(nb::handle html_obj) const {
        auto m = acquire_handle();
        std::string html = extract_bytes_or_str(html_obj);
        char *raw = nullptr;
        {
            nb::gil_scoped_release release;
            raw = eidos_inspect_html(m.get(), html.data(), html.size(), nullptr);
        }
        return take_c_string(raw, "Inspect overlay failed or disabled");
    }

    [[nodiscard]] std::string inspect_tree(const PyDocument &doc) const {
        auto m = acquire_handle();
        auto d = doc.acquire_handle();
        char *raw = nullptr;
        {
            nb::gil_scoped_release release;
            raw = eidos_inspect_tree(m.get(), d.get(), nullptr);
        }
        return take_c_string(raw, "Inspect overlay failed or disabled");
    }

private:
    SharedHandle<eidos_model_t, ModelDeleter> model_;
};

} // namespace eidos_py
