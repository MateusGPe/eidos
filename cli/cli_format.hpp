#pragma once

#include "cli_options.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace eidos_cli {

enum class OutputFormat {
    Json,
    Jsonl,
    Csv,
    Table
};

inline bool parse_output_format(std::string_view s, OutputFormat &out) noexcept {
    if (s == "json") { out = OutputFormat::Json; return true; }
    if (s == "jsonl" || s == "ndjson") { out = OutputFormat::Jsonl; return true; }
    if (s == "csv") { out = OutputFormat::Csv; return true; }
    if (s == "table") { out = OutputFormat::Table; return true; }
    return false;
}

inline std::string pretty_print_json(std::string_view src, int indent_width = 2) {
    std::string out;
    out.reserve(src.size() + src.size() / 4);
    int depth = 0;
    bool in_string = false;
    bool escape = false;

    auto append_indent = [&](int d) {
        out.append(static_cast<size_t>(d * indent_width), ' ');
    };

    auto next_non_ws = [&](size_t pos) -> char {
        while (pos < src.size() &&
               (src[pos] == ' ' || src[pos] == '\t' || src[pos] == '\n' || src[pos] == '\r')) {
            ++pos;
        }
        return pos < src.size() ? src[pos] : '\0';
    };

    for (size_t i = 0; i < src.size(); ++i) {
        const char c = src[i];
        if (in_string) {
            out.push_back(c);
            if (escape) {
                escape = false;
            } else if (c == '\\') {
                escape = true;
            } else if (c == '"') {
                in_string = false;
            }
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            continue;
        }
        if (c == '"') {
            in_string = true;
            out.push_back(c);
        } else if (c == '{' || c == '[') {
            out.push_back(c);
            const char nxt = next_non_ws(i + 1);
            if ((c == '{' && nxt == '}') || (c == '[' && nxt == ']')) {
                // Keep empty {} or [] on one line.
                while (i + 1 < src.size() && src[i + 1] != nxt) ++i;
                out.push_back(nxt);
                ++i;
            } else {
                ++depth;
                out.push_back('\n');
                append_indent(depth);
            }
        } else if (c == '}' || c == ']') {
            if (depth > 0) --depth;
            out.push_back('\n');
            append_indent(depth);
            out.push_back(c);
        } else if (c == ',') {
            out.push_back(',');
            out.push_back('\n');
            append_indent(depth);
        } else if (c == ':') {
            out.push_back(':');
            out.push_back(' ');
        } else {
            out.push_back(c);
        }
    }
    return out;
}

namespace detail {

inline size_t skip_ws(std::string_view s, size_t pos) noexcept {
    while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\n' || s[pos] == '\r')) {
        ++pos;
    }
    return pos;
}

inline bool parse_json_string(std::string_view s, size_t &pos, std::string &out) {
    if (pos >= s.size() || s[pos] != '"') return false;
    ++pos;
    out.clear();
    while (pos < s.size()) {
        const char c = s[pos++];
        if (c == '"') return true;
        if (c == '\\') {
            if (pos >= s.size()) return false;
            const char esc = s[pos++];
            switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u':
                    // Preserve \uXXXX if needed or pass through ASCII
                    out += "\\u";
                    for (int k = 0; k < 4 && pos < s.size(); ++k) out.push_back(s[pos++]);
                    break;
                default: out.push_back(esc); break;
            }
        } else {
            out.push_back(c);
        }
    }
    return false;
}

inline size_t find_matching_delim(std::string_view s, size_t pos) noexcept {
    if (pos >= s.size()) return std::string_view::npos;
    const char open = s[pos];
    const char close = (open == '{') ? '}' : (open == '[') ? ']' : '\0';
    if (close == '\0') return std::string_view::npos;
    int depth = 0;
    bool in_str = false;
    bool esc = false;
    for (size_t i = pos; i < s.size(); ++i) {
        const char c = s[i];
        if (in_str) {
            if (esc) esc = false;
            else if (c == '\\') esc = true;
            else if (c == '"') in_str = false;
        } else {
            if (c == '"') in_str = true;
            else if (c == open) ++depth;
            else if (c == close) {
                --depth;
                if (depth == 0) return i;
            }
        }
    }
    return std::string_view::npos;
}

