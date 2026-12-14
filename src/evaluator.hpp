#pragma once

#include "context/runtime_context.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"
#include "mdr_cluster.hpp"
#include "model.hpp"

#include <string>
#include <vector>

namespace eidos::eval {
struct EvalWorkspace;
}

namespace eidos {

struct DiagConfig {
    float min_required_fill_rate = 0.90f;
    float min_type_conformance = 0.80f;
    uint8_t max_simhash_hamming = 0; // 0 => inherit model.simhash_max_hamming
    uint32_t min_record_count = 1;
    float max_cardinality_drop_ratio = 0.0f;
};

/// Builds the invariant container specification and relative anchor chain from training docs.
[[nodiscard]] ContainerSpec build_container_spec(
    const std::vector<FlatDom> &doms,
    const StringInterner &interner,
    const ContainerCandidate &cand,
    bool ignore_hashed_classes,
    const CompiledContext &ctx = RuntimeContext::default_snapshot());

/// Fast native extraction runtime over a single FlatDom arena, returning JSON `{"records":[...]}`.
[[nodiscard]] std::string extract_to_json(
    const CompiledModel &model,
    const FlatDom &dom,
    const StringInterner &interner);

/// Scratch-reusing extraction returning a view into `ws.json_out`.
[[nodiscard]] std::string_view extract_to_json_into(
    const CompiledModel &model,
    const FlatDom &dom,
    const StringInterner &interner,
    eval::EvalWorkspace &ws);

/// Diagnostic extraction returning `{"records":[...],"diagnostics":{...}}` with Exam Gate verdicts.
[[nodiscard]] std::string extract_with_diagnostics_json(
    const CompiledModel &model,
    FlatDom &dom,
    const StringInterner &interner,
    const DiagConfig &cfg);

/// Emits a valid unhealthy diagnostics JSON when HTML parsing/ingestion fails.
[[nodiscard]] std::string build_unhealthy_diag_json(
    const CompiledModel &model,
    std::string_view failed_gate);

} // namespace eidos
