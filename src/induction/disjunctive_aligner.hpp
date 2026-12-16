#pragma once

#include "aligner_stm.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"
#include "mdr_cluster.hpp"

#include <vector>

namespace eidos {

/// Clusters `candidate.instances` into structurally distinct variant groups (FiVaTech-style OR
/// induction). If 2+ distinct variant clusters are detected, builds a disjunctive `SchemaNode`
/// (`is_disjunction = true`) with aligned `variants` and returns `true`.
/// Otherwise returns `false` so standard single-schema alignment proceeds.
[[nodiscard]] bool try_align_disjunctive_records(
    const std::vector<FlatDom> &doms,
    const StringInterner &interner,
    const ContainerCandidate &candidate,
    const AlignerConfig &cfg,
    SchemaNode &out_schema);

} // namespace eidos
