#include "eidos_css.h"
#include "eidos_css.hpp"

#include "common/c_str_utils.hpp"
#include "css/css_internal.hpp"

#include <jsoncons/json.hpp>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

extern "C" {

eidos_css_config_t eidos_css_default_config(void) {
    eidos_css_config_t cfg{};
    cfg.min_prop_jaccard = 0.75f;
    cfg.max_simhash_hamming = 14;
    cfg.include_inline_styles = true;
    cfg.resolve_local_links = false;
    cfg.base_dir = nullptr;
    cfg.detect_minified = true;
    return cfg;
}

eidos_css_store_t *eidos_css_analyze(
    const char **css_buffers,
    const size_t *css_lens,
    size_t css_count,
    const char **html_docs,
    const size_t *html_lens,
    size_t html_count,
    const eidos_css_store_t *reference_store,
    const eidos_css_config_t *cfg) {
    if ((css_count > 0 && css_buffers == nullptr) ||
        (html_count > 0 && html_docs == nullptr)) {
        return nullptr;
    }
    try {
        std::vector<std::string_view> css_views;
        css_views.reserve(css_count);
        for (size_t i = 0; i < css_count; ++i) {
            if (css_buffers && css_buffers[i]) {
                const size_t len = (css_lens != nullptr) ? css_lens[i] : std::strlen(css_buffers[i]);
                css_views.emplace_back(css_buffers[i], len);
            }
        }

        std::vector<std::string_view> html_views;
        html_views.reserve(html_count);
        for (size_t i = 0; i < html_count; ++i) {
            if (html_docs && html_docs[i]) {
                const size_t len = (html_lens != nullptr) ? html_lens[i] : std::strlen(html_docs[i]);
                html_views.emplace_back(html_docs[i], len);
            }
        }

        eidos::css::CssAnalyzeConfig cpp_cfg;
        if (cfg != nullptr) {
            cpp_cfg.min_prop_jaccard = cfg->min_prop_jaccard;
            cpp_cfg.max_simhash_hamming = cfg->max_simhash_hamming;
            cpp_cfg.include_inline_styles = cfg->include_inline_styles;
            cpp_cfg.resolve_local_links = cfg->resolve_local_links;
            if (cfg->base_dir != nullptr) {
                cpp_cfg.base_dir = cfg->base_dir;
            }
            cpp_cfg.detect_minified = cfg->detect_minified;
        }

        auto *out = new eidos_css_store();
        out->impl = eidos::css::analyze_css_and_html(
            css_views,
            html_views,
            reference_store ? &reference_store->impl : nullptr,
            cpp_cfg);
        return out;
    } catch (...) {
        return nullptr;
    }
}

char *eidos_css_export_json(const eidos_css_store_t *store) {
    if (store == nullptr) return nullptr;
    try {
        return eidos::common::dup_cstr(eidos::css::export_signatures_json(store->impl));
    } catch (...) {
        return nullptr;
    }
}

eidos_css_store_t *eidos_css_import_json(const char *json, size_t len) {
    if (json == nullptr) return nullptr;
    try {
        const size_t actual_len = (len > 0) ? len : std::strlen(json);
        if (actual_len == 0) return nullptr;
        auto *out = new eidos_css_store();
        if (!eidos::css::import_signatures_json(std::string_view(json, actual_len), out->impl)) {
            delete out;
            return nullptr;
        }
        return out;
    } catch (...) {
        return nullptr;
    }
}

char *eidos_css_match_json(
    const eidos_css_store_t *observed,
    const eidos_css_store_t *reference,
    float min_prop_jaccard,
    uint8_t max_simhash_hamming) {
    if (observed == nullptr || reference == nullptr) return nullptr;
    try {
        const auto matched = eidos::css::match_classes_to_groups(
            observed->impl, reference->impl, min_prop_jaccard, max_simhash_hamming);
        std::vector<std::string> sorted_keys;
        sorted_keys.reserve(matched.size());
        for (const auto &[k, _] : matched) {
            sorted_keys.push_back(k);
        }
        std::sort(sorted_keys.begin(), sorted_keys.end());

        jsoncons::json obj = jsoncons::json::object();
        for (const auto &k : sorted_keys) {
            obj[k] = matched.at(k);
        }
        std::string out;
        obj.dump_pretty(out);
        out.push_back('\n');
        return eidos::common::dup_cstr(out);
    } catch (...) {
        return nullptr;
    }
}

void eidos_css_free_string(char *s) {
    std::free(s);
}

void eidos_css_store_free(eidos_css_store_t *store) {
    delete store;
}

} // extern "C"
