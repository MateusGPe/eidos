---
title: C & C++ API Reference
description: eidos.h C ABI, RuntimeContext, eidos_lxq.hpp zero-copy Document adapter, and extraction options.
---

Eidos exposes a stable C11-compatible ABI in [`include/eidos.h`](../include/eidos.h), a Lexbor-gated CSS signature C ABI in [`include/eidos_css.h`](../include/eidos_css.h) (see [CSS Signatures & Canonicalization](/eidos/css/)), and an optional C++20 zero-copy adapter in [`include/eidos_lxq.hpp`](../include/eidos_lxq.hpp) for callers that already hold `lxml2-query` `Document` instances.

---

## Headers & Linking

Link against the CMake target `eidos::eidos` (alias for `eidos`):

```cmake
target_link_libraries(my_app PRIVATE eidos::eidos)
```

Include the C ABI header:

```c
#include "eidos.h"
```

---

## Configuration (`eidos_config_t`)

Always initialize configuration with `eidos_default_config()` before overriding fields:

```c
typedef enum {
    EIDOS_FIT_MODE_AUTO   = 0,
    EIDOS_FIT_MODE_LIST   = 1,
    EIDOS_FIT_MODE_PAGE   = 2,
    EIDOS_FIT_MODE_HYBRID = 3
} eidos_fit_mode_t;

typedef struct {
    const char *slot_name;      /* Target semantic slot name (e.g. "price") */
    const char **values;        /* Example values observed in target slot */
    size_t values_count;
} eidos_labeled_seed_t;

typedef struct {
    float similarity_threshold;        /* Default: 0.65 */
    uint8_t simhash_max_hamming;       /* Default: 12 bits */
    bool ignore_hashed_classes;        /* Default: true (filter CSS-in-JS / utility noise) */
    float min_slot_entropy;            /* Default: 0.05 (drops static boilerplate) */
    const char **wanted_seeds;         /* Optional AutoScraper-style seed strings */
    size_t wanted_seeds_count;         /* Default: 0 */
    const eidos_labeled_seed_t *labeled_seeds; /* Optional semantic name -> example values */
    size_t labeled_seeds_count;        /* Default: 0 */
    bool enable_wrapper_contraction;   /* Default: true (skip pass-through wrappers) */
    bool enable_dbscan_clustering;     /* Default: true (SimHash Hamming DBSCAN) */
    bool enable_token_lcs;             /* Default: true (intra-node micro-slot LCS) */
    bool enable_partial_tree_alignment;/* Default: true (PTA growing seed tree) */
    bool enable_minhash_lsh;           /* Default: true (LSH/MinHash subtree shingles) */
    bool enable_weighted_stm;          /* Default: true (tag/attr-weighted DP costs) */
    bool enable_landmark_anchoring;    /* Default: true (bottom-up landmark + Aho-Corasick) */
    bool enable_context_propagation;   /* Default: true (sibling semantic context boost) */
    eidos_fit_mode_t fit_mode;         /* Default: EIDOS_FIT_MODE_AUTO */
    uint32_t top_k_regions;            /* Default: 1 (max repeating regions to emit) */
    bool keep_all_attrs;               /* Default: false (filter analytics/plumbing attrs) */
    eidos_context_t *context;          /* Default: NULL (use eidos_global_context()) */
    bool enable_css_canonicalization;  /* Default: false (auto-true if css_buffers/css_store set) */
    const char **css_buffers;          /* Optional external CSS buffers */
    const size_t *css_lens;            /* Byte lengths for css_buffers */
    size_t css_buffers_count;          /* Number of external CSS buffers */
    const eidos_css_store_t *css_store;/* Optional pre-analyzed reference store */
    const eidos_css_config_t *css_config; /* Optional CSS config (NULL => defaults) */
    bool enable_iterative_full_page;   /* Default: false (iterative region + head/meta full-page mode) */
    bool deduplicate_text_mirror_attrs;/* Default: true (skip attrs 100% identical to node text) */
    bool enable_apted_alignment;       /* Default: false (bounded AP-TED cross-depth alignment) */
    bool enable_disjunctive_schemas;   /* Default: false (FiVaTech-style OR/variant induction) */
    bool enable_unordered_sibling_alignment; /* Default: false (Hungarian sibling matching) */
    uint32_t apted_max_nodes;          /* Default: 512 (node cap per tree for AP-TED) */
    bool enable_robust_locators;       /* Default: false (Robula+ / Montoto robust locators) */
    bool enable_bipartite_slot_matching; /* Default: false (Hungarian bipartite slot matching on drift) */
    bool enable_sais_suffix_array;     /* Default: false (O(N) SA-IS suffix array) */
    bool enable_hdbscan_clustering;    /* Default: false (HDBSCAN SimHash clustering) */
    bool enable_multipage_exalg_trinity; /* Default: false (EXALG / Trinity multi-page induction) */
    bool enable_cetd_boilerplate_removal; /* Default: false (CETD visual-block boilerplate removal) */
} eidos_config_t;

eidos_config_t eidos_default_config(void);
```

