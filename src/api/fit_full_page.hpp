#pragma once

#include "eidos.h"
#include "classifier.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"
#include "mdr_cluster.hpp"
#include "model.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace eidos::api {

std::string derive_region_name(
    const std::vector<eidos::FlatDom> &doms,
    const eidos::StringInterner &interner,
    const eidos::ContainerCandidate &cand,
    size_t rank_idx);

std::vector<eidos::FlatDom> make_masked_doms(
    const std::vector<eidos::FlatDom> &doms,
    const eidos::StringInterner &interner,
    const std::vector<eidos::ContainerCandidate> &mask_cands,
    bool preserve_page_chrome = false);

eidos_model_t *run_iterative_full_page_fit(
    const std::vector<eidos::FlatDom> &doms,
    const eidos::StringInterner &interner,
    const eidos_config_t &cfg,
    const eidos::MdrConfig &mdr_cfg,
    const std::vector<std::string> &seeds,
    const std::vector<eidos::LabeledSeed> &labeled);

} // namespace eidos::api
