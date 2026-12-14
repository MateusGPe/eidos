#include "evaluator.hpp"

#include "classifier.hpp"
#include "common/json_escape.hpp"
#include "eval/anchor_locator.hpp"
#include "eval/record_extractor.hpp"
#include "fingerprint.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace eidos {
namespace {

struct SlotDiagStat {
    uint32_t populated_records = 0;
    uint32_t total_values = 0;
    uint32_t conforming_values = 0;
    uint32_t last_seen_record = UINT32_MAX;
};

struct DiagCollector final : public eval::EvalObserver {
    const CompiledModel *model = nullptr;
    std::vector<SlotDiagStat> slot_stats;
    uint32_t current_record_idx = 0;
    uint64_t simhash_sum = 0;
    uint8_t max_simhash_hamming = 0;
    uint32_t simhash_count = 0;

    explicit DiagCollector(const CompiledModel &m)
        : model(&m), slot_stats(m.slots.size()) {}

    void begin_record(uint32_t rec_idx) noexcept override {
        current_record_idx = rec_idx;
    }

    void record_value(
        int32_t slot_id,
        std::string_view val,
        std::string_view attr_name = "") noexcept override {
        if (slot_id < 0 || static_cast<size_t>(slot_id) >= slot_stats.size()) {
            return;
        }
        auto &st = slot_stats[static_cast<size_t>(slot_id)];
        if (st.last_seen_record != current_record_idx) {
            st.last_seen_record = current_record_idx;
            st.populated_records += 1;
        }
        st.total_values += 1;
        if (value_matches_slot_type(val, model->slots[static_cast<size_t>(slot_id)].inferred_type, attr_name)) {
            st.conforming_values += 1;
        }
    }

    void record_simhash(uint64_t sig) noexcept override {
        if (!model->baseline.has_baseline) {
            return;
        }
        const uint8_t d = hamming_distance(sig, model->baseline.centroid_simhash);
        simhash_sum += d;
        if (d > max_simhash_hamming) {
            max_simhash_hamming = d;
        }
        simhash_count += 1;
    }
};

void append_float(std::string &out, double val) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.4f", val);
    out.append(buf);
}