Passing `NULL` for `cfg` in `eidos_fit_html` or `eidos_fit_trees` uses `eidos_default_config()` automatically.

---

## Lifecycle & Memory Ownership

All heap-allocated objects returned by Eidos must be freed with their matching destructor:

| Producer | Type | Destructor |
| --- | --- | --- |
| `eidos_fit_html`, `eidos_fit_trees`, `eidos_load_rules_json`, `eidos_bind_slots` | `eidos_model_t *` | `eidos_free_model(model)` |
| `eidos_context_create` *(not `eidos_global_context()`)* | `eidos_context_t *` | `eidos_context_free(ctx)` |
| `eidos_doc_parse_html` | `lq_document_t *` | `eidos_doc_free(doc)` |
| `eidos_extract_html_json`, `eidos_extract_tree_json`, `eidos_extract_html_with_diag`, `eidos_extract_tree_with_diag`, `eidos_extract_*_with_options`, `eidos_extract_*_with_diag_options`, `eidos_distill_html`, `eidos_distill_tree`, `eidos_inspect_html`, `eidos_inspect_tree`, `eidos_emit_template`, `eidos_save_rules_json`, `eidos_export_xsel2_spec`, `eidos_export_schema`, `eidos_export_selectors`, `eidos_context_save_json` | `char *` | `eidos_free_string(str)` |

`eidos_free_model(NULL)`, `eidos_context_free(NULL)`, `eidos_context_free(eidos_global_context())`, `eidos_doc_free(NULL)`, and `eidos_free_string(NULL)` are safe no-ops.

---

## Functions

### Document Parsing Helpers

```c
lq_document_t *eidos_doc_parse_html(const char *html, size_t len);
void eidos_doc_free(lq_document_t *doc);
```

Parses an HTML buffer using `lxml2-query` into an opaque `lq_document_t *` handle for reuse across `eidos_fit_trees` and `eidos_extract_tree_json`. Returns `NULL` on invalid input.

### Schema Induction (`fit`)

```c
eidos_model_t *eidos_fit_html(
    const char **html_docs,
    const size_t *html_lens,
    size_t doc_count,
    const eidos_config_t *cfg
);

eidos_model_t *eidos_fit_trees(
    const lq_document_t *const *docs,
    size_t doc_count,
    const eidos_config_t *cfg
);
```

- `eidos_fit_html`: Parses each `(html_docs[i], html_lens[i])` internally and induces an `eidos_model_t *`.
- `eidos_fit_trees`: Induces directly from pre-parsed `lq_document_t` trees without re-parsing HTML.
- Both return `NULL` if `doc_count == 0`, inputs are invalid, or no viable schema could be induced.

### Extraction

