#include <Document.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "context/runtime_context.hpp"
#include "distiller.hpp"
#include "eval/anchor_locator.hpp"
#include "eval/inspector.hpp"
#include "eval/record_extractor.hpp"
#include "eval/value_normalizer.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"
#include "model.hpp"

#include <string>
#include <vector>

using namespace eidos;
using namespace eidos::eval;

namespace {

FlatDom parse_html_to_flat_dom(const std::string &html, StringInterner &interner) {
    Document doc;
    if (!html.empty()) {
        (void)doc.parseMemory(html);
    }
    FlatDom dom;
    (void)ingest_document(doc, interner, dom);
    return dom;
}

std::string norm_val(
    std::string_view raw,
    SlotType t,
    std::string_view base_url = "",
    const CompiledContext *ctx = nullptr) {
    std::string out;
    append_normalized_json_value(out, raw, t, base_url, ctx);
    return out;
}

} // namespace

TEST_CASE("QA value_normalizer: NUMBER branches (signs, separators, scientific, invalid)",
          "[qa][eval][normalizer]") {
    CHECK(norm_val("", SlotType::NUMBER) == "\"\"");
    CHECK(norm_val("   ", SlotType::NUMBER) == "\"   \"");
    CHECK(norm_val("+42", SlotType::NUMBER) == "42");
    CHECK(norm_val("-42.500", SlotType::NUMBER) == "-42.5");
    CHECK(norm_val("-0.00", SlotType::NUMBER) == "-0");
    CHECK(norm_val("1.5e+2", SlotType::NUMBER) == "1.5e+2");
    CHECK(norm_val("1.5E-3", SlotType::NUMBER) == "1.5e-3");
    CHECK(norm_val("1e2", SlotType::NUMBER) == "1e2");

    // Malformed exponents fall back to escaped JSON string
    CHECK(norm_val("1e", SlotType::NUMBER) == "\"1e\"");
    CHECK(norm_val("1e+", SlotType::NUMBER) == "\"1e+\"");
    CHECK(norm_val("1e-", SlotType::NUMBER) == "\"1e-\"");
    CHECK(norm_val("1e12x", SlotType::NUMBER) == "\"1e12x\"");

    // Ambiguous / invalid separators
    CHECK(norm_val("1.2.3", SlotType::NUMBER) == "\"1.2.3\"");
    CHECK(norm_val("1,234.56", SlotType::NUMBER) == "1234.56");
    CHECK(norm_val("1.234,56", SlotType::NUMBER) == "1234.56");
    CHECK(norm_val("1,23", SlotType::NUMBER) == "1.23");
    CHECK(norm_val("1,234,567", SlotType::NUMBER) == "1234567");
    CHECK(norm_val("1,2,3", SlotType::NUMBER) == "\"1,2,3\"");
    CHECK(norm_val(",50", SlotType::NUMBER) == "\",50\"");
    CHECK(norm_val("12x34", SlotType::NUMBER) == "\"12x34\"");
    CHECK(norm_val(".", SlotType::NUMBER) == "\".\"");
    CHECK(norm_val("-", SlotType::NUMBER) == "\"-\"");

    // Comma-decimal context (e.g., de-DE)
    RuntimeContextData data;
    data.locale = "de-DE";
    const auto ctx = CompiledContext::compile(data);
    CHECK(norm_val("1.234,56", SlotType::NUMBER, "", ctx.get()) == "1234.56");
    CHECK(norm_val("1,23,4", SlotType::NUMBER, "", ctx.get()) == "\"1,23,4\"");
    CHECK(norm_val("1.23", SlotType::NUMBER, "", ctx.get()) == "1.23");
}

TEST_CASE("QA value_normalizer: CURRENCY branches (ISO prefix/suffix, empty, invalid)",
          "[qa][eval][normalizer]") {
    CHECK(norm_val("", SlotType::CURRENCY) == "\"\"");
    CHECK(norm_val("USD 19.99", SlotType::CURRENCY) == R"({"amount":19.99,"currency":"USD"})");
    CHECK(norm_val("19.99 EUR", SlotType::CURRENCY) == R"({"amount":19.99,"currency":"EUR"})");
    CHECK(norm_val("99.50", SlotType::CURRENCY) == R"({"amount":99.5,"currency":null})");
    CHECK(norm_val("USD not-a-price", SlotType::CURRENCY) == "\"USD not-a-price\"");
}

