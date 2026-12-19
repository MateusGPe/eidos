#include <Document.h>
#include <catch2/catch_test_macros.hpp>

#include "eidos.h"
#include "eidos_css.h"

#include <cstring>
#include <string>

TEST_CASE("QA eidos_doc_api: null/empty parse and null destroy", "[qa][api][doc]") {
    eidos_doc_free(nullptr);
    CHECK(eidos_doc_parse_html(nullptr, 0) == nullptr);
    CHECK(eidos_doc_parse_html("", 0) == nullptr);

    const char *html = "<div>ok</div>";
    lq_document_t *doc = eidos_doc_parse_html(html, std::strlen(html));
    REQUIRE(doc != nullptr);
    eidos_doc_free(doc);
}

TEST_CASE("QA eidos_distill_api: distill_tree with null/default config and css buffers",
          "[qa][api][distill]") {
    CHECK(eidos_distill_tree(nullptr, nullptr) == nullptr);

    const char *html = "<html><body><ul><li>A</li><li>B</li><li>C</li></ul></body></html>";
    lq_document_t *doc = eidos_doc_parse_html(html, std::strlen(html));
    REQUIRE(doc != nullptr);

    char *out = eidos_distill_tree(doc, nullptr);
    REQUIRE(out != nullptr);
    CHECK(std::strlen(out) > 2);
    eidos_free_string(out);

    const char *css_bufs[1] = {".item { color: red; }"};
    const size_t css_lens[1] = {std::strlen(css_bufs[0])};
    eidos_distill_config_t cfg = eidos_default_distill_config();
    cfg.css_buffers = css_bufs;
    cfg.css_lens = css_lens;
    cfg.css_buffers_count = 1;
    char *out_css = eidos_distill_tree(doc, &cfg);
    REQUIRE(out_css != nullptr);
    CHECK(std::strlen(out_css) > 2);
    eidos_free_string(out_css);

    eidos_doc_free(doc);
}

TEST_CASE("QA eidos_model_api: eidos_inspect_tree and null/invalid guards",
          "[qa][api][model]") {
    const char *html =
        "<html><body><ul class='items'>"
        "<li class='item'><a href='/1'>One</a><span>$10</span></li>"
        "<li class='item'><a href='/2'>Two</a><span>$20</span></li>"
        "<li class='item'><a href='/3'>Three</a><span>$30</span></li>"
        "</ul></body></html>";
    const char *docs[1] = {html};
    const size_t lens[1] = {std::strlen(html)};
    eidos_config_t cfg = eidos_default_config();
    eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(model != nullptr);

    lq_document_t *doc = eidos_doc_parse_html(html, std::strlen(html));
    REQUIRE(doc != nullptr);

    CHECK(eidos_inspect_tree(nullptr, doc, nullptr) == nullptr);
    CHECK(eidos_inspect_tree(model, nullptr, nullptr) == nullptr);

    char *overlay = eidos_inspect_tree(model, doc, nullptr);
    REQUIRE(overlay != nullptr);
    CHECK(std::strstr(overlay, "<") != nullptr);
    eidos_free_string(overlay);

    eidos_extract_options_t opts = eidos_default_extract_options();
    char *extracted = eidos_extract_tree_with_diag_options(model, doc, &opts);
    REQUIRE(extracted != nullptr);
    CHECK(std::strstr(extracted, "records") != nullptr);
    eidos_free_string(extracted);

    // fit_html with null/empty entry mixed with valid doc
    const char *mixed_docs[2] = {nullptr, html};
    const size_t mixed_lens[2] = {0, std::strlen(html)};
    eidos_model_t *m2 = eidos_fit_html(mixed_docs, mixed_lens, 2, &cfg);
    REQUIRE(m2 != nullptr);
    eidos_free_model(m2);

    // fit_trees with null/empty entries mixed with valid doc
    lq_document_t *mixed_trees[2] = {nullptr, doc};
    eidos_model_t *m3 = eidos_fit_trees(mixed_trees, 2, &cfg);
    REQUIRE(m3 != nullptr);
    eidos_free_model(m3);

    // fit_html with css_store containing groups
    const char *css_arr[1] = {".item { display: flex; }"};
    const size_t css_len[1] = {std::strlen(css_arr[0])};
    eidos_css_store_t *store =
        eidos_css_analyze(css_arr, css_len, 1, docs, lens, 1, nullptr, nullptr);
    REQUIRE(store != nullptr);
    eidos_config_t css_cfg = eidos_default_config();
    css_cfg.css_store = store;
    eidos_model_t *m_css = eidos_fit_html(docs, lens, 1, &css_cfg);
    REQUIRE(m_css != nullptr);
    eidos_extract_options_t css_opts{};
    css_opts.css_store = store;
    char *ext_css = eidos_extract_tree_with_options(m_css, doc, &css_opts);
    REQUIRE(ext_css != nullptr);
    eidos_free_string(ext_css);
    eidos_free_model(m_css);
    eidos_css_store_free(store);

    eidos_doc_free(doc);
    eidos_free_model(model);
}