```c
typedef struct {
    float min_required_fill_rate;      /* Default: 0.90 */
    float min_type_conformance;        /* Default: 0.80 */
    uint8_t max_simhash_hamming;       /* Default: 0 (use model.simhash_max_hamming) */
    uint32_t min_record_count;         /* Default: 1 */
    float max_cardinality_drop_ratio;  /* Default: 0.0 (disabled; e.g. 0.50 flags >50% drop) */
} eidos_diag_config_t;

eidos_diag_config_t eidos_default_diag_config(void);

char *eidos_extract_html_json(const eidos_model_t *model, const char *html, size_t len);
char *eidos_extract_tree_json(const eidos_model_t *model, const lq_document_t *doc);

char *eidos_extract_html_with_diag(
    const eidos_model_t *model, const char *html, size_t len, const eidos_diag_config_t *diag_cfg);
char *eidos_extract_tree_with_diag(
    const eidos_model_t *model, const lq_document_t *doc, const eidos_diag_config_t *diag_cfg);

typedef struct {
    const char **css_buffers;             /* Optional external CSS buffers */
    const size_t *css_lens;               /* Byte lengths for css_buffers */
    size_t css_buffers_count;             /* Number of external CSS buffers */
    const eidos_css_store_t *css_store;   /* Optional reference CSS store override */
    const eidos_css_config_t *css_config; /* Optional CSS config override */
    const eidos_diag_config_t *diag_cfg;  /* Optional diag config (for *_with_diag_options) */
    bool normalize_values;                /* Default: false (emit typed JSON numbers/currency/dates/URLs) */
    const char *base_url;                 /* Default: NULL (resolve relative URLs when normalize_values=true) */
    bool enable_bipartite_slot_matching;  /* Default: false (Hungarian bipartite slot matching on drift) */
} eidos_extract_options_t;

eidos_extract_options_t eidos_default_extract_options(void);

char *eidos_extract_html_with_options(
    const eidos_model_t *model, const char *html, size_t len, const eidos_extract_options_t *opts);
char *eidos_extract_tree_with_options(
    const eidos_model_t *model, const lq_document_t *doc, const eidos_extract_options_t *opts);
char *eidos_extract_html_with_diag_options(
    const eidos_model_t *model, const char *html, size_t len, const eidos_extract_options_t *opts);
char *eidos_extract_tree_with_diag_options(
    const eidos_model_t *model, const lq_document_t *doc, const eidos_extract_options_t *opts);
```

- `eidos_extract_*_json`: Returns `{"records":[...]}` (plus `"regions":[...]` when the model has multiple regions or `enable_iterative_full_page` is enabled).
- `eidos_extract_*_with_diag`: Returns `{"records":[...],"diagnostics":{...}}` with container anchor health, SimHash drift, per-slot fill rate & type conformance, cardinality delta, and deterministic Exam Gate verdicts (`healthy`, `failed_gates`). Free with `eidos_free_string()`.
- `eidos_extract_*_with_options` / `eidos_extract_*_with_diag_options`: Same extraction behavior with optional CSS canonicalization overrides (`css_buffers`, `css_store`, `css_config`), `diag_cfg`, and typed value normalization (`normalize_values`, `base_url`).

### Semantic Slot Binding & DOM Distillation

```c
typedef enum {
    EIDOS_DISTILL_HTML         = 0,
    EIDOS_DISTILL_JSON         = 1,
    EIDOS_DISTILL_OVERLAY_HTML = 2
} eidos_distill_format_t;

typedef struct {
    uint32_t top_k_containers;           /* Default: 3 */
    uint32_t max_instances_per_container;/* Default: 2 */
    uint32_t max_text_chars;             /* Default: 120 */
    size_t max_output_bytes;             /* Default: 16384 */
    bool ignore_hashed_classes;          /* Default: true */
    eidos_distill_format_t format;       /* Default: EIDOS_DISTILL_HTML */
    eidos_context_t *context;            /* Default: NULL (use eidos_global_context()) */
    bool enable_css_canonicalization;    /* Default: false (auto-true if css_buffers/css_store set) */
    const char **css_buffers;            /* Optional external CSS buffers */
    const size_t *css_lens;              /* Byte lengths for css_buffers */
    size_t css_buffers_count;            /* Number of external CSS buffers */
    const eidos_css_store_t *css_store;  /* Optional reference CSS store */
    const eidos_css_config_t *css_config;/* Optional CSS config (NULL => defaults) */
    bool enable_cetd_boilerplate_removal;/* Default: false (CETD visual-block boilerplate removal) */
} eidos_distill_config_t;

eidos_model_t *eidos_bind_slots(const eidos_model_t *model, const char *mapping_json, size_t len);

eidos_distill_config_t eidos_default_distill_config(void);
char *eidos_distill_html(const char *html, size_t len, const eidos_distill_config_t *cfg);
char *eidos_distill_tree(const lq_document_t *doc, const eidos_distill_config_t *cfg);
```

