#pragma once

#include "eidos_css.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"

#include <Document.h>
#include <jsoncons/json.hpp>

#include <span>
#include <string>
#include <string_view>
#include <vector>

struct eidos_css_store {
    eidos::css::CssSignatureStore impl;
};

namespace eidos::css::detail {

/// Analyze CSS buffers and already-parsed Document/FlatDom pairs without re-parsing HTML.
/// Note: computes merkle hashes and simhashes on `doms` if not already computed, restoring
/// original `class_token_ids` before returning.
[[nodiscard]] CssSignatureStore analyze_css_from_docs(
    const std::vector<std::string_view> &css_buffers,
    std::span<const Document *const> docs,
    std::span<FlatDom> doms,
    StringInterner &interner,
    const CssSignatureStore *reference_store,
    const CssAnalyzeConfig &cfg);

/// Serialize a CssSignatureStore into a jsoncons::json object.
[[nodiscard]] jsoncons::json css_store_to_json(const CssSignatureStore &store);

/// Deserialize a CssSignatureStore from a jsoncons::json object.
[[nodiscard]] bool css_store_from_json(
    const jsoncons::json &root,
    CssSignatureStore &out,
    std::string *error = nullptr);

} // namespace eidos::css::detail