TEST_CASE("QA value_normalizer: ISO_DATE, URL, CLASS_LIST, PHONE, EMAIL, UUID, BOOLEAN",
          "[qa][eval][normalizer]") {
    // ISO_DATE
    CHECK(norm_val("2025-01-15", SlotType::ISO_DATE) == "\"2025-01-15\"");
    CHECK(norm_val("2025/01/15", SlotType::ISO_DATE) == "\"2025-01-15\"");
    CHECK(norm_val("2025-01", SlotType::ISO_DATE) == "\"2025-01\"");
    CHECK(norm_val("202a-01-15", SlotType::ISO_DATE) == "\"202a-01-15\"");
    CHECK(norm_val("2025-01/15", SlotType::ISO_DATE) == "\"2025-01/15\"");

    // URL
    CHECK(norm_val("", SlotType::URL, "https://example.com") == "\"\"");
    CHECK(norm_val("/a/b", SlotType::URL, "") == "\"/a/b\"");
    CHECK(norm_val("mailto:hi@example.com", SlotType::URL, "https://example.com") ==
          "\"mailto:hi@example.com\"");
    CHECK(norm_val("item/1", SlotType::URL, "example.com/no-scheme") == "\"item/1\"");
    CHECK(norm_val("item/1", SlotType::URL, "https://example.com") ==
          "\"https://example.com/item/1\"");
    CHECK(norm_val("item/2", SlotType::URL, "https://example.com/dir/page.html") ==
          "\"https://example.com/dir/item/2\"");

    // CLASS_LIST
    CHECK(norm_val("  foo   bar\tbaz  ", SlotType::CLASS_LIST) == R"(["foo","bar","baz"])");
    CHECK(norm_val("   ", SlotType::CLASS_LIST) == "[]");

    // PHONE with national prefix stripping and invalid lengths
    RuntimeContextData pdata;
    pdata.default_phone_country = "GB";
    const auto ctx = CompiledContext::compile(pdata);
    CHECK(norm_val("", SlotType::PHONE, "", ctx.get()) == "\"\"");
    CHECK(norm_val("12345", SlotType::PHONE, "", ctx.get()) == "\"12345\"");
    CHECK(norm_val("1234567890123456", SlotType::PHONE, "", ctx.get()) == "\"1234567890123456\"");
    CHECK(norm_val("020 7946 0958", SlotType::PHONE, "", ctx.get()) == "\"+442079460958\"");

    // EMAIL
    CHECK(norm_val("mailto:User@Example.COM?subject=hi", SlotType::EMAIL) ==
          "\"user@example.com\"");
    CHECK(norm_val("not-an-email", SlotType::EMAIL) == "\"not-an-email\"");

    // UUID
    CHECK(norm_val("short", SlotType::UUID) == "\"short\"");
    CHECK(norm_val("550E8400-E29B-41D4-A716-446655440000", SlotType::UUID) ==
          "\"550e8400-e29b-41d4-a716-446655440000\"");

    // BOOLEAN
    CHECK(norm_val("true", SlotType::BOOLEAN) == "true");
    CHECK(norm_val("YES", SlotType::BOOLEAN) == "true");
    CHECK(norm_val("on", SlotType::BOOLEAN) == "true");
    CHECK(norm_val("false", SlotType::BOOLEAN) == "false");
    CHECK(norm_val("No", SlotType::BOOLEAN) == "false");
    CHECK(norm_val("OFF", SlotType::BOOLEAN) == "false");
    CHECK(norm_val("maybe", SlotType::BOOLEAN) == "\"maybe\"");

    // IP_ADDRESS
    CHECK(norm_val("  127.0.0.1  ", SlotType::IP_ADDRESS) == "\"127.0.0.1\"");
}