TEST_CASE("QA runtime_context: set_uint, null guards, locale presets, separators, and invalid bigrams",
          "[qa][context]") {
    CHECK_FALSE(eidos_context_set_uint(nullptr, "max_nodes", 100));
    CHECK_FALSE(eidos_context_set_float(nullptr, "min_score", 0.5f));
    CHECK_FALSE(eidos_context_set_list(nullptr, "k", nullptr, 0));
    CHECK_FALSE(eidos_context_add_list_item(nullptr, "k", "v"));
    CHECK_FALSE(eidos_context_set_map_entry(nullptr, "m", "k", "v"));

    eidos_context_t *ctx = eidos_context_create();
    REQUIRE(ctx != nullptr);

    CHECK_FALSE(eidos_context_set_uint(ctx, nullptr, 1));
    CHECK_FALSE(eidos_context_set_float(ctx, nullptr, 1.0f));
    CHECK_FALSE(eidos_context_set_list(ctx, nullptr, nullptr, 0));
    CHECK_FALSE(eidos_context_set_list(ctx, "ignored_tags", nullptr, 1));
    CHECK_FALSE(eidos_context_add_list_item(ctx, nullptr, "x"));
    CHECK_FALSE(eidos_context_add_list_item(ctx, "ignored_tags", nullptr));
    CHECK_FALSE(eidos_context_set_map_entry(ctx, nullptr, "k", "v"));
    CHECK_FALSE(eidos_context_set_map_entry(ctx, "m", nullptr, "v"));
    CHECK_FALSE(eidos_context_set_map_entry(ctx, "m", "k", nullptr));

    // Null element inside items array is safely skipped
    const char *items[2] = {"customclass", nullptr};
    CHECK(eidos_context_set_list(ctx, "generic_classes", items, 2));
    CHECK(eidos_context_set_uint(ctx, "css_min_hash_length", 10));
    CHECK(eidos_context_set_uint(ctx, "css_max_utility_length", 6));
    CHECK_FALSE(eidos_context_set_uint(ctx, "unknown_uint_key", 1));
    CHECK_FALSE(eidos_context_set_list(ctx, "unknown_list_key", items, 2));

    // Locale presets & separator combinations
    const char *presets[] = {
        R"({"locale":"it-it","decimal_separator":",","thousands_separator":"."})",
        R"({"locale":"fr-fr","thousands_separator":"space"})",
        R"({"locale":"en-us","thousands_separator":" "})",
        R"({"locale":"en-gb"})",
        R"({"locale":"ja-jp"})",
        R"({"locale":"pt-br","default_phone_country":"BR"})",
        R"({"css_semantic_bigrams":["a","12","AB","ok"],"currency_prefixes":[""]})",
    };
    for (const char *j : presets) {
        CHECK(eidos_context_load_json(ctx, j, std::strlen(j), false));
        char *saved = eidos_context_save_json(ctx);
        REQUIRE(saved != nullptr);
        CHECK(std::strlen(saved) > 2);
        eidos_free_string(saved);
    }

    eidos_context_free(ctx);
}

TEST_CASE("QA fit_full_page: modals, dialogs, hidden, display:none, toast, snackbar, and region collisions",
          "[qa][api][full_page]") {
    const char *html = R"(
    <html><body>
      <div aria-modal="true" class="popup"><div><p>M1</p></div><div><p>M2</p></div></div>
      <div role="dialog"><div><p>D1</p></div><div><p>D2</p></div></div>
      <div hidden><div><p>H1</p></div><div><p>H2</p></div></div>
      <div style="DISPLAY: NONE"><div><p>S1</p></div><div><p>S2</p></div></div>
      <div class="my-toast"><div><p>T1</p></div><div><p>T2</p></div></div>
      <div class="snackbar-wrap"><div><p>B1</p></div><div><p>B2</p></div></div>
      <section class="feed">
        <article class="post"><h3>One</h3><p>Alpha</p></article>
        <article class="post"><h3>Two</h3><p>Beta</p></article>
        <article class="post"><h3>Three</h3><p>Gamma</p></article>
      </section>
      <section>
        <div><span>X1</span><span>Y1</span></div>
        <div><span>X2</span><span>Y2</span></div>
        <div><span>X3</span><span>Y3</span></div>
      </section>
    </body></html>)";
    const char *docs[1] = {html};
    const size_t lens[1] = {std::strlen(html)};

    eidos_config_t cfg = eidos_default_config();
    cfg.enable_iterative_full_page = true;
    cfg.top_k_regions = 4;
    eidos_model_t *m = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(m != nullptr);

    char *out = eidos_extract_html_json(m, html, std::strlen(html));
    REQUIRE(out != nullptr);
    CHECK(std::strstr(out, "Alpha") != nullptr);
    eidos_free_string(out);
    eidos_free_model(m);
}
