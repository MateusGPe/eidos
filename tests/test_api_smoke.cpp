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
