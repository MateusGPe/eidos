#pragma once

#include <array>
#include <string_view>

namespace eidos::packs {

struct BootstrapFramework {
    static constexpr std::array<std::string_view, 25> kGenericClasses = {
        "container", "container-fluid", "row", "col",
        "card", "card-body", "card-header", "card-footer",
        "list-group", "list-group-item", "input-group", "btn-group",
        "d-flex", "d-grid", "d-block", "d-inline", "d-inline-block",
        "d-inline-flex", "d-none", "clearfix", "visually-hidden",
        "sr-only", "stretched-link", "vstack", "hstack"
    };

    static constexpr std::array<std::string_view, 26> kUtilityClassPrefixes = {
        "col-", "row-cols-", "offset-", "order-", "container-",
        "d-", "g-", "gx-", "gy-", "gap-",
        "m-", "mt-", "mb-", "ms-", "me-", "mx-", "my-",
        "p-", "pt-", "pb-", "ps-", "pe-", "px-", "py-",
        "fs-", "fw-"
    };

    static constexpr std::array<std::string_view, 9> kTransientStateClasses = {
        "show", "fade", "collapsing", "collapsed",
        "active", "disabled", "is-valid", "is-invalid", "was-validated"
    };

    static constexpr std::array<std::string_view, 6> kCssShortSemanticTokens = {
        "row", "col", "btn", "nav", "tab", "vr"
    };

    static constexpr std::array<std::string_view, 12> kCssSemanticPrefixes = {
        "btn", "nav", "col-", "row", "card", "form-",
        "input-", "list-group", "modal", "dropdown", "navbar", "badge"
    };

    static inline std::string_view strip_variants(std::string_view cls) noexcept {
        return cls;
    }

    static inline bool is_utility_class(std::string_view lower_cls) noexcept {
        if (lower_cls.size() < 3) {
            return false;
        }
        switch (lower_cls.front()) {
            case 'a':
                return lower_cls.starts_with("align-items-") ||
                       lower_cls.starts_with("align-self-") ||
                       lower_cls.starts_with("align-content-");
            case 'b':
                return lower_cls.starts_with("bg-") || lower_cls.starts_with("border-");
            case 'c':
                return lower_cls.starts_with("col-") || lower_cls.starts_with("container-");
            case 'd':
                return lower_cls.starts_with("d-");
            case 'f':
                return lower_cls.starts_with("flex-") || lower_cls.starts_with("fs-") ||
                       lower_cls.starts_with("fw-") || lower_cls.starts_with("float-");
            case 'g':
                return lower_cls.starts_with("g-") || lower_cls.starts_with("gx-") ||
                       lower_cls.starts_with("gy-") || lower_cls.starts_with("gap-");
            case 'h':
                return lower_cls.starts_with("h-");
            case 'j':
                return lower_cls.starts_with("justify-content-");
            case 'l':
                return lower_cls.starts_with("lh-");
            case 'm':
                return lower_cls.starts_with("m-") || lower_cls.starts_with("mt-") ||
                       lower_cls.starts_with("mb-") || lower_cls.starts_with("ms-") ||
                       lower_cls.starts_with("me-") || lower_cls.starts_with("mx-") ||
                       lower_cls.starts_with("my-");
            case 'o':
                return lower_cls.starts_with("order-") || lower_cls.starts_with("offset-") ||
                       lower_cls.starts_with("opacity-") || lower_cls.starts_with("overflow-");
            case 'p':
                return lower_cls.starts_with("p-") || lower_cls.starts_with("pt-") ||
                       lower_cls.starts_with("pb-") || lower_cls.starts_with("ps-") ||
                       lower_cls.starts_with("pe-") || lower_cls.starts_with("px-") ||
                       lower_cls.starts_with("py-") || lower_cls.starts_with("position-");
            case 'r':
                return lower_cls.starts_with("row-cols-") || lower_cls.starts_with("rounded-") ||
                       lower_cls.starts_with("ratio-");
            case 's':
                return lower_cls.starts_with("shadow-");
            case 't': {
                if (!lower_cls.starts_with("text-")) return false;
                const std::string_view rest = lower_cls.substr(5);
                return rest == "start" || rest == "end" || rest == "center" ||
                       rest == "left" || rest == "right" || rest == "primary" ||
                       rest == "secondary" || rest == "success" || rest == "danger" ||
                       rest == "warning" || rest == "info" || rest == "light" ||
                       rest == "dark" || rest == "muted" || rest == "white" ||
                       rest == "black" || rest == "reset" || rest == "wrap" ||
                       rest == "nowrap" || rest == "truncate" || rest == "break" ||
                       rest == "lowercase" || rest == "uppercase" || rest == "capitalize" ||
                       rest.find('-') != std::string_view::npos;
            }
            case 'w':
                return lower_cls.starts_with("w-");
            default:
                return false;
        }
    }

    static inline bool is_known_hash(std::string_view) noexcept {
        return false;
    }
};

} // namespace eidos::packs
