#pragma once

#include "eidos.h"
#include <Document.h>

struct lq_document {
    const Document *doc = nullptr;
    bool owned = false;
};

namespace eidos {

/// Non-owning stack adapter bridging an existing lxml2-query Document to lq_document_t*.
class LxqDocumentRef {
public:
    explicit LxqDocumentRef(const Document &document) noexcept
        : handle_{&document, false} {}

    LxqDocumentRef(const LxqDocumentRef &) = delete;
    LxqDocumentRef &operator=(const LxqDocumentRef &) = delete;

    [[nodiscard]] const lq_document_t *get() const noexcept {
        return &handle_;
    }

    [[nodiscard]] operator const lq_document_t *() const noexcept {
        return &handle_;
    }

private:
    lq_document handle_;
};

} // namespace eidos
