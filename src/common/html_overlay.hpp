#pragma once

#include <string>
#include <string_view>

namespace eidos::common {

inline void append_html_escaped(std::string &out, std::string_view s) {
    for (char c : s) {
        switch (c) {
        case '&':  out.append("&amp;"); break;
        case '<':  out.append("&lt;"); break;
        case '>':  out.append("&gt;"); break;
        case '"':  out.append("&quot;"); break;
        default:   out.push_back(c); break;
        }
    }
}

inline void begin_overlay_html(
    std::string &out,
    std::string_view title,
    std::string_view legend_html) {
    out.append(
        "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
        "<title>");
    append_html_escaped(out, title);
    out.append(
        "</title><style>"
        "body{font-family:system-ui,-apple-system,sans-serif;margin:0;padding:16px;background:#0f172a;color:#e2e8f0;}"
        ".eidos-overlay-legend{position:sticky;top:0;z-index:100;display:flex;gap:12px;flex-wrap:wrap;"
        "align-items:center;padding:10px 14px;margin-bottom:16px;background:#1e293b;border:1px solid #334155;"
        "border-radius:8px;font-size:13px;}"
        ".eidos-badge{display:inline-block;padding:2px 8px;border-radius:4px;font-weight:600;font-size:12px;}"
        ".eidos-container{border:2px dashed #38bdf8;border-radius:8px;padding:12px;margin:10px 0;background:#1e293b;}"
        ".eidos-record{border:1px solid #4ade80;border-radius:6px;padding:8px;margin:8px 0;background:#0f172a;}"
        ".eidos-record.eidos-outlier{border-color:#f87171;background:#2a1215;}"
        ".eidos-slot{display:inline-block;margin:2px 6px 2px 0;padding:2px 6px;border-radius:4px;"
        "background:#334155;border-left:3px solid #a78bfa;font-size:13px;}"
        ".eidos-slot-name{color:#c4b5fd;font-weight:600;margin-right:4px;}"
        ".eidos-mdr-candidate{border:2px solid #fbbf24;border-radius:8px;padding:10px;margin:10px 0;background:#1e293b;}"
        ".eidos-mdr-item{border:1px dashed #34d399;border-radius:4px;padding:6px;margin:6px 0;}"
        "</style></head><body>"
        "<div class=\"eidos-overlay-legend\"><strong>");
    append_html_escaped(out, title);
    out.append("</strong>");
    out.append(legend_html);
    out.append("</div>");
}

inline void end_overlay_html(std::string &out) {
    out.append("</body></html>");
}

} // namespace eidos::common
