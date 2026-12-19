#include "eidos.h"
#include "fuzz_common.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr size_t kHeaderBytes = 3u;
constexpr size_t kMaxDocs = 3u;

constexpr std::array<std::string_view, 18> kHtmlTokens = {
    "<div class=\"card\"><h2>Item</h2><span class=\"price\">$10.00</span></div>",
    "<ul><li>One</li><li>Two</li><li>Three</li></ul>",
    "<table><tr><td>A</td><td>1</td></tr><tr><td>B</td><td>2</td></tr></table>",
    "<dl><dt>Key</dt><dd>Val</dd><dt>K2</dt><dd>V2</dd></dl>",
    "<article><h3>Title</h3><a href=\"/p/1\">Link</a><p>$99.99</p></article>",
    "<head><title>Test</title><meta property=\"og:title\" content=\"X\"></head>",
    "<style>.card{display:flex;color:#333}.price{font-weight:bold}</style>",
    "<div class=\"a b c\">",
    "</div>",
    "<span data-id=\"123\" aria-label=\"x\">",
    "<!-- comment -->",
    "<script>var x=1;</script>",
    "<svg><path d=\"M0 0\"/></svg>",
    "\0",
    "R$ 1.234,56",
    "€99,90",
    "<div><div><div><div><div>deep</div></div></div></div></div>",
    "<div>unclosed",
};

constexpr std::array<std::string_view, 8> kSeedCssTokens = {
    ".card{display:flex;padding:8px}.price{color:#e00;font-weight:700}",
    ".item{margin:4px}.title{font-size:16px}",
    ".box{border:1px solid #ccc;display:grid}",
    "price",
    "title",
    "$10.00",
    "Item",
    "\0",
};

eidos_config_t make_config(
    uint8_t flags,
    uint8_t mode_byte,
    uint8_t edge_sel,
    std::vector<const char *> &wanted,
    std::vector<eidos_labeled_seed_t> &labeled,
    std::vector<const char *> &css_bufs,
    const std::vector<size_t> &css_lens) {
    eidos_config_t cfg = eidos_default_config();
    cfg.fit_mode = static_cast<eidos_fit_mode_t>(mode_byte % 4u);
    cfg.enable_wrapper_contraction = (flags & 0x01u) != 0u;
    cfg.enable_apted_alignment = (flags & 0x02u) != 0u;
    cfg.enable_disjunctive_schemas = (flags & 0x04u) != 0u;
    cfg.enable_unordered_sibling_alignment = (flags & 0x08u) != 0u;
    cfg.enable_robust_locators = (flags & 0x10u) != 0u;
    cfg.enable_sais_suffix_array = (flags & 0x20u) != 0u;
    cfg.enable_hdbscan_clustering = (flags & 0x40u) != 0u;
    cfg.enable_cetd_boilerplate_removal = (flags & 0x80u) != 0u;
    cfg.enable_multipage_exalg_trinity = (mode_byte & 0x10u) != 0u;
    cfg.enable_bipartite_slot_matching = (mode_byte & 0x20u) != 0u;
    cfg.enable_iterative_full_page = (mode_byte & 0x40u) != 0u;
    cfg.keep_all_attrs = (mode_byte & 0x80u) != 0u;

    cfg.similarity_threshold = eidos::fuzz::pick_boundary_float(edge_sel, 0.65f);
    cfg.min_slot_entropy = eidos::fuzz::pick_boundary_float(static_cast<uint8_t>(edge_sel >> 2), 0.05f);
    cfg.simhash_max_hamming = eidos::fuzz::pick_boundary_hamming(static_cast<uint8_t>(edge_sel >> 4));
    cfg.top_k_regions = 1u + (mode_byte % 3u);
    cfg.apted_max_nodes = (edge_sel & 0x80u) != 0u ? 16u : 64u;

    if (!wanted.empty()) {
        cfg.wanted_seeds = wanted.data();
        cfg.wanted_seeds_count = wanted.size();
    }
    if (!labeled.empty()) {
        cfg.labeled_seeds = labeled.data();
        cfg.labeled_seeds_count = labeled.size();
    }
    if (!css_bufs.empty()) {
        cfg.enable_css_canonicalization = true;
        cfg.css_buffers = css_bufs.data();
        cfg.css_lens = css_lens.data();
        cfg.css_buffers_count = css_bufs.size();
    }
    return cfg;
}

