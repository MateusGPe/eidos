#include "eidos_css.h"
#include "fuzz_common.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (data == nullptr || size == 0 || size > eidos::fuzz::kMaxFuzzInputSize) {
        return 0;
    }

    eidos::fuzz::FuzzedInput in(data, size);
    const uint8_t flags = in.consume_byte();
    const std::string_view css = in.consume_delimited('\0');
    const std::string_view html = in.remaining();

    // Exercise JSON import directly on fuzzed bytes.
    if ((flags & 0x01u) != 0u) {
        eidos_css_store_t *imp = eidos_css_import_json(css.data(), css.size());
        if (imp != nullptr) {
            char *reexp = eidos_css_export_json(imp);
            eidos_css_free_string(reexp);
            eidos_css_store_free(imp);
        }
    }

    eidos_css_config_t cfg = eidos_css_default_config();
    cfg.include_inline_styles = (flags & 0x02u) != 0u;
    cfg.detect_minified = (flags & 0x04u) != 0u;
    cfg.resolve_local_links = false;

    const char *css_bufs[1] = {css.data()};
    const size_t css_lens[1] = {css.size()};
    const char *html_bufs[1] = {html.data()};
    const size_t html_lens[1] = {html.size()};

    eidos_css_store_t *s1 = eidos_css_analyze(
        css_bufs, css_lens, css.empty() ? 0u : 1u,
        html_bufs, html_lens, html.empty() ? 0u : 1u,
        nullptr, &cfg);
    eidos_css_store_t *s2 = eidos_css_analyze(
        css_bufs, css_lens, css.empty() ? 0u : 1u,
        html_bufs, html_lens, html.empty() ? 0u : 1u,
        nullptr, &cfg);

    if (s1 != nullptr && s2 != nullptr) {
        char *j1 = eidos_css_export_json(s1);
        char *j2 = eidos_css_export_json(s2);
        eidos::fuzz::assert_same_cstr(j1, j2, "css_export_json");

        if (j1 != nullptr) {
            eidos_css_store_t *rt = eidos_css_import_json(j1, std::strlen(j1));
            if (rt != nullptr) {
                char *match = eidos_css_match_json(s1, rt, cfg.min_prop_jaccard, cfg.max_simhash_hamming);
                eidos_css_free_string(match);
                eidos_css_store_free(rt);
            }
        }

        eidos_css_free_string(j1);
        eidos_css_free_string(j2);
    } else if ((s1 == nullptr) != (s2 == nullptr)) {
        eidos::fuzz::assert_same_cstr(
            s1 ? "non-null" : nullptr,
            s2 ? "non-null" : nullptr,
            "css_analyze_nullness");
    }

    if (s1 != nullptr) {
        eidos_css_store_free(s1);
    }
    if (s2 != nullptr) {
        eidos_css_store_free(s2);
    }
    return 0;
}
