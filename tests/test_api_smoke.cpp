#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "eidos.h"
#include "eidos_lxq.hpp"
#include <Document.h>

#include <string>

TEST_CASE("C99 default config matches specification", "[abi]") {
    const eidos_config_t cfg = eidos_default_config();
    REQUIRE_THAT(cfg.similarity_threshold, Catch::Matchers::WithinAbs(0.65f, 1e-6f));
    REQUIRE(cfg.simhash_max_hamming == 12);
    REQUIRE(cfg.ignore_hashed_classes == true);
    REQUIRE_THAT(cfg.min_slot_entropy, Catch::Matchers::WithinAbs(0.05f, 1e-6f));
    REQUIRE(cfg.wanted_seeds == nullptr);
    REQUIRE(cfg.wanted_seeds_count == 0);
}

TEST_CASE("C lifecycle helpers handle valid, empty, and null HTML", "[abi]") {
    REQUIRE(eidos_doc_parse_html(nullptr, 10) == nullptr);
    REQUIRE(eidos_doc_parse_html("", 0) == nullptr);
    REQUIRE(eidos_doc_parse_html("   \t\n  ", 7) == nullptr);

    const std::string html = "<html><body><div>Hello</div></body></html>";
    lq_document_t *doc = eidos_doc_parse_html(html.data(), html.size());
    REQUIRE(doc != nullptr);
    eidos_doc_free(doc);
}

TEST_CASE("LxqDocumentRef wraps valid and invalid Documents safely", "[abi]") {
    Document empty_doc;
    eidos::LxqDocumentRef empty_ref(empty_doc);
    const lq_document_t *empty_ptr = empty_ref.get();
    REQUIRE(empty_ptr != nullptr);
    REQUIRE(eidos_extract_tree_json(nullptr, empty_ptr) == nullptr);

    Document doc;
    REQUIRE(doc.parseMemory("<ul><li>A</li><li>B</li></ul>"));
    eidos::LxqDocumentRef ref(doc);
    REQUIRE(ref.get() != nullptr);
}

// ===== Hardening additions =====

namespace {

std::string make_catalog_page(int items, int start = 1) {
    std::string h = "<html><body><div class=\"grid\">";
    for (int i = 0; i < items; ++i) {
        const int n = start + i;
        h += "<div class=\"card\"><h2 class=\"title\">Product " + std::to_string(n) +
             "</h2><span class=\"price\">$" + std::to_string(n * 10) + ".99</span></div>";
    }
    h += "</div></body></html>";
    return h;
}

struct FittedModel {
    eidos_model_t *m = nullptr;
    ~FittedModel() { eidos_free_model(m); }
};

eidos_model_t *fit_pages(const std::vector<std::string> &pages) {
    std::vector<const char *> ptrs;
    std::vector<size_t> lens;
    for (const auto &p : pages) {
        ptrs.push_back(p.data());
        lens.push_back(p.size());
    }
    return eidos_fit_html(ptrs.data(), lens.data(), ptrs.size(), nullptr);
}

std::string take(char *s) {
    REQUIRE(s != nullptr);
    std::string out(s);
    eidos_free_string(s);
    return out;
}

} // namespace

