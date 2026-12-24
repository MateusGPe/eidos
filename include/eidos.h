#ifndef EIDOS_H
#define EIDOS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct eidos_model eidos_model_t;
typedef struct eidos_context eidos_context_t;
typedef struct lq_document lq_document_t; /* Opaque handle from lxml2-query */

#ifndef EIDOS_CSS_TYPES_DEFINED
#define EIDOS_CSS_TYPES_DEFINED
typedef struct eidos_css_store eidos_css_store_t;
typedef struct eidos_css_config eidos_css_config_t;
#endif

typedef enum {
    EIDOS_TEMPLATE_JINJA2   = 0,
    EIDOS_TEMPLATE_MUSTACHE = 1
} eidos_template_dialect_t;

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
    float similarity_threshold;     /* Default: 0.65 */
    uint8_t simhash_max_hamming;    /* Default: 12 bits */
    bool ignore_hashed_classes;     /* Filter CSS-in-JS / utility noise */
    float min_slot_entropy;         /* Default: 0.05 (drops static boilerplate) */
    const char **wanted_seeds;      /* Optional AutoScraper-style seed strings */
    size_t wanted_seeds_count;
    const eidos_labeled_seed_t *labeled_seeds; /* Optional semantic name -> example values */
    size_t labeled_seeds_count;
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

/* Centralized loadable & runtime RW context */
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

/* C lifecycle helpers for pre-parsed lxml2-query documents */
lq_document_t *eidos_doc_parse_html(const char *html, size_t len);
void eidos_doc_free(lq_document_t *doc);

/* Fit from raw HTML buffers (parsed internally via lxml2-query) */
eidos_model_t *eidos_fit_html(
    const char **html_docs,
    const size_t *html_lens,
    size_t doc_count,
    const eidos_config_t *cfg
);

/* Fit directly from pre-parsed lxml2-query trees (Lexbor, libxml2, or Browser DOM) */
eidos_model_t *eidos_fit_trees(
    const lq_document_t *const *docs,
    size_t doc_count,
    const eidos_config_t *cfg
);

/* Fast extraction to JSON */
char *eidos_extract_html_json(const eidos_model_t *model, const char *html, size_t len);
char *eidos_extract_tree_json(const eidos_model_t *model, const lq_document_t *doc);

typedef struct {
    float min_required_fill_rate;      /* Default: 0.90 */
    float min_type_conformance;        /* Default: 0.80 */
    uint8_t max_simhash_hamming;       /* Default: 0 (use model.simhash_max_hamming) */
    uint32_t min_record_count;         /* Default: 1 */
    float max_cardinality_drop_ratio;  /* Default: 0.0 (disabled; e.g. 0.50 flags >50% drop) */
} eidos_diag_config_t;

eidos_diag_config_t eidos_default_diag_config(void);

/* Extraction with telemetry and deterministic Exam Gate verdict:
 * returns JSON {"records":[...],"diagnostics":{...}} */
char *eidos_extract_html_with_diag(
    const eidos_model_t *model,
    const char *html,
    size_t len,
    const eidos_diag_config_t *diag_cfg
);
char *eidos_extract_tree_with_diag(
    const eidos_model_t *model,
    const lq_document_t *doc,
    const eidos_diag_config_t *diag_cfg
);

typedef struct {
    const char **css_buffers;             /* Optional external CSS buffers */
    const size_t *css_lens;               /* Byte lengths for css_buffers */
    size_t css_buffers_count;             /* Number of external CSS buffers */
    const eidos_css_store_t *css_store;   /* Optional reference CSS store override */
    const eidos_css_config_t *css_config; /* Optional CSS config override */
    const eidos_diag_config_t *diag_cfg;  /* Optional diag config (for *_with_diag_options) */
    bool normalize_values;                /* Default: false (emit typed JSON numbers/currency/dates/URLs) */
    const char *base_url;                 /* Default: NULL (used to resolve relative URLs when normalize_values=true) */
    bool enable_bipartite_slot_matching;  /* Default: false (Hungarian bipartite slot matching on drift) */
} eidos_extract_options_t;