- `eidos_bind_slots`: Returns a new immutable `eidos_model_t *` with renamed slots, updated `slot_aliases`, `required` flags, and `parent_version` chained to the original `version_hash` (returns `NULL` on invalid mapping).
- `eidos_distill_html` / `eidos_distill_tree`: Strips `<script>`, `<style>`, `<svg>`, comments, and hashed classes, collapsing repeating containers into a compact HTML or JSON candidate digest. Free with `eidos_free_string()`.

### Template Emission

```c
typedef enum {
    EIDOS_TEMPLATE_JINJA2   = 0,
    EIDOS_TEMPLATE_MUSTACHE = 1
} eidos_template_dialect_t;

char *eidos_emit_template(const eidos_model_t *model, eidos_template_dialect_t dialect);
```

Returns a newly allocated reduced HTML template in the requested dialect. When `enable_iterative_full_page` was enabled during `fit`, the template preserves `<head>` (`<title>`, `<meta>`) and page chrome with repeating regions spliced in-place as `{% for item in regions.<name> %}` (Jinja2) or `{{#regions.<name>}}` (Mustache) loops. Free with `eidos_free_string()`.

### Persistence, Schema, Selectors & `xsel2` Export

```c
char *eidos_save_rules_json(const eidos_model_t *model);
char *eidos_export_xsel2_spec(const eidos_model_t *model);
eidos_model_t *eidos_load_rules_json(const char *rules_json, size_t len);

typedef enum {
    EIDOS_SCHEMA_JSON_SCHEMA = 0,
    EIDOS_SCHEMA_PYDANTIC    = 1,
    EIDOS_SCHEMA_TYPESCRIPT  = 2
} eidos_schema_format_t;

char *eidos_export_schema(const eidos_model_t *model, eidos_schema_format_t format);

typedef enum {
    EIDOS_SELECTOR_JSON = 0,
    EIDOS_SELECTOR_TEXT = 1
} eidos_selector_format_t;

typedef struct {
    eidos_selector_format_t format; /* Default: EIDOS_SELECTOR_JSON */
    bool include_xpath;             /* Default: false (auto-emit XPath only when pure CSS cannot express target) */
} eidos_selector_options_t;

eidos_selector_options_t eidos_default_selector_options(void);

char *eidos_export_selectors(
    const eidos_model_t *model,
    const eidos_selector_options_t *opts
);
```

- `eidos_save_rules_json`: Serializes the compiled model to versioned JSON.
- `eidos_load_rules_json`: Deserializes and validates a `rules.json` buffer; returns `NULL` on invalid JSON.
- `eidos_export_xsel2_spec`: Exports a runnable `xsel2` DSL pipeline.
- `eidos_export_schema`: Compiles the induced schema into JSON Schema (Draft 2020-12), a Pydantic v2 `BaseModel`, or a TypeScript interface. Free with `eidos_free_string()`.
- `eidos_export_selectors`: Exports stable CSS classes, canonical CSS group IDs, and recommended CSS/XPath selectors for the container, record, and every slot across all model regions. Passing `NULL` for `opts` uses `eidos_default_selector_options()`. Free with `eidos_free_string()`.

### Visual Inspection Overlay

```c
char *eidos_inspect_html(
    const eidos_model_t *model, const char *html, size_t len, const eidos_extract_options_t *opts);
char *eidos_inspect_tree(
    const eidos_model_t *model, const lq_document_t *doc, const eidos_extract_options_t *opts);
```

Renders a visual HTML debug overlay highlighting the located container, record boundaries, SimHash outliers, and extracted slots. Free with `eidos_free_string()`.

---

## RuntimeContext (`eidos_context_t`)

`eidos_context_t` provides thread-safe, runtime-loadable heuristics for currency prefixes, purchase cues, slot naming, analytics/plumbing attribute filtering, transient/hashed class filters, custom `SlotType` regexes, and CSS obfuscation classifier tuning. When `cfg.context` is `NULL`, Eidos uses the process-wide `eidos_global_context()`.

### C API