TEST_CASE("QA value_normalizer: PERCENTAGE, QUANTITY, DURATION, GEO_COORDS",
          "[qa][eval][normalizer]") {
    // PERCENTAGE
    CHECK(norm_val("%", SlotType::PERCENTAGE) == "\"%\"");
    CHECK(norm_val("12.50%", SlotType::PERCENTAGE) == "12.5");
    CHECK(norm_val("bad%", SlotType::PERCENTAGE) == "\"bad%\"");

    // QUANTITY
    CHECK(norm_val("+1.5e2 kg", SlotType::QUANTITY) == R"({"value":1.5e2,"unit":"kg"})");
    CHECK(norm_val("-2,500.25 g", SlotType::QUANTITY) == R"({"value":-2500.25,"unit":"g"})");
    CHECK(norm_val("100", SlotType::QUANTITY) == "\"100\"");
    CHECK(norm_val("100   ", SlotType::QUANTITY) == "\"100   \"");
    CHECK(norm_val("abc kg", SlotType::QUANTITY) == "\"abc kg\"");

    // DURATION - colon formats & errors
    CHECK(norm_val("", SlotType::DURATION) == "\"\"");
    CHECK(norm_val("02:30", SlotType::DURATION) == "150");
    CHECK(norm_val("01:02:03", SlotType::DURATION) == "3723");
    CHECK(norm_val("1:2:3:4", SlotType::DURATION) == "\"1:2:3:4\"");
    CHECK(norm_val("-1:30", SlotType::DURATION) == "\"-1:30\"");
    CHECK(norm_val("10:", SlotType::DURATION) == "\"10:\"");

    // DURATION - unit tokens (ms, s, m, h, d, w + invalid)
    CHECK(norm_val("500ms", SlotType::DURATION) == "0.5");
    CHECK(norm_val("2s", SlotType::DURATION) == "2");
    CHECK(norm_val("3m", SlotType::DURATION) == "180");
    CHECK(norm_val("1h 30min", SlotType::DURATION) == "5400");
    CHECK(norm_val("2 days", SlotType::DURATION) == "172800");
    CHECK(norm_val("1 week", SlotType::DURATION) == "604800");
    CHECK(norm_val("5 fortnights", SlotType::DURATION) == "\"5 fortnights\"");
    CHECK(norm_val("   ", SlotType::DURATION) == "\"   \"");
    CHECK(norm_val("abc", SlotType::DURATION) == "\"abc\"");

    // GEO_COORDS
    CHECK(norm_val("37.7749° N, 122.4194° W", SlotType::GEO_COORDS) ==
          R"({"lat":37.7749,"lon":-122.4194})");
    CHECK(norm_val("33.8688 S, 151.2093 E", SlotType::GEO_COORDS) ==
          R"({"lat":-33.8688,"lon":151.2093})");
    CHECK(norm_val("no-comma", SlotType::GEO_COORDS) == "\"no-comma\"");
    CHECK(norm_val(", 10.0", SlotType::GEO_COORDS) == "\", 10.0\"");
    CHECK(norm_val("bad, 10.0", SlotType::GEO_COORDS) == "\"bad, 10.0\"");
}

TEST_CASE("QA inspector: fallback label, outlier badge, non-string slot values, no container",
          "[qa][eval][inspector]") {
    StringInterner interner;
    const FlatDom dom = parse_html_to_flat_dom(
        "<html><body><section><div><p>Item 1</p><span>42</span></div></section></body></html>",
        interner);
    REQUIRE(!dom.nodes.empty());

    // Case 1: No matching container
    {
        CompiledModel empty_model;
        empty_model.container.tag_name = "nonexistent";
        const std::string html = inspect_dom_html(empty_model, dom, interner);
        CHECK(html.find("No matching container located.") != std::string::npos);
    }

    // Case 2: Matched via cluster fallback + baseline outlier + non-string JSON slot (NUMBER)
    {
        CompiledModel model;
        model.container.tag_name = "section";
        model.stride = 1;
        model.simhash_max_hamming = 0; // force outlier when distance > 0
        model.baseline.has_baseline = true;
        model.baseline.centroid_simhash = 0ULL;

        SlotMetrics num_slot;
        num_slot.slot_id = 0;
        num_slot.name = "count";
        num_slot.inferred_type = SlotType::NUMBER;
        model.slots.push_back(num_slot);

        SchemaNode rec;
        rec.tag_name = "div";
        SchemaNode sp;
        sp.tag_name = "span";
        sp.text_slot_id = 0;
        rec.children.push_back(sp);
        model.record_schema = rec;

        // Put a valid non-zero simhash on div so dist > 0 triggers outlier
        FlatDom dom_copy = dom;
        for (auto &n : dom_copy.nodes) {
            if (n.kind == FlatNodeKind::ELEMENT && interner.resolve(n.tag_id) == "div") {
                n.simhash = 0xFFFFFFFFFFFFFFFFULL;
            }
        }

        const std::string html = inspect_dom_html(model, dom_copy, interner);
        CHECK(html.find("cluster fallback") != std::string::npos);
        CHECK(html.find("eidos-outlier") != std::string::npos);
        CHECK(html.find("OUTLIER") != std::string::npos);
        CHECK(html.find("count:") != std::string::npos);
        CHECK(html.find("42") != std::string::npos);
    }
}

