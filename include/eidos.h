#ifndef EIDOS_H
#define EIDOS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct eidos_model eidos_model_t;
typedef struct lq_document lq_document_t; /* Opaque handle from lxml2-query */

typedef enum {
    EIDOS_TEMPLATE_JINJA2   = 0,
    EIDOS_TEMPLATE_MUSTACHE = 1
} eidos_template_dialect_t;

typedef struct {
    float similarity_threshold;     /* Default: 0.65 */
    uint8_t simhash_max_hamming;    /* Default: 12 bits */
    bool ignore_hashed_classes;     /* Filter CSS-in-JS / utility noise */
    float min_slot_entropy;         /* Default: 0.05 (drops static boilerplate) */
    const char **wanted_seeds;      /* Optional AutoScraper-style seed strings */
    size_t wanted_seeds_count;
} eidos_config_t;

eidos_config_t eidos_default_config(void);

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

/* Emit reduced HTML template */
char *eidos_emit_template(const eidos_model_t *model, eidos_template_dialect_t dialect);

/* Persist native rules or export xsel2-compatible spec */
char *eidos_save_rules_json(const eidos_model_t *model);
char *eidos_export_xsel2_spec(const eidos_model_t *model);
eidos_model_t *eidos_load_rules_json(const char *rules_json, size_t len);

void eidos_free_model(eidos_model_t *model);
void eidos_free_string(char *str);

#ifdef __cplusplus
}
#endif
#endif /* EIDOS_H */
