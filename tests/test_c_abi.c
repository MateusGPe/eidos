#include "eidos.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EIDOS_CHECK(cond)                                                     \
    do {                                                                      \
        if (!(cond)) {                                                        \
            fprintf(stderr, "CHECK FAILED at %s:%d: %s\n", __FILE__,          \
                    __LINE__, #cond);                                         \
            return 1;                                                         \
        }                                                                     \
    } while (0)

int main(void) {
    /* Verify default configuration values */
    eidos_config_t cfg = eidos_default_config();
    EIDOS_CHECK(fabsf(cfg.similarity_threshold - 0.65f) < 1e-6f);
    EIDOS_CHECK(cfg.simhash_max_hamming == 12);
    EIDOS_CHECK(cfg.ignore_hashed_classes == true);
    EIDOS_CHECK(fabsf(cfg.min_slot_entropy - 0.05f) < 1e-6f);
    EIDOS_CHECK(cfg.wanted_seeds == NULL);
    EIDOS_CHECK(cfg.wanted_seeds_count == 0);

    /* Null-safety and empty input handling for all public ABI entry points */
    EIDOS_CHECK(eidos_doc_parse_html(NULL, 0) == NULL);
    EIDOS_CHECK(eidos_doc_parse_html("", 0) == NULL);
    EIDOS_CHECK(eidos_doc_parse_html("   \t\n ", 6) == NULL);
    eidos_doc_free(NULL);

    const char *html = "<ul><li>One</li><li>Two</li></ul>";
    lq_document_t *doc = eidos_doc_parse_html(html, strlen(html));
    EIDOS_CHECK(doc != NULL);
    eidos_doc_free(doc);

    EIDOS_CHECK(eidos_fit_html(NULL, NULL, 0, NULL) == NULL);
    EIDOS_CHECK(eidos_fit_trees(NULL, 0, NULL) == NULL);
    EIDOS_CHECK(eidos_extract_html_json(NULL, html, strlen(html)) == NULL);
    EIDOS_CHECK(eidos_extract_tree_json(NULL, NULL) == NULL);
    EIDOS_CHECK(eidos_emit_template(NULL, EIDOS_TEMPLATE_JINJA2) == NULL);
    EIDOS_CHECK(eidos_save_rules_json(NULL) == NULL);
    EIDOS_CHECK(eidos_export_xsel2_spec(NULL) == NULL);
    EIDOS_CHECK(eidos_load_rules_json(NULL, 0) == NULL);

    eidos_free_model(NULL);
    eidos_free_string(NULL);

    return 0;
}
