#include "eidos_css.h"
#include "fuzz_common.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

namespace {

constexpr size_t kHeaderBytes = 2u;
constexpr size_t kMaxParts = 4u; // [css_or_json_1]\0[css_2]\0[html_1]\0[html_2]

constexpr std::array<std::string_view, 14> kCssTokens = {
    ".card{display:flex;padding:8px 12px;border:1px solid #ddd}",
    ".price{color:#e00!important;font-weight:700;font-size:1.25rem}",
    ".btn:hover,.btn:focus{background:var(--primary,#0070f3)}",
    "@media (max-width:768px){.card{flex-direction:column}}",
    ".grid{display:grid;grid-template-columns:repeat(3,1fr);gap:16px}",
    "/* comment */ .a{margin:0 auto!important}",
    ".x123abc{color:rgba(0,0,0,0.5)}",
    R"({"schema_version":1,"signatures":[{"class_name":"card","declarations":[{"property":"display","value":"flex"}]}],"groups":[]})",
    "body{font-family:\"Helvetica Neue\",Arial,sans-serif}",
    ".bad{color:;display:}",
    ".unclosed{padding:4px",
    ":root{--primary:#00f}",
    ".a > .b + .c ~ .d{z-index:2147483647}",
    "@supports(display:grid){.g{display:grid}}",
};

constexpr std::array<std::string_view, 8> kHtmlTokens = {
    "<div class=\"card\"><span class=\"price\">$10</span></div>",
    "<div class=\"x123abc\"><p class=\"title\">Hi</p></div>",
    "<section class=\"grid\"><article class=\"card\">A</article></section>",
    "<a class=\"btn\" href=\"#\">Go</a>",
    "<style>.inline{display:block;color:#111}</style><div class=\"inline\">x</div>",
    "<div class=\"a b c\"><span>y</span></div>",
    "<div style=\"color:red\">z</div>",
    "",
};

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (data == nullptr || size <= kHeaderBytes || size > eidos::fuzz::kMaxFuzzInputSize) {
        return 0;
    }

    const uint8_t flags = data[0];
    const uint8_t edge_sel = data[1];

    std::string_view cursor(reinterpret_cast<const char *>(data + kHeaderBytes), size - kHeaderBytes);
    const std::string_view css1 = eidos::fuzz::consume_delimited(cursor, '\0');
    const std::string_view css2 = eidos::fuzz::consume_delimited(cursor, '\0');
    const std::string_view html1 = eidos::fuzz::consume_delimited(cursor, '\0');
    const std::string_view html2 = cursor;

    // Exercise JSON import directly on fuzzed bytes.
    if ((flags & 0x01u) != 0u) {
        eidos_css_store_t *imp = eidos_css_import_json(css1.data(), css1.size());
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
    cfg.min_prop_jaccard = eidos::fuzz::pick_boundary_float(edge_sel, 0.75f);
    cfg.max_simhash_hamming = eidos::fuzz::pick_boundary_hamming(static_cast<uint8_t>(edge_sel >> 2));

    const char *css_bufs1[1] = {css1.data()};
    const size_t css_lens1[1] = {css1.size()};
    const char *html_bufs1[1] = {html1.data()};
    const size_t html_lens1[1] = {html1.size()};

    eidos_css_store_t *s1 = eidos_css_analyze(
        css_bufs1, css_lens1, css1.empty() ? 0u : 1u,
        html_bufs1, html_lens1, html1.empty() ? 0u : 1u,
        nullptr, &cfg);
    eidos_css_store_t *s1_check = eidos_css_analyze(
        css_bufs1, css_lens1, css1.empty() ? 0u : 1u,
        html_bufs1, html_lens1, html1.empty() ? 0u : 1u,
        nullptr, &cfg);

    if (s1 != nullptr && s1_check != nullptr) {
        char *j1 = eidos_css_export_json(s1);
        char *j2 = eidos_css_export_json(s1_check);
        eidos::fuzz::assert_same_cstr(j1, j2, "css_export_json");

        // Build a second distinct CSS store to exercise real cross-store matching.
        const std::string_view ref_css = css2.empty() ? css1 : css2;
        const std::string_view ref_html = html2.empty() ? html1 : html2;
        const char *css_bufs2[1] = {ref_css.data()};
        const size_t css_lens2[1] = {ref_css.size()};
        const char *html_bufs2[1] = {ref_html.data()};
        const size_t html_lens2[1] = {ref_html.size()};

        eidos_css_store_t *s2 = eidos_css_analyze(
            css_bufs2, css_lens2, ref_css.empty() ? 0u : 1u,
            html_bufs2, html_lens2, ref_html.empty() ? 0u : 1u,
            s1, &cfg);
        if (s2 != nullptr) {
            char *match = eidos_css_match_json(s2, s1, cfg.min_prop_jaccard, cfg.max_simhash_hamming);
            eidos_css_free_string(match);
            eidos_css_store_free(s2);
        }

        if (j1 != nullptr) {
            eidos_css_store_t *rt = eidos_css_import_json(j1, std::strlen(j1));
            if (rt != nullptr) {
                char *rt_match = eidos_css_match_json(s1, rt, cfg.min_prop_jaccard, cfg.max_simhash_hamming);
                eidos_css_free_string(rt_match);
                eidos_css_store_free(rt);
            }
        }

        eidos_css_free_string(j1);
        eidos_css_free_string(j2);
    } else if ((s1 == nullptr) != (s1_check == nullptr)) {
        eidos::fuzz::assert_same_cstr(
            s1 ? "non-null" : nullptr,
            s1_check ? "non-null" : nullptr,
            "css_analyze_nullness");
    }

    if (s1 != nullptr) eidos_css_store_free(s1);
    if (s1_check != nullptr) eidos_css_store_free(s1_check);
    return 0;
}

#if defined(EIDOS_FUZZ_LIBFUZZER)
extern "C" size_t LLVMFuzzerCustomMutator(
    uint8_t *data,
    size_t size,
    size_t max_size,
    unsigned int seed) {
    return eidos::fuzz::custom_mutate_delimited(
        data, size, max_size, seed,
        kHeaderBytes, '\0', kMaxParts,
        kCssTokens, kHtmlTokens);
}

extern "C" size_t LLVMFuzzerCustomCrossOver(
    const uint8_t *data1,
    size_t size1,
    const uint8_t *data2,
    size_t size2,
    uint8_t *out,
    size_t max_out_size,
    unsigned int seed) {
    return eidos::fuzz::custom_crossover_delimited(
        data1, size1, data2, size2, out, max_out_size, seed,
        kHeaderBytes, '\0', kMaxParts);
}
#endif
