#include "rules/schema_exporter.hpp"
#include "common/json_escape.hpp"

#include <cctype>
#include <string>
#include <string_view>

namespace eidos::rules {
namespace {

using common::append_json_escaped;

bool is_ident_char(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

std::string sanitize_ident(std::string_view name) {
    std::string out;
    out.reserve(name.size() + 2);
    for (char c : name) {
        out.push_back(is_ident_char(c) ? c : '_');
    }
    if (out.empty() || (out.front() >= '0' && out.front() <= '9')) {
        out.insert(out.begin(), '_');
    }
    return out;
}

std::string to_pascal_case(std::string_view name) {
    std::string out;
    bool cap = true;
    for (char c : name) {
        if (!is_ident_char(c) || c == '_') {
            cap = true;
            continue;
        }
        if (cap && c >= 'a' && c <= 'z') {
            out.push_back(static_cast<char>(c - 'a' + 'A'));
        } else {
            out.push_back(c);
        }
        cap = false;
    }
    return out.empty() ? std::string("Region") : out;
}

std::string_view pydantic_type(SlotType t) noexcept {
    switch (t) {
    case SlotType::NUMBER:
    case SlotType::PERCENTAGE:
    case SlotType::DURATION:   return "float | int | str";
    case SlotType::BOOLEAN:    return "bool | str";
    case SlotType::CURRENCY:
    case SlotType::QUANTITY:   return "dict[str, Any] | str";
    case SlotType::GEO_COORDS: return "dict[str, float] | str";
    case SlotType::CLASS_LIST: return "list[str] | str";
    case SlotType::URL:
    case SlotType::ISO_DATE:
    case SlotType::PHONE:
    case SlotType::EMAIL:
    case SlotType::IP_ADDRESS:
    case SlotType::UUID:
    case SlotType::TEXT:
        return "str";
    }
    return "str";
}

std::string_view ts_type(SlotType t) noexcept {
    switch (t) {
    case SlotType::NUMBER:
    case SlotType::PERCENTAGE:
    case SlotType::DURATION:   return "number | string";
    case SlotType::BOOLEAN:    return "boolean | string";
    case SlotType::CURRENCY:   return "{ amount: number; currency: string | null } | string";
    case SlotType::QUANTITY:   return "{ value: number; unit: string } | string";
    case SlotType::GEO_COORDS: return "{ lat: number; lon: number } | string";
    case SlotType::CLASS_LIST: return "string[] | string";
    case SlotType::URL:
    case SlotType::ISO_DATE:
    case SlotType::PHONE:
    case SlotType::EMAIL:
    case SlotType::IP_ADDRESS:
    case SlotType::UUID:
    case SlotType::TEXT:
        return "string";
    }
    return "string";
}

void append_json_schema_slot(std::string &out, const SlotMetrics &sm) {
    out.push_back('{');
    switch (sm.inferred_type) {
    case SlotType::NUMBER:
    case SlotType::PERCENTAGE:
    case SlotType::DURATION:
        out.append("\"type\":[\"number\",\"string\"]");
        break;
    case SlotType::BOOLEAN:
        out.append("\"type\":[\"boolean\",\"string\"]");
        break;
    case SlotType::CURRENCY:
        out.append("\"type\":[\"object\",\"string\"],\"properties\":{\"amount\":{\"type\":\"number\"},\"currency\":{\"type\":[\"string\",\"null\"]}}");
        break;
    case SlotType::QUANTITY:
        out.append("\"type\":[\"object\",\"string\"],\"properties\":{\"value\":{\"type\":\"number\"},\"unit\":{\"type\":\"string\"}}");
        break;
    case SlotType::GEO_COORDS:
        out.append("\"type\":[\"object\",\"string\"],\"properties\":{\"lat\":{\"type\":\"number\"},\"lon\":{\"type\":\"number\"}}");
        break;
    case SlotType::CLASS_LIST:
        out.append("\"type\":[\"array\",\"string\"],\"items\":{\"type\":\"string\"}");
        break;
    case SlotType::URL:
        out.append("\"type\":\"string\",\"format\":\"uri\"");
        break;
    case SlotType::ISO_DATE:
        out.append("\"type\":\"string\",\"format\":\"date\"");
        break;
    case SlotType::EMAIL:
        out.append("\"type\":\"string\",\"format\":\"email\"");
        break;
    case SlotType::UUID:
        out.append("\"type\":\"string\",\"format\":\"uuid\"");
        break;
    case SlotType::IP_ADDRESS:
    case SlotType::PHONE:
    case SlotType::TEXT:
        out.append("\"type\":\"string\"");
        break;
    }
    out.push_back('}');
}

void append_json_schema_record(std::string &out, const CompiledModel &m) {
    out.append("{\"type\":\"object\",\"properties\":{");
    for (size_t i = 0; i < m.slots.size(); ++i) {
        if (i > 0) out.push_back(',');
        append_json_escaped(out, m.slots[i].name);
        out.push_back(':');
        append_json_schema_slot(out, m.slots[i]);
    }
    out.append("},\"required\":[");
    bool first_req = true;
    for (const auto &sm : m.slots) {
        if (!sm.required) continue;
        if (!first_req) out.push_back(',');
        first_req = false;
        append_json_escaped(out, sm.name);
    }
    out.append("]}");
}

std::string emit_json_schema(const CompiledModel &model) {
    std::string out;
    out.reserve(1024);
    out.append("{\"$schema\":\"https://json-schema.org/draft/2020-12/schema\",\"title\":\"EidosExtractionResult\",\"type\":\"object\",\"properties\":{\"records\":{\"type\":\"array\",\"items\":");
    append_json_schema_record(out, model);
    out.push_back('}');
    if (!model.regions.empty()) {
        out.append(",\"regions\":{\"type\":\"array\",\"items\":{\"type\":\"object\"}}");
    }
    out.append("},\"required\":[\"records\"]}");
    return out;
}

void append_pydantic_model(std::string &out, std::string_view class_name, const CompiledModel &m) {
    out.append("class ");
    out.append(class_name);
    out.append("(BaseModel):\n");
    if (m.slots.empty()) {
        out.append("    pass\n\n");
        return;
    }
    for (const auto &sm : m.slots) {
        const std::string field = sanitize_ident(sm.name);
        const std::string_view ty = pydantic_type(sm.inferred_type);
        out.append("    ");
        out.append(field);
        out.append(": ");
        if (sm.required) {
            out.append(ty);
        } else {
            out.append("Optional[");
            out.append(ty);
            out.append("] = None");
        }
        if (field != sm.name) {
            out.append("  # source slot: ");
            out.append(sm.name);
        }
        out.push_back('\n');
    }
    out.push_back('\n');
}

std::string emit_pydantic(const CompiledModel &model) {
    std::string out;
    out.reserve(1024);
    out.append("from __future__ import annotations\n\nfrom typing import Any, Optional\nfrom pydantic import BaseModel\n\n\n");
    append_pydantic_model(out, "EidosRecord", model);
    for (size_t i = 0; i < model.regions.size(); ++i) {
        const std::string rname = model.regions[i].region_name.empty()
            ? ("Region" + std::to_string(i))
            : to_pascal_case(model.regions[i].region_name);
        append_pydantic_model(out, "Eidos" + rname + "Record", model.regions[i]);
    }
    out.append("class EidosExtractionResult(BaseModel):\n");
    out.append("    records: list[EidosRecord]\n");
    if (!model.regions.empty()) {
        out.append("    regions: Optional[list[dict[str, Any]]] = None\n");
    }
    return out;
}

void append_ts_interface(std::string &out, std::string_view iface_name, const CompiledModel &m) {
    out.append("export interface ");
    out.append(iface_name);
    out.append(" {\n");
    for (const auto &sm : m.slots) {
        out.append("  ");
        if (sanitize_ident(sm.name) == sm.name) {
            out.append(sm.name);
        } else {
            append_json_escaped(out, sm.name);
        }
        if (!sm.required) out.push_back('?');
        out.append(": ");
        out.append(ts_type(sm.inferred_type));
        out.append(";\n");
    }
    out.append("}\n\n");
}

std::string emit_typescript(const CompiledModel &model) {
    std::string out;
    out.reserve(1024);
    append_ts_interface(out, "EidosRecord", model);
    for (size_t i = 0; i < model.regions.size(); ++i) {
        const std::string rname = model.regions[i].region_name.empty()
            ? ("Region" + std::to_string(i))
            : to_pascal_case(model.regions[i].region_name);
        append_ts_interface(out, "Eidos" + rname + "Record", model.regions[i]);
    }
    out.append("export interface EidosExtractionResult {\n");
    out.append("  records: EidosRecord[];\n");
    if (!model.regions.empty()) {
        out.append("  regions?: Array<{ region: string; records: Record<string, unknown>[] }>;\n");
    }
    out.append("}\n");
    return out;
}

} // namespace

std::string export_model_schema(const CompiledModel &model, SchemaExportFormat format) {
    switch (format) {
    case SchemaExportFormat::JSON_SCHEMA: return emit_json_schema(model);
    case SchemaExportFormat::PYDANTIC:    return emit_pydantic(model);
    case SchemaExportFormat::TYPESCRIPT:  return emit_typescript(model);
    }
    return emit_json_schema(model);
}

} // namespace eidos::rules
