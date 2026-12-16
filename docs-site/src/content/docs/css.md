---
title: CSS Signatures & Canonicalization
description: Lexbor-backed CSS property signature grouping and HTML class canonicalization.
---

Eidos includes a Lexbor-gated CSS analysis and canonicalization submodule (`include/eidos_css.h`, `include/eidos_css.hpp`, `src/css/`) that stabilizes structural fingerprinting and extraction when websites use rotated CSS-in-JS hashes, CSS Modules, or minified class names across builds.

> **Build Requirement:** CSS signatures require `LXML2_QUERY_BACKEND=LEXBOR` (`EIDOS_ENABLE_CSS_SIGNATURES=ON`, enabled by default with Lexbor).

---

## How It Works

```mermaid
flowchart LR
    CSS["External .css / &lt;style&gt; / style=&quot;...&quot;"] --> P["CSS Parser (Lexbor)"]
    HTML["HTML Documents"] --> U["HTML Usage Profiler (tags, parents, depth, SimHash)"]
    P --> C["Class Classifier (semantic vs. hashed/minified)"]
    C --> G["Property Signature &amp; Usage Grouping"]
    U --> G
    G --> S["CssSignatureStore (groups + signatures)"]
    S --> M["Canonicalizer: token &rarr; eidos-css:&lt;group_id&gt;"]
    M --> F["FlatDOM &rarr; SimHash / MDR / Evaluator"]
```

1. **Parsing & Value Normalization (`src/css/css_parser.cpp`, `src/css/css_value_norm.cpp`)**: Parses external CSS buffers, embedded `<style>` blocks, inline `style="..."` attributes (optional), and local relative `<link rel="stylesheet">` files under `base_dir`. Recurses into `@media`, `@container`, `@layer`, and `@supports` blocks, attributes declarations to subject compound selectors, scopes pseudo-classes and pseudo-elements (including Lexbor `BAD_STYLE` recovery for `::before`/`::after`), and normalizes CSS values deterministically (hex expansion, zero-unit stripping, quote normalization, and redundant vendor-prefix removal).
2. **Class Classification (`src/css/class_classifier.cpp`)**: Scores each class token using structural, bundler, statistical, and DOM occurrence signals (`classify_class_token`, `is_random_or_minified_class`) to distinguish obfuscated/minified tokens from semantic classes.
3. **Grouping & Matching (`src/css/css_clustering.cpp`)**: Computes a canonical 64-bit FNV-1a `prop_hash` over sorted normalized CSS declarations with an $O(1)$ `prop_hash` matching index, anchor/complete-linkage clustering, weighted Jaccard similarity (`min_prop_jaccard`, default `0.75`), HTML usage SimHash Hamming distance (`max_simhash_hamming`, default `14`), and context-hashed `group_id` disambiguation so identical CSS declarations in different DOM contexts (e.g. `<aside>` vs. `<main>`) do not collide.
4. **DOM Canonicalization (`canonicalize_flat_dom_classes`)**: Replaces mapped volatile class tokens in `FlatDom` with deterministic `eidos-css:<group_id>` tokens before SimHash fingerprinting, clustering, or extraction.

---

## C API (`include/eidos_css.h`)

### Configuration (`eidos_css_config_t`)

```c
struct eidos_css_config {
    float min_prop_jaccard;      /* Default: 0.75 */
    uint8_t max_simhash_hamming; /* Default: 14 */
    bool include_inline_styles;  /* Default: true */
    bool resolve_local_links;    /* Default: false */
    const char *base_dir;        /* Optional base dir for local <link rel="stylesheet"> */
    bool detect_minified;        /* Default: true */
};

eidos_css_config_t eidos_css_default_config(void);
```

### Functions & Lifecycle

```c
eidos_css_store_t *eidos_css_analyze(
    const char **css_buffers, const size_t *css_lens, size_t css_count,
    const char **html_docs, const size_t *html_lens, size_t html_count,
    const eidos_css_store_t *reference_store,
    const eidos_css_config_t *cfg
);

char *eidos_css_export_json(const eidos_css_store_t *store);
eidos_css_store_t *eidos_css_import_json(const char *json, size_t len);

char *eidos_css_match_json(
    const eidos_css_store_t *observed,
    const eidos_css_store_t *reference,
    float min_prop_jaccard,
    uint8_t max_simhash_hamming
);

void eidos_css_free_string(char *s);
void eidos_css_store_free(eidos_css_store_t *store);
```

- Always free `eidos_css_store_t *` with `eidos_css_store_free()` and returned strings with `eidos_css_free_string()`.
- Pass a `css_store` or `css_buffers` directly into `eidos_config_t`, `eidos_extract_options_t`, or `eidos_distill_config_t` (see [C & C++ API Reference](/eidos/api/)) to enable CSS canonicalization during `fit`, `extract`, or `distill`.

---

## C++20 API (`include/eidos_css.hpp`)

Namespace `eidos::css` exposes typed structs (`CssDeclaration`, `CssClassSignature`, `HtmlUsageProfile`, `CssClassGroup`, `CssAnalyzeConfig`, `CssSignatureStore`) and functions:

- `analyze_css_and_html(css_buffers, html_docs, reference_store, cfg)`
- `compute_property_signature_hash(declarations)` / `compute_property_jaccard(a, b)`
- `classify_class_token(token, dom_occurrence_count, detect_minified, stylesheet_looks_minified)`
- `match_classes_to_groups(observed, reference, min_prop_jaccard, max_simhash_hamming)`
- `build_group_class_map(store)`
- `canonicalize_flat_dom_classes(dom, interner, class_map)`
- `export_signatures_json(store)` / `import_signatures_json(json, out, error)`

---

## JSON Formats

### Signature Store (`eidos_css_export_json`)

```json
{
  "schema_version": 1,
  "signatures": [
    {
      "class_name": "sc-a1b2c3",
      "prop_hash": "9f2c1a04...",
      "is_random_or_minified": true,
      "token_kind": "hashed",
      "declarations": [{"property": "display", "value": "flex", "important": false}],
      "html_usage": {
        "tags": {"div": 12},
        "parent_tags": {"section": 12},
        "avg_depth": 4.0,
        "centroid_simhash": "00112233...",
        "occurrence_count": 12
      }
    }
  ],
  "groups": [
    {
      "group_id": "g_0",
      "prop_hash": "9f2c1a04...",
      "members": ["sc-a1b2c3"],
      "representative_declarations": [...],
      "html_usage": {...}
    }
  ],
  "inline_signatures": []
}
```

### Class Match Output (`eidos_css_match_json` / `eidos css match`)

Returns a JSON object mapping observed class names to reference `group_id`s (or `"sig_<hex>"` fallback):

```json
{
  "sc-x9y8z7": "g_0"
}
```

---

## CLI Integration

- Standalone analysis and matching: `eidos css analyze` and `eidos css match` (see [CLI Reference](/eidos/cli/#css-lexbor-builds-only)).
- Pipeline canonicalization: pass `--css-canonicalize`, `--css <file>`, `--css-store <sigs.json>`, `--css-base-dir <dir>`, or `--css-resolve-links` to `eidos fit`, `eidos extract`, or `eidos distill`.