struct ParsedRecord {
    std::string raw_json;
    std::vector<std::pair<std::string, std::string>> fields;
};

inline void parse_flat_object_fields(
    std::string_view obj,
    std::vector<std::pair<std::string, std::string>> &fields) {
    size_t pos = skip_ws(obj, 0);
    if (pos >= obj.size() || obj[pos] != '{') return;
    ++pos;
    while (pos < obj.size()) {
        pos = skip_ws(obj, pos);
        if (pos >= obj.size() || obj[pos] == '}') break;
        if (obj[pos] == ',') { ++pos; continue; }
        std::string key;
        if (!parse_json_string(obj, pos, key)) break;
        pos = skip_ws(obj, pos);
        if (pos >= obj.size() || obj[pos] != ':') break;
        pos = skip_ws(obj, pos + 1);
        if (pos >= obj.size()) break;

        std::string val;
        if (obj[pos] == '"') {
            if (!parse_json_string(obj, pos, val)) break;
        } else if (obj[pos] == '{' || obj[pos] == '[') {
            const size_t end = find_matching_delim(obj, pos);
            if (end == std::string_view::npos) break;
            val = std::string(obj.substr(pos, end - pos + 1));
            pos = end + 1;
        } else {
            const size_t start = pos;
            while (pos < obj.size() && obj[pos] != ',' && obj[pos] != '}' &&
                   obj[pos] != ' ' && obj[pos] != '\t' && obj[pos] != '\n' && obj[pos] != '\r') {
                ++pos;
            }
            val = std::string(obj.substr(start, pos - start));
            if (val == "null") val.clear();
        }
        fields.emplace_back(std::move(key), std::move(val));
    }
}

inline std::vector<ParsedRecord> extract_records_from_json(std::string_view json) {
    std::vector<ParsedRecord> records;
    const size_t key_pos = json.find("\"records\"");
    if (key_pos == std::string_view::npos) return records;
    size_t pos = json.find('[', key_pos);
    if (pos == std::string_view::npos) return records;
    const size_t arr_end = find_matching_delim(json, pos);
    if (arr_end == std::string_view::npos) return records;
    ++pos;
    while (pos < arr_end) {
        pos = skip_ws(json, pos);
        if (pos >= arr_end || json[pos] == ']') break;
        if (json[pos] == ',') { ++pos; continue; }
        if (json[pos] == '{') {
            const size_t obj_end = find_matching_delim(json, pos);
            if (obj_end == std::string_view::npos) break;
            ParsedRecord rec;
            rec.raw_json = std::string(json.substr(pos, obj_end - pos + 1));
            parse_flat_object_fields(rec.raw_json, rec.fields);
            records.push_back(std::move(rec));
            pos = obj_end + 1;
        } else {
            ++pos;
        }
    }
    return records;
}

inline std::string csv_escape(std::string_view s) {
    bool needs_quotes = false;
    for (char c : s) {
        if (c == ',' || c == '"' || c == '\n' || c == '\r') {
            needs_quotes = true;
            break;
        }
    }
    if (!needs_quotes) return std::string(s);
    std::string out;
    out.reserve(s.size() + 4);
    out.push_back('"');
    for (char c : s) {
        if (c == '"') out += "\"\"";
        else out.push_back(c);
    }
    out.push_back('"');
    return out;
}

inline std::string sanitize_table_cell(std::string_view s, size_t max_len = 60) {
    std::string out;
    out.reserve(std::min(s.size(), max_len));
    for (char c : s) {
        if (c == '\n' || c == '\r' || c == '\t') out.push_back(' ');
        else out.push_back(c);
        if (out.size() >= max_len) {
            if (s.size() > max_len && out.size() >= 3) {
                out.resize(max_len - 3);
                out += "...";
            }
            break;
        }
    }
    return out;
}

} // namespace detail

struct ExtractionFileResult {
    std::string file;
    std::string raw_json;
};

