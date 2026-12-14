#ifndef EIDOS_CSS_H
#define EIDOS_CSS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(LXQ_BACKEND_LEXBOR) || defined(EIDOS_HAS_CSS_SIGNATURES)

#ifndef EIDOS_CSS_TYPES_DEFINED
#define EIDOS_CSS_TYPES_DEFINED
typedef struct eidos_css_store eidos_css_store_t;
typedef struct eidos_css_config eidos_css_config_t;
#endif

struct eidos_css_config {
    float min_prop_jaccard;      /* Default: 0.75 */
    uint8_t max_simhash_hamming; /* Default: 14 */
    bool include_inline_styles;  /* Default: true */
    bool resolve_local_links;    /* Default: false */
    const char *base_dir;        /* Optional base dir for local <link rel="stylesheet"> */
    bool detect_minified;        /* Default: true */
};

eidos_css_config_t eidos_css_default_config(void);

/* Analyze CSS buffers + HTML buffers (with optional reference store) */
eidos_css_store_t *eidos_css_analyze(
    const char **css_buffers,
    const size_t *css_lens,
    size_t css_count,
    const char **html_docs,
    const size_t *html_lens,
    size_t html_count,
    const eidos_css_store_t *reference_store,
    const eidos_css_config_t *cfg
);

/* Export signatures, groups, and HTML usage profiles to JSON (caller frees via eidos_css_free_string) */
char *eidos_css_export_json(const eidos_css_store_t *store);

/* Import signatures, groups, and HTML usage profiles from JSON (NULL on error) */
eidos_css_store_t *eidos_css_import_json(const char *json, size_t len);

/* Match observed store classes against reference store; returns JSON object { "observed_class": "group_id", ... } */
char *eidos_css_match_json(
    const eidos_css_store_t *observed,
    const eidos_css_store_t *reference,
    float min_prop_jaccard,
    uint8_t max_simhash_hamming
);

void eidos_css_free_string(char *s);
void eidos_css_store_free(eidos_css_store_t *store);

#endif /* LXQ_BACKEND_LEXBOR || EIDOS_HAS_CSS_SIGNATURES */

#ifdef __cplusplus
}
#endif

#endif /* EIDOS_CSS_H */
