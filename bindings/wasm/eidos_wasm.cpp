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

    [[nodiscard]] std::string extractHtmlWithDiagnostics(const std::string &html) const {
        char *raw = eidos_extract_html_with_diag(model_.get(), html.data(), html.size(), nullptr);
        if (!raw) return "{\"records\":[],\"diagnostics\":{\"healthy\":false}}";
        std::string out(raw);
        eidos_free_string(raw);
        return out;
    }

    [[nodiscard]] WasmModel bindSlots(const std::string &mappingJson) const {
        return WasmModel(UniqueModel(eidos_bind_slots(model_.get(), mappingJson.data(), mappingJson.size())));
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

std::string distillHtmlWithCss(
    const std::string &html,
    const std::string &format,
    const std::vector<std::string> &css_buffers,
    bool enable_css_canonicalization,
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
    cfg.css_buffers = css_ptrs.empty() ? nullptr : css_ptrs.data();
    cfg.css_lens = css_lens.empty() ? nullptr : css_lens.data();
    cfg.css_buffers_count = css_ptrs.size();
    char *raw = eidos_distill_html(html.data(), html.size(), &cfg);
    if (!raw) return {};
    std::string out(raw);
    eidos_free_string(raw);
    return out;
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
        .function("extractHtmlWithDiagnostics", &WasmModel::extractHtmlWithDiagnostics)
        .function("bindSlots", &WasmModel::bindSlots, emscripten::return_value_policy::take_ownership())
        .function("emitTemplate", &WasmModel::emitTemplate)
        .function("saveRulesJson", &WasmModel::saveRulesJson)
        .function("exportXsel2Spec", &WasmModel::exportXsel2Spec);
    emscripten::function("fitHtmlBatch", &fitHtmlBatch, emscripten::return_value_policy::take_ownership());
    emscripten::function("fitHtmlBatchWithContext", &fitHtmlBatchWithContext, emscripten::allow_raw_pointers(), emscripten::return_value_policy::take_ownership());
    emscripten::function("fitHtmlBatchWithCss", &fitHtmlBatchWithCss, emscripten::allow_raw_pointers(), emscripten::return_value_policy::take_ownership());
    emscripten::function("fitHtmlBatchFullPage", &fitHtmlBatchFullPage, emscripten::allow_raw_pointers(), emscripten::return_value_policy::take_ownership());
    emscripten::function("distillHtml", &distillHtml);
    emscripten::function("distillHtmlWithContext", &distillHtmlWithContext, emscripten::allow_raw_pointers());
    emscripten::function("distillHtmlWithCss", &distillHtmlWithCss, emscripten::allow_raw_pointers());
    emscripten::function("availableToolkits", &availableToolkits);
    emscripten::function("availableLanguages", &availableLanguages);
}
