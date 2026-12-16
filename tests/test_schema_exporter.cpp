#include <catch2/catch_test_macros.hpp>

#include "eidos.h"
#include "model.hpp"
#include "rules/schema_exporter.hpp"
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

#if EIDOS_HAS_SCHEMA_EXPORT
TEST_CASE("Schema exporter covers all SlotTypes, optionality, non-identifier names, empty slots, and regions", "[rules][schema_export]") {
    using eidos::CompiledModel;
    using eidos::SlotMetrics;
    using eidos::SlotType;
    using eidos::rules::SchemaExportFormat;
    using eidos::rules::export_model_schema;

    CompiledModel model;
    const SlotType all_types[] = {
        SlotType::NUMBER, SlotType::PERCENTAGE, SlotType::DURATION, SlotType::BOOLEAN,
        SlotType::CURRENCY, SlotType::QUANTITY, SlotType::GEO_COORDS, SlotType::CLASS_LIST,
        SlotType::URL, SlotType::ISO_DATE, SlotType::PHONE, SlotType::EMAIL,
        SlotType::IP_ADDRESS, SlotType::UUID, SlotType::TEXT,
    };
    for (size_t i = 0; i < sizeof(all_types) / sizeof(all_types[0]); ++i) {
        SlotMetrics sm;
        sm.name = (i == 0) ? "0-bad name!" : ("slot_" + std::to_string(i));
        sm.inferred_type = all_types[i];
        sm.required = (i % 2 == 0);
        model.slots.push_back(std::move(sm));
    }

    CompiledModel reg_named;
    reg_named.region_name = "div.side_bar";
    SlotMetrics rsm;
    rsm.name = "item";
    rsm.inferred_type = SlotType::TEXT;
    rsm.required = true;
    reg_named.slots.push_back(rsm);

    CompiledModel reg_unnamed;
    reg_unnamed.region_name = "";
    model.regions.push_back(std::move(reg_named));
    model.regions.push_back(std::move(reg_unnamed));

    const std::string js = export_model_schema(model, SchemaExportFormat::JSON_SCHEMA);
    const auto parsed = jsoncons::json::parse(js);
    REQUIRE(parsed["properties"].contains("regions"));
    REQUIRE(parsed["properties"]["records"]["items"]["properties"].contains("0-bad name!"));

    const std::string py = export_model_schema(model, SchemaExportFormat::PYDANTIC);
    REQUIRE(py.find("_0_bad_name_: float | int | str  # source slot: 0-bad name!") != std::string::npos);
    REQUIRE(py.find("Optional[bool | str] = None") != std::string::npos);
    REQUIRE(py.find("class EidosDivSideBarRecord(BaseModel):") != std::string::npos);
    REQUIRE(py.find("class EidosRegion1Record(BaseModel):") != std::string::npos);
    REQUIRE(py.find("    pass") != std::string::npos);
    REQUIRE(py.find("regions: Optional[list[dict[str, Any]]] = None") != std::string::npos);

    const std::string ts = export_model_schema(model, SchemaExportFormat::TYPESCRIPT);
    REQUIRE(ts.find("\"0-bad name!\": number | string;") != std::string::npos);
    REQUIRE(ts.find("slot_1?: number | string;") != std::string::npos);
    REQUIRE(ts.find("export interface EidosDivSideBarRecord {") != std::string::npos);
    REQUIRE(ts.find("regions?: Array<") != std::string::npos);
}
#endif
