#pragma once

#if !defined(LXQ_BACKEND_LEXBOR) && !defined(EIDOS_HAS_CSS_SIGNATURES)
#error "eidos_css.hpp requires LXML2_QUERY_BACKEND=LEXBOR (LXQ_BACKEND_LEXBOR)."
#endif

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace eidos {
struct FlatDom;
class StringInterner;
} // namespace eidos

namespace eidos::css {

struct CssDeclaration {
    std::string property;
    std::string value;
    bool important = false;

    bool operator==(const CssDeclaration &other) const noexcept {
        return property == other.property && value == other.value && important == other.important;
    }
};

struct CssClassSignature {
    std::string class_name;
    uint64_t prop_hash = 0;
    bool is_random_or_minified = false;
    std::string token_kind; // "hashed", "minified", "semantic", "inline"
    std::vector<CssDeclaration> declarations;
};

struct HtmlUsageProfile {
    std::vector<std::pair<std::string, uint32_t>> tag_counts;
    std::vector<std::pair<std::string, uint32_t>> parent_tag_counts;
    float avg_depth = 0.0f;
    uint64_t centroid_simhash = 0;
    uint32_t occurrence_count = 0;
};

struct CssClassGroup {
    std::string group_id;
    uint64_t prop_hash = 0;
    std::vector<std::string> members;
    std::vector<CssDeclaration> representative_declarations;
    HtmlUsageProfile usage;
};

struct CssAnalyzeConfig {
    float min_prop_jaccard = 0.75f;
    uint8_t max_simhash_hamming = 14;
    bool include_inline_styles = true;
    bool resolve_local_links = false;
    std::string base_dir;
    bool detect_minified = true;
};

struct CssSignatureStore {
    int schema_version = 1;
    std::vector<CssClassSignature> signatures;
    std::vector<CssClassGroup> groups;
    std::unordered_map<std::string, HtmlUsageProfile> class_usage;
    std::vector<CssClassSignature> inline_signatures;
};

/// Analyze external CSS buffers + HTML documents (reading embedded <style>, inline style="",
/// and optionally local relative <link rel="stylesheet"> files) and group candidate
/// random/minified classes by property signature + HTML usage similarity.
[[nodiscard]] CssSignatureStore analyze_css_and_html(
    const std::vector<std::string_view> &css_buffers,
    const std::vector<std::string_view> &html_docs,
    const CssSignatureStore *reference_store = nullptr,
    const CssAnalyzeConfig &cfg = {});

/// Compute canonical 64-bit FNV-1a hash over sorted declarations.
[[nodiscard]] uint64_t compute_property_signature_hash(
    const std::vector<CssDeclaration> &declarations) noexcept;

/// Compute weighted Jaccard similarity [0, 1] between two canonical declaration lists.
[[nodiscard]] float compute_property_jaccard(
    const std::vector<CssDeclaration> &a,
    const std::vector<CssDeclaration> &b) noexcept;

struct ClassClassification {
    float score = 0.0f;
    bool is_obfuscated = false;
    const char *reason = "semantic";
};

/// Classify a CSS class token using structural, bundler, statistical, and optional DOM frequency signals.
[[nodiscard]] ClassClassification classify_class_token(
    std::string_view token,
    uint32_t dom_occurrence_count = 0,
    bool detect_minified = true,
    bool stylesheet_looks_minified = false) noexcept;

/// Detect whether a class token is random/hashed or minified.
[[nodiscard]] bool is_random_or_minified_class(
    std::string_view token,
    bool detect_minified = true,
    bool stylesheet_looks_minified = false) noexcept;

/// Match classes in `observed` against `reference` by property signature and HTML usage context.
/// Returns map: observed_class_name -> reference group_id (or "sig_<hex>").
[[nodiscard]] std::unordered_map<std::string, std::string> match_classes_to_groups(
    const CssSignatureStore &observed,
    const CssSignatureStore &reference,
    float min_prop_jaccard = 0.75f,
    uint8_t max_simhash_hamming = 14);

/// Build a class_name -> group_id map directly from `store` groups (and optionally singletons
/// matched against `reference_store`) for canonicalizing training or standalone DOMs.
[[nodiscard]] std::unordered_map<std::string, std::string> build_group_class_map(
    const CssSignatureStore &store);

/// Canonicalize random/minified class tokens in `dom` using `class_map` (replacing mapped
/// tokens with stable "eidos-css:<group_id>" tokens) before compute_simhashes/clustering.
void canonicalize_flat_dom_classes(
    FlatDom &dom,
    StringInterner &interner,
    const std::unordered_map<std::string, std::string> &class_map);

/// Export a CssSignatureStore to versioned JSON.
[[nodiscard]] std::string export_signatures_json(const CssSignatureStore &store);

/// Import a CssSignatureStore from versioned JSON.
[[nodiscard]] bool import_signatures_json(
    std::string_view json,
    CssSignatureStore &out,
    std::string *error = nullptr);

} // namespace eidos::css