TEST_CASE("QA distiller: OVERLAY_HTML, empty candidates, max_output_bytes, fallback root",
          "[qa][distiller]") {
    StringInterner interner;
    const std::string list_html =
        "<div><ul>"
        "<li class='card css-1a2b3c4'><script>bad()</script><a>One</a></li>"
        "<li class='card css-9z8y7x6'><a>Two</a></li>"
        "<li class='card css-5f4e3d2'><a>Three</a></li>"
        "</ul></div>";
    const FlatDom dom = parse_html_to_flat_dom(list_html, interner);

    DistillConfig cfg;
    cfg.format = DistillFormat::OVERLAY_HTML;
    cfg.ignore_hashed_classes = true;
    FlatDom dom_mut = dom;
    const std::string overlay = distill_dom(dom_mut, interner, cfg);
    CHECK(overlay.find("Eidos MDR Distill Overlay") != std::string::npos);
    CHECK(overlay.find("Candidate #0") != std::string::npos);

    // Empty HTML -> empty JSON mode
    FlatDom empty_dom = parse_html_to_flat_dom("", interner);
    DistillConfig json_cfg;
    json_cfg.format = DistillFormat::JSON;
    const std::string empty_json = distill_dom(empty_dom, interner, json_cfg);
    CHECK(empty_json.find("\"mode\":\"empty\"") != std::string::npos);

    // Single non-repeating doc -> overlay shows "No repeating MDR candidate containers detected."
    FlatDom single_dom = parse_html_to_flat_dom("<p>Just text</p>", interner);
    const std::string empty_overlay = distill_dom(single_dom, interner, cfg);
    CHECK(empty_overlay.find("No repeating MDR candidate containers detected.") !=
          std::string::npos);

    // Tight byte budget truncation
    DistillConfig tiny_cfg;
    tiny_cfg.format = DistillFormat::HTML;
    tiny_cfg.max_output_bytes = 24;
    FlatDom dom_trunc = dom;
    const std::string truncated = distill_dom(dom_trunc, interner, tiny_cfg);
    CHECK(truncated.size() <= 40);
}

TEST_CASE("QA record_extractor: repeating dynamic attribute nodes and diagnostics",
          "[qa][eval][extractor]") {
    StringInterner interner;
    const FlatDom dom = parse_html_to_flat_dom(
        "<html><body><ul>"
        "<li class='item'><a href='/1'></a><a href='/2'></a></li>"
        "<li class='item'><span class='empty'></span></li>"
        "</ul></body></html>",
        interner);

    CompiledModel model;
    model.container.tag_name = "ul";
    model.stride = 1;

    SlotMetrics href_slot;
    href_slot.slot_id = 0;
    href_slot.name = "links";
    href_slot.inferred_type = SlotType::URL;
    model.slots.push_back(href_slot);

    SchemaNode rec;
    rec.tag_name = "li";
    rec.static_classes = {"item"};

    SchemaNode link;
    link.tag_name = "a";
    link.is_repeating = true;
    link.dynamic_attrs = {{"href", 0}};
    rec.children.push_back(link);
    model.record_schema = rec;

    ContainerLocateResult loc;
    for (uint32_t i = 0; i < dom.nodes.size(); ++i) {
        if (dom.nodes[i].kind == FlatNodeKind::ELEMENT &&
            interner.resolve(dom.nodes[i].tag_id) == "ul") {
            loc.container_idx = i;
            break;
        }
    }
    REQUIRE(loc.container_idx != EIDOS_NO_NODE);

    struct SpyObserver final : EvalObserver {
        uint32_t records = 0;
        std::vector<std::string> values;
        void begin_record(uint32_t) noexcept override { ++records; }
        void record_value(int32_t, std::string_view val, std::string_view) noexcept override {
            values.emplace_back(val);
        }
        void record_simhash(uint64_t) noexcept override {}
    };

    EvalWorkspace ws;
    SpyObserver obs;
    ws.diag = &obs;
    const size_t count = extract_records_core(model, dom, interner, loc, ws);
    ws.json_out.push_back('}');
    CHECK(count == 1);
    CHECK(obs.records == 1);
    CHECK(obs.values.size() == 2);
    CHECK(ws.json_out.find("\"/1\"") != std::string::npos);
    CHECK(ws.json_out.find("\"/2\"") != std::string::npos);
}