TEST_CASE("C ABI rejects null / zero-length / all-unusable inputs without crashing", "[abi][hardening]") {
    const char *html = "<div>x</div>";
    const size_t len = std::char_traits<char>::length(html);
    REQUIRE(eidos_fit_html(nullptr, nullptr, 0, nullptr) == nullptr);
    REQUIRE(eidos_fit_html(&html, nullptr, 1, nullptr) == nullptr);
    REQUIRE(eidos_fit_html(&html, &len, 0, nullptr) == nullptr);
    REQUIRE(eidos_fit_trees(nullptr, 1, nullptr) == nullptr);

    // doc_count > 0 but every entry is null / empty / blank -> no model.
    const char *docs[3] = {nullptr, "", "   \n"};
    const size_t lens[3] = {0, 0, 4};
    REQUIRE(eidos_fit_html(docs, lens, 3, nullptr) == nullptr);
    const lq_document_t *trees[2] = {nullptr, nullptr};
    REQUIRE(eidos_fit_trees(trees, 2, nullptr) == nullptr);

    // Null model / invalid dialect / null strings.
    REQUIRE(eidos_emit_template(nullptr, EIDOS_TEMPLATE_JINJA2) == nullptr);
    REQUIRE(eidos_save_rules_json(nullptr) == nullptr);
    REQUIRE(eidos_export_xsel2_spec(nullptr) == nullptr);
    REQUIRE(eidos_extract_html_json(nullptr, html, len) == nullptr);
    REQUIRE(eidos_extract_html_with_diag(nullptr, html, len, nullptr) == nullptr);
    REQUIRE(eidos_bind_slots(nullptr, "{}", 2) == nullptr);
    REQUIRE(eidos_load_rules_json(nullptr, 5) == nullptr);
    REQUIRE(eidos_load_rules_json("{}", 0) == nullptr);
    eidos_free_model(nullptr);
    eidos_free_string(nullptr);
    eidos_doc_free(nullptr);
}

TEST_CASE("Fit -> save -> load -> extract round trip is lossless and deterministic", "[abi][hardening]") {
    const std::vector<std::string> train = {make_catalog_page(5, 1), make_catalog_page(4, 100)};
    FittedModel fm;
    fm.m = fit_pages(train);
    REQUIRE(fm.m != nullptr);

    const std::string page = make_catalog_page(3, 7);
    const std::string direct = take(eidos_extract_html_json(fm.m, page.data(), page.size()));
    REQUIRE(direct.find("$70.99") != std::string::npos);
    REQUIRE(direct.find("$80.99") != std::string::npos);
    REQUIRE(direct.find("$90.99") != std::string::npos);
    REQUIRE(direct.find("$100.99") == std::string::npos);

    const std::string saved = take(eidos_save_rules_json(fm.m));
    eidos_model_t *loaded = eidos_load_rules_json(saved.data(), saved.size());
    REQUIRE(loaded != nullptr);
    const std::string again = take(eidos_save_rules_json(loaded));
    REQUIRE(again == saved); // lossless serialization

    const std::string via_loaded = take(eidos_extract_html_json(loaded, page.data(), page.size()));
    REQUIRE(via_loaded == direct);
    // Repeating the extraction is deterministic.
    REQUIRE(take(eidos_extract_html_json(fm.m, page.data(), page.size())) == direct);
    eidos_free_model(loaded);
}

TEST_CASE("Extraction handles blank, zero-length and truncated-length input per contract", "[abi][hardening]") {
    FittedModel fm;
    fm.m = fit_pages({make_catalog_page(5, 1), make_catalog_page(4, 100)});
    REQUIRE(fm.m != nullptr);

    REQUIRE(eidos_extract_html_json(fm.m, nullptr, 5) == nullptr);
    REQUIRE(eidos_extract_html_json(fm.m, "x", 0) == nullptr);
    REQUIRE(take(eidos_extract_html_json(fm.m, "  \t\n ", 5)) == "{\"records\":[]}");

    // `len` must be honoured, not strlen: only the first page-prefix is parsed.
    const std::string page = make_catalog_page(3, 7) + "<div class=\"card\"><h2 class=\"title\">Product 99</h2><span class=\"price\">$999.99</span></div>";
    const size_t cut = page.find("<div class=\"card\"><h2 class=\"title\">Product 99");
    const std::string json = take(eidos_extract_html_json(fm.m, page.data(), cut));
    REQUIRE(json.find("$999.99") == std::string::npos);

    // Diagnostics path on blank input returns a well-formed unhealthy document, not null.
    const std::string diag = take(eidos_extract_html_with_diag(fm.m, "   ", 3, nullptr));
    REQUIRE(diag.front() == '{');
    REQUIRE(diag.back() == '}');
    REQUIRE(diag.find("\"records\":[]") != std::string::npos);
    REQUIRE(diag.find("blank_html") != std::string::npos);
}

