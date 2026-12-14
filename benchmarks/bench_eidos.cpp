#include "eidos.h"
#include "eidos_lxq.hpp"
#include <Document.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <new>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#else
#include <sys/resource.h>
#endif

namespace {

std::atomic<uint64_t> g_alloc_count{0};
std::atomic<uint64_t> g_alloc_bytes{0};
std::atomic<bool> g_track_allocs{false};

struct AllocSnapshot {
    uint64_t count = 0;
    uint64_t bytes = 0;
};

AllocSnapshot begin_alloc_track() noexcept {
    g_alloc_count.store(0, std::memory_order_relaxed);
    g_alloc_bytes.store(0, std::memory_order_relaxed);
    g_track_allocs.store(true, std::memory_order_release);
    return {};
}

AllocSnapshot end_alloc_track() noexcept {
    g_track_allocs.store(false, std::memory_order_release);
    return {
        g_alloc_count.load(std::memory_order_acquire),
        g_alloc_bytes.load(std::memory_order_acquire)
    };
}

} // namespace

void *operator new(std::size_t sz) {
    if (g_track_allocs.load(std::memory_order_relaxed)) {
        g_alloc_count.fetch_add(1, std::memory_order_relaxed);
        g_alloc_bytes.fetch_add(sz, std::memory_order_relaxed);
    }
    void *p = std::malloc(sz == 0 ? 1 : sz);
    if (!p) throw std::bad_alloc();
    return p;
}

void *operator new[](std::size_t sz) {
    return ::operator new(sz);
}

void operator delete(void *p) noexcept {
    std::free(p);
}

void operator delete(void *p, std::size_t) noexcept {
    std::free(p);
}

void operator delete[](void *p) noexcept {
    std::free(p);
}

void operator delete[](void *p, std::size_t) noexcept {
    std::free(p);
}

namespace {

double get_peak_rss_mb() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return static_cast<double>(pmc.PeakWorkingSetSize) / (1024.0 * 1024.0);
    }
    return 0.0;
#else
    struct rusage ru{};
    if (getrusage(RUSAGE_SELF, &ru) == 0) {
#ifdef __APPLE__
        return static_cast<double>(ru.ru_maxrss) / (1024.0 * 1024.0);
#else
        return static_cast<double>(ru.ru_maxrss) / 1024.0;
#endif
    }
    return 0.0;
#endif
}

std::string generate_catalog_html(int num_cards) {
    std::ostringstream out;
    out << "<!DOCTYPE html><html><head><title>Bench Catalog</title></head><body>\n"
        << "<header><nav class=\"top-nav\"><a href=\"/\">Home</a><a href=\"/all\">All</a></nav></header>\n"
        << "<main><section class=\"catalog-grid\">\n";

    for (int i = 0; i < num_cards; ++i) {
        if (i > 0 && i % 25 == 0) {
            out << "  <div class=\"ad-slot\"><a href=\"/promo/" << i << "\">Sponsored Deal</a></div>\n";
        }
        out << "  <article class=\"card css-1a" << (i % 9) << "b" << (i % 7) << "c"
            << ((i % 4 == 0) ? " featured" : "") << "\">\n"
            << "    <img class=\"thumb\" src=\"/img/prod_" << i << ".webp\" alt=\"Product " << i << "\">\n"
            << "    <h2 class=\"title\">Precision Mechanical Component #" << i << " Edition</h2>\n";
        if (i % 3 == 0) {
            out << "    <span class=\"badge\">Sale</span>\n";
        }
        out << "    <p class=\"desc\">High-durability anodized chassis with low-latency controller #" << i << ".</p>\n"
            << "    <ul class=\"tags\"><li>USB-C</li><li>Aluminum</li>"
            << ((i % 2 == 0) ? "<li>Wireless</li>" : "") << "</ul>\n"
            << "    <span class=\"price\">$" << (49 + (i % 200)) << ".99</span>\n"
            << "    <a class=\"cta\" href=\"/products/item-" << i << "\">Add to Cart</a>\n"
            << "  </article>\n";
    }
    out << "</section></main></body></html>\n";
    return out.str();
}

template <typename Fn>
void run_bench_row(const char *label, int iters, Fn &&fn) {
    // Warmup
    fn();

    begin_alloc_track();
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < iters; ++i) {
        fn();
    }
    const auto t1 = std::chrono::steady_clock::now();
    const AllocSnapshot allocs = end_alloc_track();

    const double total_sec = std::chrono::duration<double>(t1 - t0).count();
    const double ms_per_op = (total_sec * 1000.0) / static_cast<double>(iters);
    const double ops_per_sec = static_cast<double>(iters) / total_sec;
    const double allocs_per_op = static_cast<double>(allocs.count) / static_cast<double>(iters);
    const double kb_per_op = (static_cast<double>(allocs.bytes) / 1024.0) / static_cast<double>(iters);

    std::cout << "  " << std::left << std::setw(22) << label << ": "
              << std::right << std::setw(9) << std::fixed << std::setprecision(2) << ops_per_sec << " ops/s  ("
              << std::setw(6) << ms_per_op << " ms/op)  | "
              << std::setw(8) << std::setprecision(1) << allocs_per_op << " allocs/op, "
              << std::setw(8) << kb_per_op << " KB/op\n";
}

} // namespace

