#include <catch2/catch_test_macros.hpp>

#include "eidos.h"
#include "eidos_lxq.hpp"
#if defined(LXQ_BACKEND_LEXBOR) || defined(EIDOS_HAS_CSS_SIGNATURES)
#include "eidos_css.h"
#endif

#include <atomic>
#include <barrier>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

struct ModelDeleter {
    void operator()(eidos_model_t *m) const noexcept { eidos_free_model(m); }
};
struct DocDeleter {
    void operator()(lq_document_t *d) const noexcept { eidos_doc_free(d); }
};
struct CtxDeleter {
    void operator()(eidos_context_t *c) const noexcept { eidos_context_free(c); }
};
struct StrDeleter {
    void operator()(char *s) const noexcept { eidos_free_string(s); }
};

using UniqueModel = std::unique_ptr<eidos_model_t, ModelDeleter>;
using UniqueDoc = std::unique_ptr<lq_document_t, DocDeleter>;
using UniqueCtx = std::unique_ptr<eidos_context_t, CtxDeleter>;
using UniqueCStr = std::unique_ptr<char, StrDeleter>;

#if defined(LXQ_BACKEND_LEXBOR) || defined(EIDOS_HAS_CSS_SIGNATURES)
struct CssStoreDeleter {
    void operator()(eidos_css_store_t *s) const noexcept { eidos_css_store_free(s); }
};
struct CssStrDeleter {
    void operator()(char *s) const noexcept { eidos_css_free_string(s); }
};
using UniqueCssStore = std::unique_ptr<eidos_css_store_t, CssStoreDeleter>;
using UniqueCssStr = std::unique_ptr<char, CssStrDeleter>;
#endif

constexpr const char *kHtml1 = R"(
<html><body>
  <ul class="products">
    <li class="item"><span class="name">Widget A</span><span class="price">$10.00</span></li>
    <li class="item"><span class="name">Widget B</span><span class="price">$20.00</span></li>
    <li class="item"><span class="name">Widget C</span><span class="price">$30.00</span></li>
  </ul>
</body></html>
)";

constexpr const char *kHtml2 = R"(
<html><body>
  <ul class="products">
    <li class="item"><span class="name">Gadget X</span><span class="price">$15.00</span></li>
    <li class="item"><span class="name">Gadget Y</span><span class="price">$25.00</span></li>
    <li class="item"><span class="name">Gadget Z</span><span class="price">$35.00</span></li>
  </ul>
</body></html>
)";

std::string take_str(char *raw) {
    UniqueCStr guard(raw);
    REQUIRE(guard != nullptr);
    return std::string(guard.get());
}

UniqueModel fit_sample_model() {
    const char *docs[] = {kHtml1, kHtml2};
    const size_t lens[] = {std::strlen(kHtml1), std::strlen(kHtml2)};
    eidos_config_t cfg = eidos_default_config();
    cfg.fit_mode = EIDOS_FIT_MODE_LIST;
    UniqueModel model(eidos_fit_html(docs, lens, 2, &cfg));
    REQUIRE(model != nullptr);
    return model;
}

} // namespace

TEST_CASE("RAII unique_ptr deleters handle null move and exception unwinding", "[raii]") {
    {
        UniqueModel null_model(nullptr);
        UniqueDoc null_doc(nullptr);
        UniqueCtx null_ctx(nullptr);
        UniqueCStr null_str(nullptr);
        REQUIRE(null_model == nullptr);
        REQUIRE(null_doc == nullptr);
        REQUIRE(null_ctx == nullptr);
        REQUIRE(null_str == nullptr);
    }

    bool threw = false;
    try {
        UniqueDoc doc(eidos_doc_parse_html(kHtml1, std::strlen(kHtml1)));
        REQUIRE(doc != nullptr);
        UniqueDoc moved_doc = std::move(doc);
        REQUIRE(doc == nullptr);
        REQUIRE(moved_doc != nullptr);

        UniqueModel model = fit_sample_model();
        UniqueModel moved_model;
        moved_model = std::move(model);
        REQUIRE(model == nullptr);
        REQUIRE(moved_model != nullptr);

        UniqueCtx ctx(eidos_context_create());
        REQUIRE(ctx != nullptr);
        UniqueCStr json(eidos_extract_tree_json(moved_model.get(), moved_doc.get()));
        REQUIRE(json != nullptr);

        throw std::runtime_error("forced unwind");
    } catch (const std::runtime_error &) {
        threw = true;
    }
    REQUIRE(threw);

    Document raw_doc;
    REQUIRE(raw_doc.parseMemory(std::string_view(kHtml1, std::strlen(kHtml1))));
    eidos::LxqDocumentRef ref(raw_doc);
    REQUIRE(ref.get() != nullptr);
    const lq_document_t *c_ref = ref;
    REQUIRE(c_ref == ref.get());
}