inline std::string format_extraction_results(
    const std::vector<ExtractionFileResult> &results,
    OutputFormat fmt,
    bool pretty) {
    if (fmt == OutputFormat::Json) {
        std::string combined;
        if (results.size() == 1) {
            combined = results[0].raw_json;
        } else {
            combined = "[";
            for (size_t i = 0; i < results.size(); ++i) {
                if (i > 0) combined += ",";
                combined += "{\"file\":";
                combined += json_escape_string(results[i].file);
                // raw_json is {"records":...} or {"diagnostics":..., "records":...}
                if (results[i].raw_json.size() >= 2 && results[i].raw_json.front() == '{') {
                    combined += ",";
                    combined.append(results[i].raw_json.data() + 1, results[i].raw_json.size() - 2);
                }
                combined += "}";
            }
            combined += "]";
        }
        return pretty ? pretty_print_json(combined) : combined;
    }

    const bool multi = results.size() > 1;
    std::vector<std::string> columns;
    auto ensure_col = [&](const std::string &c) {
        if (std::find(columns.begin(), columns.end(), c) == columns.end()) {
            columns.push_back(c);
        }
    };

    struct Row {
        std::string file;
        detail::ParsedRecord rec;
    };
    std::vector<Row> rows;
    if (multi) columns.emplace_back("_file");

    for (const auto &r : results) {
        auto recs = detail::extract_records_from_json(r.raw_json);
        for (auto &rec : recs) {
            for (const auto &[k, _] : rec.fields) {
                ensure_col(k);
            }
            rows.push_back({r.file, std::move(rec)});
        }
    }

    if (fmt == OutputFormat::Jsonl) {
        std::string out;
        for (size_t i = 0; i < rows.size(); ++i) {
            if (i > 0) out.push_back('\n');
            if (!multi) {
                out += rows[i].rec.raw_json;
            } else if (rows[i].rec.raw_json.size() >= 2 && rows[i].rec.raw_json.front() == '{') {
                out += "{\"_file\":";
                out += json_escape_string(rows[i].file);
                if (rows[i].rec.raw_json.size() > 2) {
                    out += ",";
                    out.append(rows[i].rec.raw_json.data() + 1, rows[i].rec.raw_json.size() - 2);
                }
                out += "}";
            }
        }
        return out;
    }

    auto find_val = [](const Row &row, const std::string &col, bool is_multi) -> std::string {
        if (is_multi && col == "_file") return row.file;
        for (const auto &[k, v] : row.rec.fields) {
            if (k == col) return v;
        }
        return {};
    };

    if (fmt == OutputFormat::Csv) {
        if (columns.empty()) return {};
        std::string out;
        for (size_t c = 0; c < columns.size(); ++c) {
            if (c > 0) out.push_back(',');
            out += detail::csv_escape(columns[c]);
        }
        for (const auto &row : rows) {
            out.push_back('\n');
            for (size_t c = 0; c < columns.size(); ++c) {
                if (c > 0) out.push_back(',');
                out += detail::csv_escape(find_val(row, columns[c], multi));
            }
        }
        return out;
    }

    // OutputFormat::Table
    if (columns.empty()) return "(0 records)";
    std::vector<size_t> widths(columns.size(), 0);
    for (size_t c = 0; c < columns.size(); ++c) {
        widths[c] = std::max<size_t>(widths[c], columns[c].size());
    }
    std::vector<std::vector<std::string>> grid(rows.size(), std::vector<std::string>(columns.size()));
    for (size_t r = 0; r < rows.size(); ++r) {
        for (size_t c = 0; c < columns.size(); ++c) {
            grid[r][c] = detail::sanitize_table_cell(find_val(rows[r], columns[c], multi));
            widths[c] = std::max(widths[c], grid[r][c].size());
        }
    }
    std::string out;
    auto append_row = [&](const std::vector<std::string> &cells) {
        out += "|";
        for (size_t c = 0; c < cells.size(); ++c) {
            out += " ";
            out += cells[c];
            out.append(widths[c] - cells[c].size(), ' ');
            out += " |";
        }
    };
    append_row(columns);
    out += "\n|";
    for (size_t c = 0; c < columns.size(); ++c) {
        out += " ";
        out.append(widths[c], '-');
        out += " |";
    }
    for (const auto &cells : grid) {
        out += "\n";
        append_row(cells);
    }
    return out;
}

} // namespace eidos_cli
