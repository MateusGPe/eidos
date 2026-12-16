#pragma once

#include "eval/anchor_locator.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"
#include "model.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace eidos::eval {

/// Optional observer interface for decoupling record extraction from diagnostics collection.
struct EvalObserver {
    virtual ~EvalObserver() = default;
    virtual void begin_record(uint32_t rec_idx) noexcept = 0;
    virtual void record_value(
        int32_t slot_id,
        std::string_view val,
        std::string_view attr_name = "") noexcept = 0;
    virtual void record_simhash(uint64_t sig) noexcept = 0;
};

struct ResolvedSchemaNode {
    uint32_t tag_id = 0;
    bool all_classes_present = true;
    uint32_t class_id_offset = 0;
    uint16_t class_id_len = 0;
    uint32_t attr_id_offset = 0;
    uint16_t attr_id_len = 0;
    uint32_t child_resolved_base = 0;
    uint32_t variant_resolved_base = 0;
};

struct EvalWorkspace {
    std::vector<uint32_t> child_buf;
    std::vector<ResolvedSchemaNode> resolved_nodes;
    std::vector<uint32_t> resolved_class_ids;
    std::vector<uint32_t> resolved_attr_ids;
    std::string text_scratch;
    std::string json_out;
    EvalObserver *diag = nullptr;
    bool normalize_values = false;
    std::string_view base_url;
    bool enable_bipartite_slot_matching = false;
};

struct PrimaryLocateResult {
    const CompiledModel *active_model = nullptr;
    ContainerLocateResult loc;
};

[[nodiscard]] PrimaryLocateResult locate_primary_or_cluster(
    const CompiledModel &model,
    const FlatDom &dom,
    const StringInterner &interner);

void append_regions_json(
    const CompiledModel &model,
    const FlatDom &dom,
    const StringInterner &interner,
    EvalWorkspace &ws);

[[nodiscard]] size_t extract_records_core(
    const CompiledModel &model,
    const FlatDom &dom,
    const StringInterner &interner,
    const ContainerLocateResult &loc,
    EvalWorkspace &ws);

} // namespace eidos::eval
