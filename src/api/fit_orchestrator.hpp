#pragma once

#include "eidos.h"
#include "classifier.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"
#include "mdr_cluster.hpp"
#include "model.hpp"

#include <memory>
#include <string>
#include <vector>

namespace eidos::api {

std::unique_ptr<eidos::CompiledModel> compile_candidate_model(
    const std::vector<eidos::FlatDom> &doms,
    const eidos::StringInterner &interner,
    const eidos_config_t &cfg,
    const eidos::ContainerCandidate &cand,
    const std::vector<std::string> &seeds,
    const std::vector<eidos::LabeledSeed> &labeled,
    std::string region_name);

eidos_model_t *fit_from_flat_doms(
    std::vector<eidos::FlatDom> &doms,
    eidos::StringInterner &interner,
    const eidos_config_t &cfg);

} // namespace eidos::api
