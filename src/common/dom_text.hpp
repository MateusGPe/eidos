#pragma once

#include "flat_dom.hpp"

#include <cstdint>
#include <string>

namespace eidos::common {

/// Clears `out` and appends space-joined text of all TEXT descendants of `node_idx`.
void append_subtree_text(const FlatDom &dom, uint32_t node_idx, std::string &out);

/// Clears `out` and appends space-joined text of direct TEXT children of `node_idx`.
void append_direct_text(const FlatDom &dom, uint32_t node_idx, std::string &out);

} // namespace eidos::common
