#include "eidos_css.hpp"

#include "common/hex_utils.hpp"
#include "css/css_internal.hpp"
#include "css/css_parser.hpp"

#include <jsoncons/json.hpp>

#include <algorithm>
#include <charconv>
#include <exception>

namespace eidos::css {
namespace {

uint64_t parse_hex_u64(std::string_view s) noexcept {
    if (s.starts_with("0x") || s.starts_with("0X")) {
        s.remove_prefix(2);
    }
    uint64_t val = 0;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), val, 16);
    if (ec != std::errc{} || ptr != s.data() + s.size()) {
        return 0;
    }
    return val;
}

jsoncons::json serialize_declarations(const std::vector<CssDeclaration> &decls) {
    jsoncons::json arr = jsoncons::json::array();
    for (const auto &d : decls) {
        jsoncons::json item;
        item["property"] = d.property;
        item["value"] = d.value;
        if (d.important) {
            item["important"] = true;
        }
        arr.push_back(std::move(item));
    }
    return arr;
}

std::vector<CssDeclaration> deserialize_declarations(const jsoncons::json &arr) {
    std::vector<CssDeclaration> decls;
    if (!arr.is_array()) {
        return decls;
    }
    for (const auto &item : arr.array_range()) {
        if (!item.is_object()) continue;
        CssDeclaration d;
        d.property = item.get_value_or<std::string>("property", "");
        d.value = item.get_value_or<std::string>("value", "");
        d.important = item.get_value_or<bool>("important", false);
        if (!d.property.empty() && !d.value.empty()) {
            decls.push_back(std::move(d));
        }
    }
    detail::canonicalize_declarations(decls);
    return decls;
}

jsoncons::json serialize_usage(const HtmlUsageProfile &u) {
    jsoncons::json obj;
    jsoncons::json tags = jsoncons::json::object();
    for (const auto &[k, v] : u.tag_counts) {
        tags[k] = v;
    }
    jsoncons::json ptags = jsoncons::json::object();
    for (const auto &[k, v] : u.parent_tag_counts) {
        ptags[k] = v;
    }
    obj["tags"] = std::move(tags);
    obj["parent_tags"] = std::move(ptags);
    obj["avg_depth"] = u.avg_depth;
    obj["centroid_simhash"] = common::u64_to_hex(u.centroid_simhash);
    obj["occurrence_count"] = u.occurrence_count;
    return obj;
}

HtmlUsageProfile deserialize_usage(const jsoncons::json &obj) {
    HtmlUsageProfile u;
    if (!obj.is_object()) {
        return u;
    }
    if (obj.contains("tags") && obj["tags"].is_object()) {
        for (const auto &kv : obj["tags"].object_range()) {
            u.tag_counts.emplace_back(std::string(kv.key()), kv.value().as<uint32_t>());
        }
        std::sort(u.tag_counts.begin(), u.tag_counts.end(), [](const auto &a, const auto &b) {
            if (a.second != b.second) return a.second > b.second;
            return a.first < b.first;
        });
    }
    if (obj.contains("parent_tags") && obj["parent_tags"].is_object()) {
        for (const auto &kv : obj["parent_tags"].object_range()) {
            u.parent_tag_counts.emplace_back(std::string(kv.key()), kv.value().as<uint32_t>());
        }
        std::sort(u.parent_tag_counts.begin(), u.parent_tag_counts.end(), [](const auto &a, const auto &b) {
            if (a.second != b.second) return a.second > b.second;
            return a.first < b.first;
        });
    }
    u.avg_depth = obj.get_value_or<float>("avg_depth", 0.0f);
    u.occurrence_count = obj.get_value_or<uint32_t>("occurrence_count", 0);
    const std::string sh = obj.get_value_or<std::string>("centroid_simhash", "0");
    u.centroid_simhash = parse_hex_u64(sh);
    return u;
}

} // namespace

