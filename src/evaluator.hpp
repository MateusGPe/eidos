#pragma once

#include "flat_dom.hpp"
#include "interner.hpp"
#include "mdr_cluster.hpp"
#include "model.hpp"

#include <string>
#include <vector>

namespace eidos {

/// Builds the invariant container specification and relative anchor chain from training docs.
[[nodiscard]] ContainerSpec build_container_spec(
    const std::vector<FlatDom> &doms,
    const StringInterner &interner,
    const ContainerCandidate &cand,
    bool ignore_hashed_classes);

/// Fast native extraction runtime over a single FlatDom arena, returning JSON `{"records":[...]}`.
[[nodiscard]] std::string extract_to_json(
    const CompiledModel &model,
    const FlatDom &dom,
    const StringInterner &interner);

} // namespace eidos