eidos_extract_options_t eidos_default_extract_options(void);

char *eidos_extract_html_with_options(
    const eidos_model_t *model,
    const char *html,
    size_t len,
    const eidos_extract_options_t *opts
);
char *eidos_extract_tree_with_options(
    const eidos_model_t *model,
    const lq_document_t *doc,
    const eidos_extract_options_t *opts
);
char *eidos_extract_html_with_diag_options(
    const eidos_model_t *model,
    const char *html,
    size_t len,
    const eidos_extract_options_t *opts
);
char *eidos_extract_tree_with_diag_options(
    const eidos_model_t *model,
    const lq_document_t *doc,
    const eidos_extract_options_t *opts
);

/* Emit reduced HTML template */
char *eidos_emit_template(const eidos_model_t *model, eidos_template_dialect_t dialect);

/* Persist native rules or export xsel2-compatible spec */
char *eidos_save_rules_json(const eidos_model_t *model);
char *eidos_export_xsel2_spec(const eidos_model_t *model);
eidos_model_t *eidos_load_rules_json(const char *rules_json, size_t len);

typedef enum {
    EIDOS_SCHEMA_JSON_SCHEMA = 0,
    EIDOS_SCHEMA_PYDANTIC    = 1,
    EIDOS_SCHEMA_TYPESCRIPT  = 2
} eidos_schema_format_t;

/* Compile induced schema into JSON Schema (Draft 2020-12), Pydantic v2 BaseModel, or TypeScript interface */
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

/* Export stable CSS classes, canonical CSS group IDs, and recommended CSS/XPath selectors
 * for container, record, and every slot across all regions (caller frees via eidos_free_string) */
char *eidos_export_selectors(
    const eidos_model_t *model,
    const eidos_selector_options_t *opts
);

/* Return a new immutable model with renamed slots, aliases, and required flags (NULL on error) */
eidos_model_t *eidos_bind_slots(
    const eidos_model_t *model,
    const char *mapping_json,
    size_t len
);

typedef enum {
    EIDOS_DISTILL_HTML         = 0,
    EIDOS_DISTILL_JSON         = 1,
    EIDOS_DISTILL_OVERLAY_HTML = 2
} eidos_distill_format_t;

typedef struct {
    uint32_t top_k_containers;
    uint32_t max_instances_per_container;
    uint32_t max_text_chars;
    size_t max_output_bytes;
    bool ignore_hashed_classes;
    eidos_distill_format_t format;
    eidos_context_t *context;          /* Default: NULL (use eidos_global_context()) */
    bool enable_css_canonicalization;  /* Default: false (auto-true if css_buffers/css_store set) */
    const char **css_buffers;          /* Optional external CSS buffers */
    const size_t *css_lens;            /* Byte lengths for css_buffers */
    size_t css_buffers_count;          /* Number of external CSS buffers */
    const eidos_css_store_t *css_store;/* Optional reference CSS store */
    const eidos_css_config_t *css_config; /* Optional CSS config (NULL => defaults) */
    bool enable_cetd_boilerplate_removal; /* Default: false (CETD visual-block boilerplate removal) */
} eidos_distill_config_t;

eidos_distill_config_t eidos_default_distill_config(void);

/* Token-minimized structural DOM distillation */
char *eidos_distill_html(const char *html, size_t len, const eidos_distill_config_t *cfg);
char *eidos_distill_tree(const lq_document_t *doc, const eidos_distill_config_t *cfg);

/* Visual HTML debug overlay for model container, records, SimHash outliers, and slots */
char *eidos_inspect_html(
    const eidos_model_t *model,
    const char *html,
    size_t len,
    const eidos_extract_options_t *opts
);
char *eidos_inspect_tree(
    const eidos_model_t *model,
    const lq_document_t *doc,
    const eidos_extract_options_t *opts
);

void eidos_free_model(eidos_model_t *model);
void eidos_free_string(char *str);

#ifdef __cplusplus
}
#endif
#endif /* EIDOS_H */