TEST_CASE("Multithreaded shared Model and Document operations are deterministic", "[multithread]") {
    UniqueModel model = fit_sample_model();
    UniqueDoc doc(eidos_doc_parse_html(kHtml1, std::strlen(kHtml1)));
    REQUIRE(doc != nullptr);

    const std::string expected_html = take_str(eidos_extract_html_json(model.get(), kHtml1, std::strlen(kHtml1)));
    const std::string expected_tree = take_str(eidos_extract_tree_json(model.get(), doc.get()));
    const std::string expected_rules = take_str(eidos_save_rules_json(model.get()));
    const std::string expected_tpl = take_str(eidos_emit_template(model.get(), EIDOS_TEMPLATE_JINJA2));
    const std::string expected_xsel = take_str(eidos_export_xsel2_spec(model.get()));

    const eidos_diag_config_t dcfg = eidos_default_diag_config();
    const std::string expected_diag =
        take_str(eidos_extract_tree_with_diag(model.get(), doc.get(), &dcfg));

    constexpr int kThreads = 8;
    constexpr int kIters = 12;
    std::barrier start_gate(kThreads);
    std::atomic<int> failures{0};
    std::vector<std::thread> workers;
    workers.reserve(kThreads);

    for (int t = 0; t < kThreads; ++t) {
        workers.emplace_back([&]() {
            start_gate.arrive_and_wait();
            for (int i = 0; i < kIters; ++i) {
                UniqueCStr h(eidos_extract_html_json(model.get(), kHtml1, std::strlen(kHtml1)));
                UniqueCStr tr(eidos_extract_tree_json(model.get(), doc.get()));
                UniqueCStr r(eidos_save_rules_json(model.get()));
                UniqueCStr tpl(eidos_emit_template(model.get(), EIDOS_TEMPLATE_JINJA2));
                UniqueCStr xs(eidos_export_xsel2_spec(model.get()));
                UniqueCStr dg(eidos_extract_tree_with_diag(model.get(), doc.get(), &dcfg));
                if (!h || !tr || !r || !tpl || !xs || !dg ||
                    expected_html != h.get() || expected_tree != tr.get() ||
                    expected_rules != r.get() || expected_tpl != tpl.get() ||
                    expected_xsel != xs.get() || expected_diag != dg.get()) {
                    failures.fetch_add(1, std::memory_order_relaxed);
                }
            }
        });
    }
    for (auto &w : workers) {
        w.join();
    }
    REQUIRE(failures.load() == 0);
}

TEST_CASE("Multithreaded independent parse fit and distill are deterministic", "[multithread]") {
    UniqueModel baseline = fit_sample_model();
    const std::string expected_rules = take_str(eidos_save_rules_json(baseline.get()));
    const eidos_distill_config_t dcfg = eidos_default_distill_config();
    const std::string expected_distill =
        take_str(eidos_distill_html(kHtml1, std::strlen(kHtml1), &dcfg));

    constexpr int kThreads = 8;
    constexpr int kIters = 6;
    std::barrier start_gate(kThreads);
    std::atomic<int> failures{0};
    std::vector<std::thread> workers;
    workers.reserve(kThreads);

    for (int t = 0; t < kThreads; ++t) {
        workers.emplace_back([&]() {
            start_gate.arrive_and_wait();
            for (int i = 0; i < kIters; ++i) {
                UniqueDoc d1(eidos_doc_parse_html(kHtml1, std::strlen(kHtml1)));
                UniqueDoc d2(eidos_doc_parse_html(kHtml2, std::strlen(kHtml2)));
                if (!d1 || !d2) {
                    failures.fetch_add(1, std::memory_order_relaxed);
                    continue;
                }
                const lq_document_t *ptrs[] = {d1.get(), d2.get()};
                eidos_config_t cfg = eidos_default_config();
                cfg.fit_mode = EIDOS_FIT_MODE_LIST;
                UniqueModel m(eidos_fit_trees(ptrs, 2, &cfg));
                if (!m) {
                    failures.fetch_add(1, std::memory_order_relaxed);
                    continue;
                }
                UniqueCStr rules(eidos_save_rules_json(m.get()));
                UniqueCStr dist(eidos_distill_tree(d1.get(), &dcfg));
                if (!rules || !dist ||
                    expected_rules != rules.get() || expected_distill != dist.get()) {
                    failures.fetch_add(1, std::memory_order_relaxed);
                }
            }
        });
    }
    for (auto &w : workers) {
        w.join();
    }
    REQUIRE(failures.load() == 0);
}

