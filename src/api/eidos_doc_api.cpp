#include "eidos.h"
#include "eidos_lxq.hpp"
#include "api/api_helpers.hpp"
#include "model.hpp"

#include <cstdlib>
#include <memory>
#include <string_view>

extern "C" {

lq_document_t *eidos_doc_parse_html(const char *html, size_t len) {
    if (html == nullptr || len == 0) {
        return nullptr;
    }
    try {
        std::string_view sv(html, len);
        if (eidos::common::is_ascii_blank(sv)) {
            return nullptr;
        }
        auto doc = std::make_unique<Document>();
        if (!doc->parseMemory(sv) || !doc->isValid()) {
            return nullptr;
        }
        return new lq_document{doc.release(), true};
    } catch (...) {
        return nullptr;
    }
}

void eidos_doc_free(lq_document_t *doc) {
    if (doc == nullptr) {
        return;
    }
    if (doc->owned && doc->doc != nullptr) {
        delete doc->doc;
    }
    delete doc;
}

void eidos_free_model(eidos_model_t *model) {
    delete model;
}

void eidos_free_string(char *str) {
    std::free(str);
}

} // extern "C"