int main() {
    const std::string html = generate_catalog_html(220);
    const std::string html_large = generate_catalog_html(2200);
    const double kb = static_cast<double>(html.size()) / 1024.0;
    const double kb_large = static_cast<double>(html_large.size()) / 1024.0;

    const char *docs[] = {html.data()};
    const size_t lens[] = {html.size()};
    const eidos_config_t cfg = eidos_default_config();

    std::vector<const char *> multi_docs(5, html.data());
    std::vector<size_t> multi_lens(5, html.size());

    eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
    if (model == nullptr) {
        std::cerr << "Benchmark error: eidos_fit_html returned null\n";
        return 1;
    }

    Document pre_doc;
    if (!pre_doc.parseMemory(html)) {
        eidos_free_model(model);
        return 1;
    }
    eidos::LxqDocumentRef pre_ref(pre_doc);

    Document pre_doc_large;
    if (!pre_doc_large.parseMemory(html_large)) {
        eidos_free_model(model);
        return 1;
    }
    eidos::LxqDocumentRef pre_ref_large(pre_doc_large);

    const eidos_diag_config_t diag_cfg = eidos_default_diag_config();
    const eidos_distill_config_t distill_html_cfg = eidos_default_distill_config();
    eidos_distill_config_t distill_json_cfg = eidos_default_distill_config();
    distill_json_cfg.format = EIDOS_DISTILL_JSON;

    size_t sink_bytes = 0;

    std::cout << "eidos benchmark (100KB = " << std::fixed << std::setprecision(2) << kb
              << " KB, 1MB = " << kb_large << " KB)\n";

    run_bench_row("Fit (1x 100KB)", 10, [&]() {
        eidos_model_t *m = eidos_fit_html(docs, lens, 1, &cfg);
        if (m) eidos_free_model(m);
    });

    run_bench_row("Fit (5x 100KB)", 5, [&]() {
        eidos_model_t *m = eidos_fit_html(multi_docs.data(), multi_lens.data(), 5, &cfg);
        if (m) eidos_free_model(m);
    });

    run_bench_row("HTML extract", 300, [&]() {
        char *json = eidos_extract_html_json(model, html.data(), html.size());
        if (json) {
            sink_bytes += std::char_traits<char>::length(json);
            eidos_free_string(json);
        }
    });

    run_bench_row("Tree extract", 500, [&]() {
        char *json = eidos_extract_tree_json(model, pre_ref.get());
        if (json) {
            sink_bytes += std::char_traits<char>::length(json);
            eidos_free_string(json);
        }
    });

    run_bench_row("HTML extract+diag", 300, [&]() {
        char *json = eidos_extract_html_with_diag(model, html.data(), html.size(), &diag_cfg);
        if (json) {
            sink_bytes += std::char_traits<char>::length(json);
            eidos_free_string(json);
        }
    });

    run_bench_row("Tree extract+diag", 500, [&]() {
        char *json = eidos_extract_tree_with_diag(model, pre_ref.get(), &diag_cfg);
        if (json) {
            sink_bytes += std::char_traits<char>::length(json);
            eidos_free_string(json);
        }
    });

    run_bench_row("Distill HTML (tree)", 300, [&]() {
        char *res = eidos_distill_tree(pre_ref.get(), &distill_html_cfg);
        if (res) {
            sink_bytes += std::char_traits<char>::length(res);
            eidos_free_string(res);
        }
    });

    run_bench_row("Distill JSON (tree)", 300, [&]() {
        char *res = eidos_distill_tree(pre_ref.get(), &distill_json_cfg);
        if (res) {
            sink_bytes += std::char_traits<char>::length(res);
            eidos_free_string(res);
        }
    });

    const char *large_docs[] = {html_large.data()};
    const size_t large_lens[] = {html_large.size()};
    run_bench_row("Fit (1x 1MB)", 3, [&]() {
        eidos_model_t *m = eidos_fit_html(large_docs, large_lens, 1, &cfg);
        if (m) eidos_free_model(m);
    });

    run_bench_row("Tree extract (1MB)", 50, [&]() {
        char *json = eidos_extract_tree_json(model, pre_ref_large.get());
        if (json) {
            sink_bytes += std::char_traits<char>::length(json);
            eidos_free_string(json);
        }
    });

    std::cout << "  Peak RSS              : " << std::fixed << std::setprecision(2)
              << get_peak_rss_mb() << " MB\n";
    std::cout << "  Output bytes sum      : " << sink_bytes << "\n";

    eidos_free_model(model);
    return 0;
}
