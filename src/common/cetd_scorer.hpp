#pragma once

#include "flat_dom.hpp"
#include "interner.hpp"

#include <cstdint>
#include <vector>

namespace eidos::common {

/// Computes a per-node CETD (Composite Text Density) boilerplate mask (1 = boilerplate, 0 = content).
[[nodiscard]] std::vector<uint8_t> compute_cetd_boilerplate_mask(
    const FlatDom &dom,
    const StringInterner &interner);

/// Unlinks top-most CETD boilerplate subtrees in-place from a FlatDom.
void prune_cetd_boilerplate(FlatDom &dom, const StringInterner &interner);

} // namespace eidos::common
