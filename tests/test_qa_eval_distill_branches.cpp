#include <Document.h>
#include <catch2/catch_test_macros.hpp>

#include "context/runtime_context.hpp"
#include "distiller.hpp"
#include "eidos.h"
#include "eval/value_normalizer.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"

#include <cstring>
#include <string>

using namespace eidos;

TEST_CASE("QA distiller: OVERLAY_HTML with candidates and without candidates, ignore_hashed, byte budget",
          "[qa][eval][distill]") {
    StringInterner interner;

    // 1. OVERLAY_HTML with repeating MDR candidates
    {
        Document doc;
        REQUIRE(doc.parseMemory(R"(
        <html><body>
          <script>var secret = 1;</script>
          <ul class="items css-1abc2de">
            <li class="item"><a href="/1">One</a><span>$10</span></li>
            <li class="item"><a href="/2">Two</a><span>$20</span></li>
            <li class="item"><a href="/3">Three</a><span>$30</span></li>
          </ul>
        </body></html>)"));
        FlatDom dom;
        REQUIRE(ingest_document(doc, interner, dom));

        DistillConfig cfg;
        cfg.format = DistillFormat::OVERLAY_HTML;
        cfg.ignore_hashed_classes = true;
        cfg.max_output_bytes = 8192;
        std::string html = distill_dom(dom, interner, cfg);
        CHECK(html.find("Eidos MDR Distill Overlay") != std::string::npos);
        CHECK(html.find("eidos-mdr-candidate") != std::string::npos);
        CHECK(html.find("instances:") != std::string::npos);
    }

    // 2. OVERLAY_HTML with NO repeating candidates
    {
        Document doc;
        REQUIRE(doc.parseMemory("<html><body><div><p>Only one paragraph</p></div></body></html>"));
        FlatDom dom;
        REQUIRE(ingest_document(doc, interner, dom));

        DistillConfig cfg;
        cfg.format = DistillFormat::OVERLAY_HTML;
        cfg.max_output_bytes = 4096;
        std::string html = distill_dom(dom, interner, cfg);
        CHECK(html.find("No repeating MDR candidate containers detected") != std::string::npos);
    }

    // 3. Empty FlatDom for JSON, HTML, OVERLAY_HTML
    {
        FlatDom empty;
        DistillConfig cfg;
        cfg.format = DistillFormat::JSON;
        CHECK(distill_dom(empty, interner, cfg).find("empty") != std::string::npos);

        cfg.format = DistillFormat::OVERLAY_HTML;
        CHECK(distill_dom(empty, interner, cfg).empty());
    }

    // 4. Tiny byte budget forces truncation cleanly
    {
        Document doc;
        REQUIRE(doc.parseMemory(
            "<html><body><ul>"
            "<li><span>Item Alpha Long Text</span></li>"
            "<li><span>Item Beta Long Text</span></li>"
            "<li><span>Item Gamma Long Text</span></li>"
            "</ul></body></html>"));
        FlatDom dom;
        REQUIRE(ingest_document(doc, interner, dom));

        DistillConfig cfg;
        cfg.format = DistillFormat::HTML;
        cfg.max_output_bytes = 32;
        std::string out = distill_dom(dom, interner, cfg);
        CHECK(out.size() <= 64);
    }
}

TEST_CASE("QA value_normalizer: durations, ISO currencies, EU separators, scientific percents, geo, phone",
          "[qa][eval][norm]") {
    auto norm = [](std::string_view raw, SlotType t, const CompiledContext *ctx = nullptr) {
        std::string out;
        eval::append_normalized_json_value(out, raw, t, "https://example.com", ctx);
        return out;
    };

    // Duration units across all branches
    CHECK(norm("10s", SlotType::DURATION) == "10");
    CHECK(norm("10sec", SlotType::DURATION) == "10");
    CHECK(norm("10secs", SlotType::DURATION) == "10");
    CHECK(norm("1second", SlotType::DURATION) == "1");
    CHECK(norm("2seconds", SlotType::DURATION) == "2");
    CHECK(norm("5m", SlotType::DURATION) == "300");
    CHECK(norm("5min", SlotType::DURATION) == "300");
    CHECK(norm("5mins", SlotType::DURATION) == "300");
    CHECK(norm("1minute", SlotType::DURATION) == "60");
    CHECK(norm("2minutes", SlotType::DURATION) == "120");
    CHECK(norm("1h", SlotType::DURATION) == "3600");
    CHECK(norm("1hr", SlotType::DURATION) == "3600");
    CHECK(norm("2hrs", SlotType::DURATION) == "7200");
    CHECK(norm("1hour", SlotType::DURATION) == "3600");
    CHECK(norm("2hours", SlotType::DURATION) == "7200");
    CHECK(norm("1d", SlotType::DURATION) == "86400");
    CHECK(norm("1day", SlotType::DURATION) == "86400");
    CHECK(norm("2days", SlotType::DURATION) == "172800");
    CHECK(norm("1w", SlotType::DURATION) == "604800");
    CHECK(norm("1wk", SlotType::DURATION) == "604800");
    CHECK(norm("2wks", SlotType::DURATION) == "1209600");
    CHECK(norm("1week", SlotType::DURATION) == "604800");
    CHECK(norm("2weeks", SlotType::DURATION) == "1209600");
    // Combined duration & invalid duration
    CHECK(norm("1h 30m", SlotType::DURATION) == "5400");
    CHECK(norm("abc", SlotType::DURATION) == "\"abc\"");
    CHECK(norm("01:02:03", SlotType::DURATION) == "3723");
    CHECK(norm("01:xx", SlotType::DURATION) == "\"01:xx\"");

    // Currency ISO codes as prefix and suffix
    CHECK(norm("USD 19.99", SlotType::CURRENCY).find("USD") != std::string::npos);
    CHECK(norm("19.99 EUR", SlotType::CURRENCY).find("EUR") != std::string::npos);

    // Dates with slash and dash
    CHECK(norm("2026/04/15", SlotType::ISO_DATE) == "\"2026-04-15\"");
    CHECK(norm("2026-04-15", SlotType::ISO_DATE) == "\"2026-04-15\"");

    // Percentages & units
    CHECK(norm("50%", SlotType::PERCENTAGE).find("50") != std::string::npos);
    CHECK(norm("+5.5%", SlotType::PERCENTAGE).find("5.5") != std::string::npos);
    CHECK(norm("-3%", SlotType::PERCENTAGE).find("-3") != std::string::npos);
    CHECK(norm("12.5kg", SlotType::QUANTITY).find("12.5") != std::string::npos);
    CHECK(norm("1e2kg", SlotType::QUANTITY).find("kg") != std::string::npos);
    CHECK(norm("-2.5e-1m", SlotType::QUANTITY).find("m") != std::string::npos);
    CHECK(norm("100", SlotType::QUANTITY) == "\"100\"");

    // Geo coordinates
    CHECK(norm("40.7128 S, 74.0060 W", SlotType::GEO_COORDS).find("-40.7128") != std::string::npos);
    CHECK(norm("invalid", SlotType::GEO_COORDS) == "\"invalid\"");

    // European locale context for number parsing
    RuntimeContext eu_ctx;
    const char *eu_json = R"({"locale":"de-de","decimal_separator":",","thousands_separator":".","default_phone_country":"DE"})";
    REQUIRE(eu_ctx.load_json(eu_json, false));
    auto snap = eu_ctx.snapshot();
    CHECK(norm("1.234,50", SlotType::NUMBER, snap.get()) == "1234.5");
    CHECK(norm("1.25", SlotType::NUMBER, snap.get()) == "1.25");
    CHECK(norm("1.234", SlotType::NUMBER, snap.get()) == "1234");
    CHECK(norm("1.234.567", SlotType::NUMBER, snap.get()) == "1234567");
    CHECK(norm("030 1234567", SlotType::PHONE, snap.get()).find("+49") != std::string::npos);

    // Trailing zeros stripped on decimal numbers
    CHECK(norm("12.5000", SlotType::NUMBER) == "12.5");
}
