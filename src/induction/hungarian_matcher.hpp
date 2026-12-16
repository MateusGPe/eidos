#pragma once

#include <cstdint>
#include <vector>

namespace eidos {

/// Deterministic O(max(R, C)^3) min-cost bipartite assignment (Kuhn-Munkres / Hungarian).
/// `cost_matrix` is row-major of size `rows * cols`.
/// Returns a vector of length `rows` where `out[r]` is the assigned column index in `[0, cols - 1]`,
/// or `-1` if row `r` is left unmatched (when `rows > cols` or assigned cost >= `reject_cost`).
[[nodiscard]] std::vector<int32_t> solve_hungarian_assignment(
    const std::vector<int64_t> &cost_matrix,
    uint32_t rows,
    uint32_t cols,
    int64_t reject_cost);

/// Returns true if the assigned column indices in `assignment` (ignoring `-1`) are not strictly increasing.
[[nodiscard]] bool has_permutation_crossing(const std::vector<int32_t> &assignment) noexcept;

} // namespace eidos
