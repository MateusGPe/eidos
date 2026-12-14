# C & C++ API Reference

Eidos exposes a stable C11-compatible ABI in [`include/eidos.h`](../include/eidos.h) and an optional C++20 zero-copy adapter in [`include/eidos_lxq.hpp`](../include/eidos_lxq.hpp) for callers that already hold `lxml2-query` `Document` instances.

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
| `eidos_doc_parse_html` | `lq_document_t *` | `eidos_doc_free(doc)` |
| `eidos_extract_html_json`, `eidos_extract_tree_json`, `eidos_extract_html_with_diag`, `eidos_extract_tree_with_diag`, `eidos_distill_html`, `eidos_distill_tree`, `eidos_emit_template`, `eidos_save_rules_json`, `eidos_export_xsel2_spec` | `char *` | `eidos_free_string(str)` |

`eidos_free_model(NULL)`, `eidos_doc_free(NULL)`, and `eidos_free_string(NULL)` are safe no-ops.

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
```

- `eidos_extract_*_json`: Returns `{"records":[...]}`.
- `eidos_extract_*_with_diag`: Returns `{"records":[...],"diagnostics":{...}}` with container anchor health, SimHash drift, per-slot fill rate & type conformance, cardinality delta, and deterministic Exam Gate verdicts (`healthy`, `failed_gates`). Free with `eidos_free_string()`.

### Semantic Slot Binding & DOM Distillation

```c
typedef enum {
    EIDOS_DISTILL_HTML = 0,
    EIDOS_DISTILL_JSON = 1
} eidos_distill_format_t;

typedef struct {
    uint32_t top_k_containers;           /* Default: 3 */
    uint32_t max_instances_per_container;/* Default: 2 */
    uint32_t max_text_chars;             /* Default: 120 */
    size_t max_output_bytes;             /* Default: 16384 */
    bool ignore_hashed_classes;          /* Default: true */
    eidos_distill_format_t format;       /* Default: EIDOS_DISTILL_HTML */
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

Returns a newly allocated reduced HTML template in the requested dialect. Free with `eidos_free_string()`.

### Persistence & `xsel2` Export

```c
char *eidos_save_rules_json(const eidos_model_t *model);
char *eidos_export_xsel2_spec(const eidos_model_t *model);
eidos_model_t *eidos_load_rules_json(const char *rules_json, size_t len);
```

- `eidos_save_rules_json`: Serializes the compiled model to versioned JSON.
- `eidos_load_rules_json`: Deserializes and validates a `rules.json` buffer; returns `NULL` on invalid JSON.
- `eidos_export_xsel2_spec`: Exports a runnable `xsel2` DSL pipeline.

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