namespace detail {

jsoncons::json css_store_to_json(const CssSignatureStore &store) {
    jsoncons::json root;
    root["schema_version"] = store.schema_version;

    jsoncons::json sigs = jsoncons::json::array();
    for (const auto &s : store.signatures) {
        jsoncons::json obj;
        obj["class_name"] = s.class_name;
        obj["prop_hash"] = common::u64_to_hex(s.prop_hash);
        obj["is_random_or_minified"] = s.is_random_or_minified;
        obj["token_kind"] = s.token_kind;
        obj["declarations"] = serialize_declarations(s.declarations);
        auto it_u = store.class_usage.find(s.class_name);
        if (it_u != store.class_usage.end()) {
            obj["html_usage"] = serialize_usage(it_u->second);
        }
        sigs.push_back(std::move(obj));
    }
    root["signatures"] = std::move(sigs);

    jsoncons::json groups = jsoncons::json::array();
    for (const auto &g : store.groups) {
        jsoncons::json obj;
        obj["group_id"] = g.group_id;
        obj["prop_hash"] = common::u64_to_hex(g.prop_hash);
        obj["members"] = g.members;
        obj["representative_declarations"] = serialize_declarations(g.representative_declarations);
        obj["html_usage"] = serialize_usage(g.usage);
        groups.push_back(std::move(obj));
    }
    root["groups"] = std::move(groups);

    if (!store.inline_signatures.empty()) {
        jsoncons::json inlines = jsoncons::json::array();
        for (const auto &s : store.inline_signatures) {
            jsoncons::json obj;
            obj["node_label"] = s.class_name;
            obj["prop_hash"] = common::u64_to_hex(s.prop_hash);
            obj["declarations"] = serialize_declarations(s.declarations);
            auto it_u = store.class_usage.find(s.class_name);
            if (it_u != store.class_usage.end()) {
                obj["html_usage"] = serialize_usage(it_u->second);
            }
            inlines.push_back(std::move(obj));
        }
        root["inline_signatures"] = std::move(inlines);
    }

    return root;
}

bool css_store_from_json(
    const jsoncons::json &root,
    CssSignatureStore &out,
    std::string *error) {
    out = CssSignatureStore{};
    try {
        if (!root.is_object()) {
            if (error) *error = "Expected JSON object";
            return false;
        }
        const int ver = root.get_value_or<int>("schema_version", 0);
        if (ver != 1) {
            if (error) *error = "Unsupported schema_version (expected 1)";
            return false;
        }
        out.schema_version = ver;

        if (root.contains("signatures") && root["signatures"].is_array()) {
            for (const auto &item : root["signatures"].array_range()) {
                if (!item.is_object()) continue;
                CssClassSignature s;
                s.class_name = item.get_value_or<std::string>("class_name", "");
                if (s.class_name.empty()) continue;
                s.declarations = deserialize_declarations(item.get_value_or<jsoncons::json>(
                    "declarations", jsoncons::json::array()));
                const std::string ph = item.get_value_or<std::string>("prop_hash", "");
                s.prop_hash = ph.empty()
                                  ? compute_property_signature_hash(s.declarations)
                                  : parse_hex_u64(ph);
                s.is_random_or_minified = item.get_value_or<bool>("is_random_or_minified", false);
                s.token_kind = item.get_value_or<std::string>("token_kind", "semantic");
                if (item.contains("html_usage")) {
                    out.class_usage[s.class_name] = deserialize_usage(item["html_usage"]);
                }
                out.signatures.push_back(std::move(s));
            }
        }

        if (root.contains("groups") && root["groups"].is_array()) {
            for (const auto &item : root["groups"].array_range()) {
                if (!item.is_object()) continue;
                CssClassGroup g;
                g.group_id = item.get_value_or<std::string>("group_id", "");
                if (g.group_id.empty()) continue;
                g.representative_declarations = deserialize_declarations(
                    item.get_value_or<jsoncons::json>(
                        "representative_declarations", jsoncons::json::array()));
                const std::string ph = item.get_value_or<std::string>("prop_hash", "");
                g.prop_hash = ph.empty()
                                  ? compute_property_signature_hash(g.representative_declarations)
                                  : parse_hex_u64(ph);
                if (item.contains("members") && item["members"].is_array()) {
                    for (const auto &m : item["members"].array_range()) {
                        if (m.is_string()) {
                            g.members.push_back(m.as<std::string>());
                        }
                    }
                }
                if (item.contains("html_usage")) {
                    g.usage = deserialize_usage(item["html_usage"]);
                }
                out.groups.push_back(std::move(g));
            }
        }

        if (root.contains("inline_signatures") && root["inline_signatures"].is_array()) {
            for (const auto &item : root["inline_signatures"].array_range()) {
                if (!item.is_object()) continue;
                CssClassSignature s;
                s.class_name = item.get_value_or<std::string>("node_label", "");
                s.declarations = deserialize_declarations(item.get_value_or<jsoncons::json>(
                    "declarations", jsoncons::json::array()));
                const std::string ph = item.get_value_or<std::string>("prop_hash", "");
                s.prop_hash = ph.empty()
                                  ? compute_property_signature_hash(s.declarations)
                                  : parse_hex_u64(ph);
                s.is_random_or_minified = true;
                s.token_kind = "inline";
                if (item.contains("html_usage") && !s.class_name.empty()) {
                    out.class_usage[s.class_name] = deserialize_usage(item["html_usage"]);
                }
                out.inline_signatures.push_back(std::move(s));
            }
        }

        return true;
    } catch (const std::exception &ex) {
        if (error) *error = ex.what();
        return false;
    }
}

} // namespace detail

std::string export_signatures_json(const CssSignatureStore &store) {
    const jsoncons::json root = detail::css_store_to_json(store);
    std::string out;
    root.dump_pretty(out);
    out.push_back('\n');
    return out;
}

bool import_signatures_json(
    std::string_view json_text,
    CssSignatureStore &out,
    std::string *error) {
    out = CssSignatureStore{};
    try {
        jsoncons::json root = jsoncons::json::parse(json_text);
        return detail::css_store_from_json(root, out, error);
    } catch (const std::exception &ex) {
        if (error) *error = ex.what();
        return false;
    }
}

} // namespace eidos::css