```c
eidos_context_t *eidos_global_context(void);
eidos_context_t *eidos_context_create(void);
void eidos_context_free(eidos_context_t *ctx);
void eidos_context_reset(eidos_context_t *ctx);

bool eidos_context_load_json(eidos_context_t *ctx, const char *json, size_t len, bool merge);
char *eidos_context_save_json(const eidos_context_t *ctx);

bool eidos_context_set_list(
    eidos_context_t *ctx, const char *key, const char *const *items, size_t count);
bool eidos_context_add_list_item(eidos_context_t *ctx, const char *key, const char *item);
bool eidos_context_set_map_entry(
    eidos_context_t *ctx, const char *map_key, const char *entry_key, const char *entry_val);
bool eidos_context_set_float(eidos_context_t *ctx, const char *key, float val);
bool eidos_context_set_uint(eidos_context_t *ctx, const char *key, uint32_t val);

/* Built-in pack discovery (returns static NUL-terminated strings or NULL) */
size_t eidos_pack_toolkit_count(void);
const char *eidos_pack_toolkit_id(size_t index);
size_t eidos_pack_language_count(void);
const char *eidos_pack_language_id(size_t index);
```

- `merge = true` in `eidos_context_load_json` overrides only the keys present in `json`; `merge = false` resets omitted lists/maps while keeping scalar thresholds at safe defaults.

### Context JSON Keys

| Category | Keys |
| --- | --- |
| **Pack selection** | `toolkits` (list, default `["css_frameworks", "css_in_js", "core_web"]`), `languages` (list, default `["en", "pt", "currency_global"]`; opt-in `es`, `fr`, `de`, `ja`, `zh`, `ar` also discoverable) |
| **Type inference, locale & currency** | `currency_prefixes` (list), `type_inference_min_ratio` (float, default `0.70`), `locale` (string, default `"auto"`), `decimal_separator` (string, default `"auto"`), `thousands_separator` (string, default `"auto"`), `default_phone_country` (string, default `"US"`), `type_pattern_regexes` (map of `SlotType` -> regex list) |
| **Domain semantic cues** | `purchase_cues` (list), `purchase_cue_regexes` (list), `non_price_number_exclusions` (list), `non_price_number_exclusion_regexes` (list) |
| **Slot naming** | `generic_classes` (list), `utility_class_prefixes` (list), `non_semantic_class_prefixes` (list), `non_semantic_exact_classes` (list), `non_semantic_class_regexes` (list), `tag_slot_names` (map), `type_slot_names` (map), `default_slot_name` (string, default `"slot"`) |
| **Attribute & class filters** | `plumbing_exact_attrs` (list), `analytics_attr_prefixes` (list), `analytics_attr_regexes` (list), `transient_state_classes` (list), `transient_state_class_prefixes` (list), `transient_state_class_substrings` (list), `transient_state_class_regexes` (list), `hashed_class_regexes` (list) |
| **CSS classifier tuning** | `css_short_semantic_tokens` (list), `css_semantic_prefixes` (list), `css_hash_prefixes` (list), `css_semantic_bigrams` (list), `css_obfuscation_threshold` (float, default `0.70`), `css_min_hash_length` (uint, default `5`), `css_max_utility_length` (uint, default `4`) |

### Context JSON Example

```json
{
  "currency_prefixes": ["R$", "$", "€", "£"],
  "purchase_cues": ["add to cart", "buy now", "comprar"],
  "tag_slot_names": {"img": "image", "a": "link"},
  "type_inference_min_ratio": 0.70
}
```

---

## C Example

```c
#include "eidos.h"
#include <stdio.h>
#include <string.h>

int main(void) {
    const char *train_html = "<ul><li><span>A</span><b>1</b></li><li><span>B</span><b>2</b></li></ul>";
    const size_t train_len = strlen(train_html);

    eidos_config_t cfg = eidos_default_config();
    eidos_model_t *model = eidos_fit_html(&train_html, &train_len, 1, &cfg);
    if (!model) return 1;

    const char *test_html = "<ul><li><span>C</span><b>3</b></li></ul>";
    char *json = eidos_extract_html_json(model, test_html, strlen(test_html));
    if (json) {
        printf("%s\n", json);
        eidos_free_string(json);
    }

    eidos_free_model(model);
    return 0;
}
```

---

## C++20 `lxml2-query` Adapter (`include/eidos_lxq.hpp`)

If your C++ application already owns an `lxml2-query` `Document`, use `eidos::LxqDocumentRef` to pass it without copying or transferring ownership:

```cpp
#include "eidos_lxq.hpp"

Document doc = /* existing lxml2-query Document */;
eidos::LxqDocumentRef ref(doc);
char *json = eidos_extract_tree_json(model, ref);
```
