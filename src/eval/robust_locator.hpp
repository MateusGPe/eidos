#pragma once

#include "flat_dom.hpp"
#include "interner.hpp"
#include "mdr_cluster.hpp"
#include "model.hpp"

#include <vector>

namespace eidos::eval {

/// Synthesizes prioritized Robula+ / Montoto robust locator candidates for a container.
[[nodiscard]] std::vector<RobustLocatorCandidate> synthesize_robust_locators(
    const std::vector<FlatDom> &doms,
    const StringInterner &interner,
    const ContainerCandidate &cand,
    bool ignore_hashed_classes);

/// Evaluates stored robust locators in priority order to recover a drifted container node.
[[nodiscard]] uint32_t locate_via_robust_locators(
    const CompiledModel &model,
    const FlatDom &dom,
    const StringInterner &interner);

} // namespace eidos::eval
