#pragma once

#include <jsoncons/json.hpp>

#include <algorithm>
#include <cctype>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace eidos_test {

inline std::string_view trim_sv(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}

inline const jsoncons::json *resolve_path(const std::map<std::string, jsoncons::json> &ctx,
                                          std::string_view expr) {
    expr = trim_sv(expr);
    const size_t dot = expr.find('.');
    const std::string root_key(dot == std::string_view::npos ? expr : expr.substr(0, dot));
    auto it = ctx.find(root_key);
    if (it == ctx.end()) {
        return nullptr;
    }
    const jsoncons::json *cur = &it->second;
    if (dot == std::string_view::npos) {
        return cur;
    }
    std::string_view rest = expr.substr(dot + 1);
    while (!rest.empty()) {
        const size_t next_dot = rest.find('.');
        const std::string seg(next_dot == std::string_view::npos ? rest : rest.substr(0, next_dot));
        if (!cur->is_object() || !cur->contains(seg)) {
            return nullptr;
        }
        cur = &(*cur)[seg];
        if (next_dot == std::string_view::npos) break;
        rest.remove_prefix(next_dot + 1);
    }
    return cur;
}

inline bool is_truthy(const jsoncons::json *val) {
    if (val == nullptr || val->is_null()) return false;
    if (val->is_bool()) return val->as<bool>();
    if (val->is_string()) return !val->as<std::string>().empty();
    if (val->is_array()) return !val->empty();
    if (val->is_object()) return !val->empty();
    return true;
}

inline size_t find_matching_end(std::string_view tmpl, size_t pos,
                                std::string_view open_kw, std::string_view close_kw) {
    int depth = 1;
    while (pos < tmpl.size()) {
        const size_t open = tmpl.find("{%", pos);
        if (open == std::string_view::npos) {
            throw std::runtime_error("Unclosed Jinja2 block");
        }
        const size_t close = tmpl.find("%}", open + 2);
        if (close == std::string_view::npos) {
            throw std::runtime_error("Unterminated Jinja2 tag");
        }
        const std::string_view inner = trim_sv(tmpl.substr(open + 2, close - (open + 2)));
        if (inner.starts_with(open_kw)) {
            ++depth;
        } else if (inner == close_kw) {
            --depth;
            if (depth == 0) {
                return open;
            }
        }
        pos = close + 2;
    }
    throw std::runtime_error("Missing end tag");
}

inline std::string render_jinja2_block(std::string_view tmpl,
                                       std::map<std::string, jsoncons::json> &ctx) {
    std::string out;
    size_t pos = 0;
    while (pos < tmpl.size()) {
        const size_t tag_open = tmpl.find("{{", pos);
        const size_t blk_open = tmpl.find("{%", pos);
        const size_t next = std::min(tag_open, blk_open);
        if (next == std::string_view::npos) {
            out.append(tmpl.substr(pos));
            break;
        }
        out.append(tmpl.substr(pos, next - pos));
        if (next == tag_open) {
            const size_t tag_close = tmpl.find("}}", tag_open + 2);
            if (tag_close == std::string_view::npos) throw std::runtime_error("Unclosed {{");
            const std::string_view expr = tmpl.substr(tag_open + 2, tag_close - (tag_open + 2));
            if (const auto *v = resolve_path(ctx, expr)) {
                if (v->is_string()) {
                    out.append(v->as<std::string>());
                } else {
                    out.append(v->to_string());
                }
            }
            pos = tag_close + 2;
        } else {
            const size_t blk_close = tmpl.find("%}", blk_open + 2);
            if (blk_close == std::string_view::npos) throw std::runtime_error("Unclosed {%");
            const std::string_view inner = trim_sv(tmpl.substr(blk_open + 2, blk_close - (blk_open + 2)));
            if (inner.starts_with("for ")) {
                const size_t in_pos = inner.find(" in ");
                if (in_pos == std::string_view::npos) throw std::runtime_error("Malformed for");
                const std::string var_name(trim_sv(inner.substr(4, in_pos - 4)));
                const std::string_view list_expr = trim_sv(inner.substr(in_pos + 4));
                const size_t end_pos = find_matching_end(tmpl, blk_close + 2, "for ", "endfor");
                const size_t end_close = tmpl.find("%}", end_pos);
                const std::string_view body = tmpl.substr(blk_close + 2, end_pos - (blk_close + 2));
                if (const auto *arr = resolve_path(ctx, list_expr); arr != nullptr && arr->is_array()) {
                    const auto prev = ctx.find(var_name);
                    std::optional<jsoncons::json> saved;
                    if (prev != ctx.end()) saved = prev->second;
                    for (const auto &el : arr->array_range()) {
                        ctx[var_name] = el;
                        out.append(render_jinja2_block(body, ctx));
                    }
                    if (saved.has_value()) {
                        ctx[var_name] = *saved;
                    } else {
                        ctx.erase(var_name);
                    }
                }
                pos = end_close + 2;
            } else if (inner.starts_with("if ")) {
                const std::string_view cond_expr = trim_sv(inner.substr(3));
                const size_t end_pos = find_matching_end(tmpl, blk_close + 2, "if ", "endif");
                const size_t end_close = tmpl.find("%}", end_pos);
                const std::string_view body = tmpl.substr(blk_close + 2, end_pos - (blk_close + 2));
                if (is_truthy(resolve_path(ctx, cond_expr))) {
                    out.append(render_jinja2_block(body, ctx));
                }
                pos = end_close + 2;
            } else {
                pos = blk_close + 2;
            }
        }
    }
    return out;
}

inline std::string render_jinja2(std::string_view tmpl, const jsoncons::json &root) {
    std::map<std::string, jsoncons::json> ctx;
    for (const auto &kv : root.object_range()) {
        ctx[std::string(kv.key())] = kv.value();
    }
    return render_jinja2_block(tmpl, ctx);
}

} // namespace eidos_test