void append_diagnostics_object(
    std::string &out,
    const CompiledModel &model,
    const eval::ContainerLocateResult &loc,
    size_t rec_count,
    const DiagCollector &diag,
    const DiagConfig &cfg,
    const std::vector<std::string> &extra_gates) {
    const bool container_found = (loc.container_idx != EIDOS_NO_NODE);
    const uint8_t eff_max_hamming = (cfg.max_simhash_hamming > 0)
        ? cfg.max_simhash_hamming
        : model.simhash_max_hamming;
    const double avg_hamming = (diag.simhash_count > 0)
        ? static_cast<double>(diag.simhash_sum) / static_cast<double>(diag.simhash_count)
        : 0.0;

    std::vector<std::string> failed_gates = extra_gates;
    if (!container_found &&
        std::find(failed_gates.begin(), failed_gates.end(), "container_not_found") == failed_gates.end()) {
        failed_gates.emplace_back("container_not_found");
    }
    if (rec_count < cfg.min_record_count && container_found) {
        failed_gates.emplace_back("min_record_count");
    }

    for (size_t i = 0; i < model.slots.size(); ++i) {
        const auto &sm = model.slots[i];
        const auto &st = diag.slot_stats[i];
        const double fill_rate = (rec_count > 0)
            ? static_cast<double>(st.populated_records) / static_cast<double>(rec_count)
            : 0.0;
        const double type_conf = (st.total_values > 0)
            ? static_cast<double>(st.conforming_values) / static_cast<double>(st.total_values)
            : 1.0;

        if (sm.required && rec_count > 0 && fill_rate + 1e-6 < static_cast<double>(cfg.min_required_fill_rate)) {
            failed_gates.push_back("required_slot_fill_rate:" + sm.name);
        }
        if (sm.inferred_type != SlotType::TEXT &&
            sm.inferred_type != SlotType::CLASS_LIST &&
            st.total_values > 0 &&
            type_conf + 1e-6 < static_cast<double>(cfg.min_type_conformance)) {
            failed_gates.push_back("slot_type_drift:" + sm.name);
        }
    }

    if (model.baseline.has_baseline && diag.simhash_count > 0 &&
        avg_hamming > static_cast<double>(eff_max_hamming)) {
        failed_gates.emplace_back("structural_simhash_drift");
    }

    if (model.baseline.has_baseline && diag.simhash_count > 0 &&
        static_cast<uint32_t>(diag.max_simhash_hamming) > 2U * static_cast<uint32_t>(eff_max_hamming)) {
        failed_gates.emplace_back("outlier_simhash_drift");
    }

    if (cfg.max_cardinality_drop_ratio > 0.0f &&
        model.baseline.has_baseline &&
        model.baseline.train_record_count_min > 0 &&
        container_found) {
        const double min_expected = static_cast<double>(model.baseline.train_record_count_min) *
            (1.0 - static_cast<double>(cfg.max_cardinality_drop_ratio));
        if (static_cast<double>(rec_count) + 1e-6 < min_expected) {
            failed_gates.emplace_back("cardinality_drop");
        }
    }

    const bool healthy = failed_gates.empty();
    out.append(",\"diagnostics\":{\"healthy\":");
    out.append(healthy ? "true" : "false");

    out.append(",\"failed_gates\":[");
    for (size_t i = 0; i < failed_gates.size(); ++i) {
        if (i > 0) out.push_back(',');
        common::append_json_escaped(out, failed_gates[i]);
    }
    out.append("],\"container\":{\"found\":");
    out.append(container_found ? "true" : "false");
    out.append(",\"matched_via_anchor\":");
    out.append(loc.matched_via_anchor ? "true" : "false");
    out.append(",\"broken_anchor_step\":");
    out.append(std::to_string(loc.broken_anchor_step));
    out.append(",\"anchor_step_count\":");
    out.append(std::to_string(loc.anchor_step_count));

    out.append("},\"structural_drift\":{\"has_baseline\":");
    out.append(model.baseline.has_baseline ? "true" : "false");
    out.append(",\"avg_simhash_hamming\":");
    append_float(out, avg_hamming);
    out.append(",\"max_simhash_hamming\":");
    out.append(std::to_string(diag.max_simhash_hamming));
    out.append(",\"threshold\":");
    out.append(std::to_string(eff_max_hamming));

    const int64_t baseline_min = model.baseline.has_baseline
        ? static_cast<int64_t>(model.baseline.train_record_count_min)
        : 0;
    const int64_t baseline_max = model.baseline.has_baseline
        ? static_cast<int64_t>(model.baseline.train_record_count_max)
        : 0;
    const int64_t delta = model.baseline.has_baseline
        ? (static_cast<int64_t>(rec_count) - baseline_min)
        : 0;

    out.append("},\"cardinality\":{\"extracted_records\":");
    out.append(std::to_string(rec_count));
    out.append(",\"baseline_min\":");
    out.append(std::to_string(baseline_min));
    out.append(",\"baseline_max\":");
    out.append(std::to_string(baseline_max));
    out.append(",\"delta\":");
    out.append(std::to_string(delta));

    out.append("},\"slots\":[");
    for (size_t i = 0; i < model.slots.size(); ++i) {
        if (i > 0) out.push_back(',');
        const auto &sm = model.slots[i];
        const auto &st = diag.slot_stats[i];
        const double fill_rate = (rec_count > 0)
            ? static_cast<double>(st.populated_records) / static_cast<double>(rec_count)
            : 0.0;
        const double type_conf = (st.total_values > 0)
            ? static_cast<double>(st.conforming_values) / static_cast<double>(st.total_values)
            : 1.0;

        out.append("{\"name\":");
        common::append_json_escaped(out, sm.name);
        out.append(",\"required\":");
        out.append(sm.required ? "true" : "false");
        out.append(",\"expected_type\":");
        common::append_json_escaped(out, slot_type_name(sm.inferred_type));
        out.append(",\"populated_records\":");
        out.append(std::to_string(st.populated_records));
        out.append(",\"fill_rate\":");
        append_float(out, fill_rate);
        out.append(",\"type_conformance\":");
        append_float(out, type_conf);
        out.push_back('}');
    }
    out.append("]}}");
}

} // namespace

std::string extract_with_diagnostics_json(
    const CompiledModel &model,
    FlatDom &dom,
    const StringInterner &interner,
    const DiagConfig &cfg) {
    if (model.baseline.has_baseline) {
        compute_simhashes(dom, interner, model.ignore_hashed_classes);
    }

    const eval::PrimaryLocateResult primary = eval::locate_primary_or_cluster(model, dom, interner);
    const CompiledModel &active_model = *primary.active_model;
    if (active_model.baseline.has_baseline && !model.baseline.has_baseline) {
        compute_simhashes(dom, interner, active_model.ignore_hashed_classes);
    }

    DiagCollector diag(active_model);
    eval::EvalWorkspace ws;
    ws.child_buf.reserve(64);
    ws.text_scratch.reserve(256);
    ws.json_out.reserve(dom.text_arena.size() + 1024);
    ws.diag = &diag;

    const size_t rec_count = eval::extract_records_core(active_model, dom, interner, primary.loc, ws);
    ws.diag = nullptr;
    eval::append_regions_json(model, dom, interner, ws);
    append_diagnostics_object(ws.json_out, active_model, primary.loc, rec_count, diag, cfg, {});
    return std::move(ws.json_out);
}

std::string build_unhealthy_diag_json(
    const CompiledModel &model,
    std::string_view failed_gate) {
    DiagCollector diag(model);
    eval::ContainerLocateResult loc;
    loc.anchor_step_count = static_cast<uint32_t>(model.container.anchor_path.size());
    std::string out = "{\"records\":[]";
    std::vector<std::string> gates;
    if (!failed_gate.empty()) {
        gates.emplace_back(failed_gate);
    }
    append_diagnostics_object(out, model, loc, 0, diag, DiagConfig{}, gates);
    return out;
}

} // namespace eidos