void check_fit_and_extract(
    const std::vector<std::string_view> &doc_views,
    const eidos_config_t &cfg,
    eidos_template_dialect_t dialect) {
    std::vector<const char *> ptrs;
    std::vector<size_t> lens;
    ptrs.reserve(doc_views.size());
    lens.reserve(doc_views.size());
    for (std::string_view dv : doc_views) {
        ptrs.push_back(dv.data());
        lens.push_back(dv.size());
    }

    eidos_model_t *m1 = eidos_fit_html(ptrs.data(), lens.data(), ptrs.size(), &cfg);
    if (m1 == nullptr) {
        eidos_model_t *m2 = eidos_fit_html(ptrs.data(), lens.data(), ptrs.size(), &cfg);
        if (m2 != nullptr) {
            eidos_free_model(m2);
            eidos::fuzz::assert_same_cstr(nullptr, "non-null", "fit_html_nullness");
        }
        return;
    }

    char *r1 = eidos_save_rules_json(m1);
    char *e1 = eidos_extract_html_json(m1, doc_views[0].data(), doc_views[0].size());
    char *t1 = eidos_emit_template(m1, dialect);

    eidos_model_t *m2 = eidos_fit_html(ptrs.data(), lens.data(), ptrs.size(), &cfg);
    if (m2 != nullptr) {
        char *r2 = eidos_save_rules_json(m2);
        char *e2 = eidos_extract_html_json(m2, doc_views[0].data(), doc_views[0].size());
        char *t2 = eidos_emit_template(m2, dialect);
        eidos::fuzz::assert_same_cstr(r1, r2, "save_rules_json");
        eidos::fuzz::assert_same_cstr(e1, e2, "extract_html_json");
        eidos::fuzz::assert_same_cstr(t1, t2, "emit_template");
        eidos_free_string(r2);
        eidos_free_string(e2);
        eidos_free_string(t2);
        eidos_free_model(m2);
    } else {
        eidos::fuzz::assert_same_cstr("non-null", nullptr, "fit_html_nullness");
    }

    eidos_free_string(r1);
    eidos_free_string(e1);
    eidos_free_string(t1);
    eidos_free_model(m1);
}

void check_distill(
    std::string_view html,
    uint8_t flags,
    uint8_t mode_byte,
    std::vector<const char *> &css_bufs,
    const std::vector<size_t> &css_lens) {
    eidos_distill_config_t dcfg = eidos_default_distill_config();
    dcfg.format = static_cast<eidos_distill_format_t>(mode_byte % 3u);
    dcfg.ignore_hashed_classes = (flags & 0x01u) != 0u;
    dcfg.enable_cetd_boilerplate_removal = (flags & 0x80u) != 0u;
    dcfg.max_output_bytes = 8u * 1024u;
    if (!css_bufs.empty()) {
        dcfg.enable_css_canonicalization = true;
        dcfg.css_buffers = css_bufs.data();
        dcfg.css_lens = css_lens.data();
        dcfg.css_buffers_count = css_bufs.size();
    }

    char *d1 = eidos_distill_html(html.data(), html.size(), &dcfg);
    char *d2 = eidos_distill_html(html.data(), html.size(), &dcfg);
    eidos::fuzz::assert_same_cstr(d1, d2, "distill_html");
    eidos_free_string(d1);
    eidos_free_string(d2);
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (data == nullptr || size <= kHeaderBytes || size > eidos::fuzz::kMaxFuzzInputSize) {
        return 0;
    }

    const uint8_t flags = data[0];
    const uint8_t mode_byte = data[1];
    const uint8_t edge_sel = data[2];

    const std::string_view body(reinterpret_cast<const char *>(data + kHeaderBytes), size - kHeaderBytes);
    std::string_view cursor = body;

    // Split on NUL into up to 3 HTML documents (supporting multi-page induction).
    std::vector<std::string_view> docs;
    while (!cursor.empty() && docs.size() < kMaxDocs) {
        std::string_view part = eidos::fuzz::consume_delimited(cursor, '\0');
        if (!part.empty()) {
            docs.push_back(part);
        }
    }
    if (docs.empty()) {
        return 0;
    }

    // Optional wanted_seeds / labeled_seeds / external CSS via mode bits.
    std::vector<const char *> wanted;
    std::string seed_val;
    std::vector<const char *> labeled_vals;
    std::vector<eidos_labeled_seed_t> labeled;
    std::vector<const char *> css_bufs;
    std::vector<size_t> css_lens;
    std::string css_storage;

    if ((edge_sel & 0x01u) != 0u && docs.size() >= 2u) {
        seed_val.assign(docs.back().substr(0, std::min<size_t>(docs.back().size(), 64u)));
        wanted.push_back(seed_val.c_str());
    }
    if ((edge_sel & 0x02u) != 0u && !seed_val.empty()) {
        labeled_vals.push_back(seed_val.c_str());
        eidos_labeled_seed_t ls{};
        ls.slot_name = "price";
        ls.values = labeled_vals.data();
        ls.values_count = labeled_vals.size();
        labeled.push_back(ls);
    }
    if ((edge_sel & 0x04u) != 0u && docs.size() >= 2u) {
        // Treat the last part as external CSS buffer when flagged.
        css_storage.assign(docs.back());
        css_bufs.push_back(css_storage.data());
        css_lens.push_back(css_storage.size());
        docs.pop_back();
    }

    const eidos_config_t cfg = make_config(flags, mode_byte, edge_sel, wanted, labeled, css_bufs, css_lens);
    const auto dialect = static_cast<eidos_template_dialect_t>(mode_byte % 2u);
    check_fit_and_extract(docs, cfg, dialect);
    check_distill(docs[0], flags, mode_byte, css_bufs, css_lens);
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
        kHeaderBytes, '\0', kMaxDocs,
        kHtmlTokens, kSeedCssTokens);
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
        kHeaderBytes, '\0', kMaxDocs);
}
#endif