TEST_CASE("Pre-parsed tree extraction equals raw HTML extraction", "[abi][hardening]") {
    FittedModel fm;
    fm.m = fit_pages({make_catalog_page(5, 1), make_catalog_page(4, 100)});
    REQUIRE(fm.m != nullptr);
    const std::string page = make_catalog_page(4, 50);

    lq_document_t *doc = eidos_doc_parse_html(page.data(), page.size());
    REQUIRE(doc != nullptr);
    const std::string via_tree = take(eidos_extract_tree_json(fm.m, doc));
    const std::string via_html = take(eidos_extract_html_json(fm.m, page.data(), page.size()));
    REQUIRE(via_tree == via_html);

    const std::string d_tree = take(eidos_extract_tree_with_diag(fm.m, doc, nullptr));
    const std::string d_html = take(eidos_extract_html_with_diag(fm.m, page.data(), page.size(), nullptr));
    REQUIRE(d_tree == d_html);

    // Null / hollow handles
    REQUIRE(eidos_extract_tree_json(fm.m, nullptr) == nullptr);
    REQUIRE(eidos_extract_tree_json(nullptr, doc) == nullptr);
    eidos_doc_free(doc);
}

TEST_CASE("Malformed rules / binding JSON is rejected, emit rejects unknown dialects", "[abi][hardening]") {
    FittedModel fm;
    fm.m = fit_pages({make_catalog_page(5, 1), make_catalog_page(4, 100)});
    REQUIRE(fm.m != nullptr);

    const std::string saved = take(eidos_save_rules_json(fm.m));
    for (const std::string &bad : {std::string("not json"), std::string("{"), std::string("[]"),
                                   std::string("null"), saved.substr(0, saved.size() / 2),
                                   std::string("{\"version\":999999}")}) {
        INFO("rules: " << bad.substr(0, 40));
        REQUIRE(eidos_load_rules_json(bad.data(), bad.size()) == nullptr);
    }
    for (const std::string &bad : {std::string("garbage"), std::string("{\"slots\":"), std::string("42")}) {
        INFO("mapping: " << bad);
        REQUIRE(eidos_bind_slots(fm.m, bad.data(), bad.size()) == nullptr);
    }

    REQUIRE(eidos_emit_template(fm.m, static_cast<eidos_template_dialect_t>(2)) == nullptr);
    REQUIRE(eidos_emit_template(fm.m, static_cast<eidos_template_dialect_t>(-1)) == nullptr);
    const std::string tj = take(eidos_emit_template(fm.m, EIDOS_TEMPLATE_JINJA2));
    const std::string tm = take(eidos_emit_template(fm.m, EIDOS_TEMPLATE_MUSTACHE));
    REQUIRE_FALSE(tj.empty());
    REQUIRE(tj != tm);
}

TEST_CASE("Distill API honours null config, blank input and the output byte cap", "[abi][hardening]") {
    const std::string page = make_catalog_page(30, 1);
    REQUIRE(eidos_distill_html(nullptr, 5, nullptr) == nullptr);
    REQUIRE(eidos_distill_html(page.data(), 0, nullptr) == nullptr);
    REQUIRE(eidos_distill_html("  \n", 3, nullptr) == nullptr);

    const std::string with_default = take(eidos_distill_html(page.data(), page.size(), nullptr));
    eidos_distill_config_t dc = eidos_default_distill_config();
    const std::string explicit_default = take(eidos_distill_html(page.data(), page.size(), &dc));
    REQUIRE(with_default == explicit_default);
    REQUIRE_FALSE(with_default.empty());

    dc.max_output_bytes = 64;
    const std::string capped = take(eidos_distill_html(page.data(), page.size(), &dc));
    REQUIRE(capped.size() <= 64);
}