TEST_CASE("Multithreaded RuntimeContext concurrent writers and fit readers", "[multithread][context]") {
    UniqueCtx ctx(eidos_context_create());
    REQUIRE(ctx != nullptr);

    constexpr int kWriters = 3;
    constexpr int kReaders = 4;
    std::atomic<bool> stop{false};
    std::atomic<int> failures{0};
    std::barrier start_gate(kWriters + kReaders);

    std::vector<std::thread> threads;
    threads.reserve(kWriters + kReaders);

    for (int w = 0; w < kWriters; ++w) {
        threads.emplace_back([&, w]() {
            start_gate.arrive_and_wait();
            for (int i = 0; i < 40; ++i) {
                const char *items_a[] = {"$", "EUR"};
                const char *items_b[] = {"$", "GBP", "CHF"};
                bool ok = true;
                if ((i + w) % 2 == 0) {
                    ok &= eidos_context_set_list(ctx.get(), "currency_prefixes", items_a, 2);
                    ok &= eidos_context_set_float(ctx.get(), "type_inference_min_ratio", 0.75f);
                } else {
                    ok &= eidos_context_set_list(ctx.get(), "currency_prefixes", items_b, 3);
                    ok &= eidos_context_add_list_item(ctx.get(), "currency_prefixes", "JPY");
                    ok &= eidos_context_set_map_entry(ctx.get(), "tag_slot_names", "h1", "heading");
                }
                if (i % 15 == 14) {
                    const char *patch = R"({"type_inference_min_ratio":0.75})";
                    ok &= eidos_context_load_json(ctx.get(), patch, std::strlen(patch), true);
                }
                if (!ok) {
                    failures.fetch_add(1, std::memory_order_relaxed);
                }
            }
        });
    }

    for (int r = 0; r < kReaders; ++r) {
        threads.emplace_back([&]() {
            start_gate.arrive_and_wait();
            const char *docs[] = {kHtml1, kHtml2};
            const size_t lens[] = {std::strlen(kHtml1), std::strlen(kHtml2)};
            while (!stop.load(std::memory_order_relaxed)) {
                UniqueCStr saved(eidos_context_save_json(ctx.get()));
                if (!saved) {
                    failures.fetch_add(1, std::memory_order_relaxed);
                }
                eidos_config_t cfg = eidos_default_config();
                cfg.fit_mode = EIDOS_FIT_MODE_LIST;
                cfg.context = ctx.get();
                UniqueModel m(eidos_fit_html(docs, lens, 2, &cfg));
                if (!m) {
                    failures.fetch_add(1, std::memory_order_relaxed);
                }
            }
        });
    }

    for (int w = 0; w < kWriters; ++w) {
        threads[static_cast<size_t>(w)].join();
    }
    stop.store(true, std::memory_order_relaxed);
    for (int r = 0; r < kReaders; ++r) {
        threads[static_cast<size_t>(kWriters + r)].join();
    }
    REQUIRE(failures.load() == 0);
}

#if defined(LXQ_BACKEND_LEXBOR) || defined(EIDOS_HAS_CSS_SIGNATURES)
TEST_CASE("Multithreaded CSS signature analysis and matching", "[multithread][css]") {
    const char *css = ".a1b2c3 { color: red; font-weight: bold; } .x9y8z7 { font-size: 12px; }";
    const char *html =
        "<html><body><ul class=\"p\"><li class=\"a1b2c3\">One</li>"
        "<li class=\"a1b2c3\">Two</li></ul></body></html>";
    const char *css_bufs[] = {css};
    const size_t css_lens[] = {std::strlen(css)};
    const char *html_bufs[] = {html};
    const size_t html_lens[] = {std::strlen(html)};
    const eidos_css_config_t ccfg = eidos_css_default_config();

    UniqueCssStore ref_store(
        eidos_css_analyze(css_bufs, css_lens, 1, html_bufs, html_lens, 1, nullptr, &ccfg));
    REQUIRE(ref_store != nullptr);

    UniqueCssStr ref_json(eidos_css_export_json(ref_store.get()));
    REQUIRE(ref_json != nullptr);
    const std::string expected_export(ref_json.get());
    UniqueCssStr ref_match(eidos_css_match_json(ref_store.get(), ref_store.get(), 0.75f, 14));
    REQUIRE(ref_match != nullptr);
    const std::string expected_match(ref_match.get());

    constexpr int kThreads = 6;
    constexpr int kIters = 10;
    std::barrier start_gate(kThreads);
    std::atomic<int> failures{0};
    std::vector<std::thread> workers;
    workers.reserve(kThreads);

    for (int t = 0; t < kThreads; ++t) {
        workers.emplace_back([&]() {
            start_gate.arrive_and_wait();
            for (int i = 0; i < kIters; ++i) {
                UniqueCssStr exp(eidos_css_export_json(ref_store.get()));
                UniqueCssStr mtc(eidos_css_match_json(ref_store.get(), ref_store.get(), 0.75f, 14));
                UniqueCssStore imp(
                    eidos_css_import_json(expected_export.data(), expected_export.size()));
                UniqueCssStore ana(eidos_css_analyze(
                    css_bufs, css_lens, 1, html_bufs, html_lens, 1, ref_store.get(), &ccfg));
                if (!exp || !mtc || !imp || !ana ||
                    expected_export != exp.get() || expected_match != mtc.get()) {
                    failures.fetch_add(1, std::memory_order_relaxed);
                }
            }
        });
    }
    for (auto &w : workers) {
        w.join();
    }
    REQUIRE(failures.load() == 0);
}
#endif
