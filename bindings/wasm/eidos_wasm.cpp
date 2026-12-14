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
using UniqueModel = std::unique_ptr<eidos_model_t, ModelDeleter>;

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

WasmModel fitHtmlBatch(const std::vector<std::string> &html_docs) {
    std::vector<const char *> ptrs;
    std::vector<size_t> lens;
    ptrs.reserve(html_docs.size());
    lens.reserve(html_docs.size());
    for (const auto &s : html_docs) {
        ptrs.push_back(s.data());
        lens.push_back(s.size());
    }
    const eidos_config_t cfg = eidos_default_config();
    return WasmModel(UniqueModel(eidos_fit_html(ptrs.data(), lens.data(), ptrs.size(), &cfg)));
}

} // namespace

EMSCRIPTEN_BINDINGS(eidos_wasm) {
    emscripten::register_vector<std::string>("StringList");
    emscripten::class_<WasmModel>("EidosModel")
        .function("extractHtmlJson", &WasmModel::extractHtmlJson)
        .function("emitTemplate", &WasmModel::emitTemplate)
        .function("saveRulesJson", &WasmModel::saveRulesJson)
        .function("exportXsel2Spec", &WasmModel::exportXsel2Spec);
    emscripten::function("fitHtmlBatch", &fitHtmlBatch);
}
