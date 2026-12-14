#include "eidos.h"
#include "eidos_lxq.hpp"
#include <Document.h>

#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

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

std::string generate_100kb_catalog_html() {
    std::ostringstream out;
    out << "<!DOCTYPE html><html><head><title>Bench Catalog</title></head><body>\n"
        << "<header><nav class=\"top-nav\"><a href=\"/\">Home</a><a href=\"/all\">All</a></nav></header>\n"
        << "<main><section class=\"catalog-grid\">\n";

    // ~220 rich cards produces ~100 KB of realistic HTML with optional badges,
    // nested tag lists, CSS-in-JS tokens, and periodic injected ads.
    for (int i = 0; i < 220; ++i) {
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

} // namespace

int main() {
    const std::string html = generate_100kb_catalog_html();
    const double kb = static_cast<double>(html.size()) / 1024.0;

    const char *docs[] = {html.data()};
    const size_t lens[] = {html.size()};
    const eidos_config_t cfg = eidos_default_config();

    const auto t_fit_start = std::chrono::steady_clock::now();
    eidos_model_t *model = eidos_fit_html(docs, lens, 1, &cfg);
    const auto t_fit_end = std::chrono::steady_clock::now();
    if (model == nullptr) {
        std::cerr << "Benchmark error: eidos_fit_html returned null\n";
        return 1;
    }

    const double fit_ms =
        std::chrono::duration<double, std::milli>(t_fit_end - t_fit_start).count();

    // Warmup
    for (int i = 0; i < 10; ++i) {
        char *warm = eidos_extract_html_json(model, html.data(), html.size());
        eidos_free_string(warm);
    }

    constexpr int kIters = 500;
    size_t sink_bytes = 0;

    // 1. Full HTML parse + FlatDom + extract
    const auto t_html_start = std::chrono::steady_clock::now();
    for (int i = 0; i < kIters; ++i) {
        char *json = eidos_extract_html_json(model, html.data(), html.size());
        if (json == nullptr) {
            std::cerr << "Benchmark error: extraction failed\n";
            eidos_free_model(model);
            return 1;
        }
        sink_bytes += std::char_traits<char>::length(json);
        eidos_free_string(json);
    }
    const auto t_html_end = std::chrono::steady_clock::now();
    const double html_total_sec =
        std::chrono::duration<double>(t_html_end - t_html_start).count();
    const double html_pps = static_cast<double>(kIters) / html_total_sec;
    const double html_ms_per_page = (html_total_sec * 1000.0) / static_cast<double>(kIters);

    // 2. Pre-parsed lxml2-query Document -> FlatDom -> extract
    Document pre_doc;
    if (!pre_doc.parseMemory(html)) {
        std::cerr << "Benchmark error: pre_doc parse failed\n";
        eidos_free_model(model);
        return 1;
    }
    eidos::LxqDocumentRef pre_ref(pre_doc);
    const auto t_tree_start = std::chrono::steady_clock::now();
    for (int i = 0; i < kIters; ++i) {
        char *json = eidos_extract_tree_json(model, pre_ref.get());
        if (json == nullptr) {
            eidos_free_model(model);
            return 1;
        }
        sink_bytes += std::char_traits<char>::length(json);
        eidos_free_string(json);
    }
    const auto t_tree_end = std::chrono::steady_clock::now();
    const double tree_total_sec =
        std::chrono::duration<double>(t_tree_end - t_tree_start).count();
    const double tree_pps = static_cast<double>(kIters) / tree_total_sec;
    const double tree_ms_per_page = (tree_total_sec * 1000.0) / static_cast<double>(kIters);

    std::cout << std::fixed << std::setprecision(2);
    std::cout << "eidos benchmark\n";
    std::cout << "  Payload size      : " << html.size() << " bytes (" << kb << " KB)\n";
    std::cout << "  Fit latency       : " << fit_ms << " ms\n";
    std::cout << "  HTML extract      : " << html_pps << " pages/sec (" << html_ms_per_page << " ms/page)\n";
    std::cout << "  Tree extract      : " << tree_pps << " pages/sec (" << tree_ms_per_page << " ms/page)\n";
    std::cout << "  Peak RSS          : " << get_peak_rss_mb() << " MB\n";
    std::cout << "  Output bytes sum  : " << sink_bytes << "\n";

    eidos_free_model(model);
    return 0;
}
