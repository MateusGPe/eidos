#pragma once

#include "eidos.h"
#ifdef EIDOS_HAS_CSS_SIGNATURES
#include "eidos_css.h"
#endif

#include <nanobind/nanobind.h>
#include <nanobind/stl/string.h>

#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace nb = nanobind;

namespace eidos_py {

struct ModelDeleter {
    void operator()(eidos_model_t *m) const noexcept { eidos_free_model(m); }
};
struct ContextDeleter {
    void operator()(eidos_context_t *c) const noexcept { eidos_context_free(c); }
};
struct DocDeleter {
    void operator()(lq_document_t *d) const noexcept { eidos_doc_free(d); }
};
struct CStringDeleter {
    void operator()(char *s) const noexcept { eidos_free_string(s); }
};

using UniqueModel = std::unique_ptr<eidos_model_t, ModelDeleter>;
using UniqueContext = std::unique_ptr<eidos_context_t, ContextDeleter>;
using UniqueDoc = std::unique_ptr<lq_document_t, DocDeleter>;
using UniqueCString = std::unique_ptr<char, CStringDeleter>;

template <typename T, typename Deleter>
class SharedHandle {
public:
    SharedHandle() = default;
    explicit SharedHandle(T *raw) : ptr_(raw, Deleter{}) {}

    static SharedHandle non_owning(T *raw) {
        return SharedHandle(std::shared_ptr<T>(raw, [](T *) noexcept {}));
    }

    SharedHandle(const SharedHandle &) = delete;
    SharedHandle &operator=(const SharedHandle &) = delete;
    SharedHandle(SharedHandle &&other) noexcept {
        std::lock_guard<std::mutex> lock(other.mu_);
        ptr_ = std::move(other.ptr_);
    }
    SharedHandle &operator=(SharedHandle &&other) noexcept {
        if (this != &other) {
            std::scoped_lock lock(mu_, other.mu_);
            ptr_ = std::move(other.ptr_);
        }
        return *this;
    }

    void reset() noexcept {
        std::shared_ptr<T> old;
        {
            std::lock_guard<std::mutex> lock(mu_);
            old = std::move(ptr_);
        }
    }

    [[nodiscard]] bool is_null() const noexcept {
        std::lock_guard<std::mutex> lock(mu_);
        return ptr_ == nullptr;
    }

    [[nodiscard]] std::shared_ptr<T> acquire(const char *closed_msg) const {
        std::lock_guard<std::mutex> lock(mu_);
        if (!ptr_) {
            throw nb::value_error(closed_msg);
        }
        return ptr_;
    }

private:
    explicit SharedHandle(std::shared_ptr<T> p) noexcept : ptr_(std::move(p)) {}

    mutable std::mutex mu_;
    std::shared_ptr<T> ptr_;
};

#ifdef EIDOS_HAS_CSS_SIGNATURES
struct CssStoreDeleter {
    void operator()(eidos_css_store_t *s) const noexcept { eidos_css_store_free(s); }
};
struct CssCStringDeleter {
    void operator()(char *s) const noexcept { eidos_css_free_string(s); }
};
using UniqueCssStore = std::unique_ptr<eidos_css_store_t, CssStoreDeleter>;
using UniqueCssCString = std::unique_ptr<char, CssCStringDeleter>;
#endif

[[nodiscard]] inline std::string take_c_string(char *raw, const char *err_msg) {
    UniqueCString guard(raw);
    if (!guard) {
        throw std::runtime_error(err_msg);
    }
    return std::string(guard.get());
}

#ifdef EIDOS_HAS_CSS_SIGNATURES
[[nodiscard]] inline std::string take_css_c_string(char *raw, const char *err_msg) {
    UniqueCssCString guard(raw);
    if (!guard) {
        throw std::runtime_error(err_msg);
    }
    return std::string(guard.get());
}
#endif

[[nodiscard]] inline std::string extract_bytes_or_str(nb::handle obj) {
    if (nb::isinstance<nb::str>(obj)) {
        return nb::cast<std::string>(obj);
    }
    if (nb::isinstance<nb::bytes>(obj)) {
        auto b = nb::cast<nb::bytes>(obj);
        return std::string(b.c_str(), b.size());
    }
    throw nb::type_error("Expected str or bytes");
}

[[nodiscard]] inline std::vector<std::string> extract_buffer_list(const std::vector<nb::object> &items) {
    std::vector<std::string> out;
    out.reserve(items.size());
    for (const auto &item : items) {
        out.push_back(extract_bytes_or_str(item));
    }
    return out;
}

} // namespace eidos_py
