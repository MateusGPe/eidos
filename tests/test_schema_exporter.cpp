#include <catch2/catch_test_macros.hpp>

#include "eidos.h"
#include <jsoncons/json.hpp>

#include <string>

TEST_CASE("Schema exporter emits JSON Schema, Pydantic v2, and TypeScript interfaces", "[rules][schema_export]") {
    const std::string html =
        "<html><body><section class=\"catalog\">"
        "  <article class=\"card\">"
        "    <h2 class=\"title\">Item One</h2>"
        "    <span class=\"price\">$19.99</span>"
        "    <span class=\"badge\">Sale</span>"
        "    <ul class=\"tags\"><li>audio</li><li>usb</li></ul>"
        "  </article>"
        "  <article class=\"card\">"
        "    <h2 class=\"title\">Item Two</h2>"
        "    <span class=\"price\">$29.00</span>"
        "    <ul class=\"tags\"><li>video</li></ul>"
        "  </article>"
        "  <article class=\"card\">"
        "    <h2 class=\"title\">Item Three</h2>"
        "    <span class=\"price\">$9.50</span>"
        "    <ul class=\"tags\"><li>cable</li></ul>"
        "  </article>"
        "</section></body></html>";

    const char *docs[] = {html.data()};
    const size_t lens[] = {html.size()};
    eidos_model_t *model = eidos_fit_html(docs, lens, 1, nullptr);
    REQUIRE(model != nullptr);

    REQUIRE(eidos_export_schema(nullptr, EIDOS_SCHEMA_JSON_SCHEMA) == nullptr);

#if EIDOS_HAS_SCHEMA_EXPORT
    SECTION("JSON Schema Draft 2020-12") {
        char *js_c = eidos_export_schema(model, EIDOS_SCHEMA_JSON_SCHEMA);
        REQUIRE(js_c != nullptr);
        const auto js = jsoncons::json::parse(js_c);
        eidos_free_string(js_c);

        REQUIRE(js["$schema"].as<std::string>().find("2020-12") != std::string::npos);
        REQUIRE(js["type"].as<std::string>() == "object");
        REQUIRE(js["properties"].contains("records"));
        const auto &item_props = js["properties"]["records"]["items"]["properties"];
        REQUIRE(item_props.contains("title"));
        REQUIRE(item_props.contains("price"));
    }

    SECTION("Pydantic v2 BaseModel") {
        char *py_c = eidos_export_schema(model, EIDOS_SCHEMA_PYDANTIC);
        REQUIRE(py_c != nullptr);
        const std::string py(py_c);
        eidos_free_string(py_c);

        REQUIRE(py.find("from pydantic import BaseModel") != std::string::npos);
        REQUIRE(py.find("class EidosRecord(BaseModel):") != std::string::npos);
        REQUIRE(py.find("class EidosExtractionResult(BaseModel):") != std::string::npos);
        REQUIRE(py.find("records: list[EidosRecord]") != std::string::npos);
    }

    SECTION("TypeScript interface") {
        char *ts_c = eidos_export_schema(model, EIDOS_SCHEMA_TYPESCRIPT);
        REQUIRE(ts_c != nullptr);
        const std::string ts(ts_c);
        eidos_free_string(ts_c);

        REQUIRE(ts.find("export interface EidosRecord {") != std::string::npos);
        REQUIRE(ts.find("export interface EidosExtractionResult {") != std::string::npos);
        REQUIRE(ts.find("records: EidosRecord[];") != std::string::npos);
    }
#else
    REQUIRE(eidos_export_schema(model, EIDOS_SCHEMA_JSON_SCHEMA) == nullptr);
#endif

    eidos_free_model(model);
}
