#include "eidos.h"

#include <nanobind/nanobind.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/vector.h>

#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace nb = nanobind;

namespace {

struct ModelDeleter {
    void operator()(eidos_model_t *m) const noexcept { eidos_free_model(m); }
};
using UniqueModel = std::unique_ptr<eidos_model_t, ModelDeleter>;

class PyModel {
public:
    explicit PyModel(UniqueModel model) : model_(std::move(model)) {
        if (!model_) {
            throw std::runtime_error("Invalid eidos model");
        }
    }

    [[nodiscard]] std::string extract_html_json(const std::string &html) const {
        char *raw = eidos_extract_html_json(model_.get(), html.data(), html.size());
        if (!raw) throw std::runtime_error("Extraction failed");
        std::string out(raw);
        eidos_free_string(raw);
        return out;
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
                 const std::vector<std::string> &wanted_seeds) {
    eidos_config_t cfg = eidos_default_config();
    cfg.similarity_threshold = similarity_threshold;
    cfg.simhash_max_hamming = simhash_max_hamming;
    cfg.ignore_hashed_classes = ignore_hashed_classes;
    cfg.min_slot_entropy = min_slot_entropy;

    std::vector<const char *> seed_ptrs;
    seed_ptrs.reserve(wanted_seeds.size());
    for (const auto &s : wanted_seeds) seed_ptrs.push_back(s.c_str());
    cfg.wanted_seeds = seed_ptrs.empty() ? nullptr : seed_ptrs.data();
    cfg.wanted_seeds_count = seed_ptrs.size();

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

PyModel load_rules_json(const std::string &rules_json) {
    return PyModel(UniqueModel(eidos_load_rules_json(rules_json.data(), rules_json.size())));
}

} // namespace

NB_MODULE(eidos_py, m) {
    m.doc() = "Deterministic HTML Template Induction & Structured Extraction Engine";

    nb::class_<PyModel>(m, "Model")
        .def("extract_html_json", &PyModel::extract_html_json, nb::arg("html"))
        .def("emit_template", &PyModel::emit_template, nb::arg("dialect") = "jinja2")
        .def("save_rules_json", &PyModel::save_rules_json)
        .def("export_xsel2_spec", &PyModel::export_xsel2_spec);

    m.def("fit_html", &fit_html,
          nb::arg("html_docs"),
          nb::arg("similarity_threshold") = 0.65f,
          nb::arg("simhash_max_hamming") = 12,
          nb::arg("ignore_hashed_classes") = true,
          nb::arg("min_slot_entropy") = 0.05f,
          nb::arg("wanted_seeds") = std::vector<std::string>{});
    m.def("load_rules_json", &load_rules_json, nb::arg("rules_json"));
}
