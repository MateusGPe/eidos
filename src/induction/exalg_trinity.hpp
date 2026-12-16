#pragma once

#include "flat_dom.hpp"
#include "interner.hpp"

#include <vector>

namespace eidos::induction {

/// EXALG + Trinity multi-page template induction pre-pass:
/// Identifies invariant template-chrome subtrees (identical Merkle hash across all docs)
/// via cross-document equivalence classes and prunes them from the returned FlatDoms
/// so alignment and slot classification focus on variable data regions.
[[nodiscard]] std::vector<FlatDom> exalg_trinity_prune_chrome(
    const std::vector<FlatDom> &doms,
    const StringInterner &interner);

} // namespace eidos::induction
