#include "induction/hungarian_matcher.hpp"

#include <algorithm>
#include <limits>

namespace eidos {

std::vector<int32_t> solve_hungarian_assignment(
    const std::vector<int64_t> &cost_matrix,
    uint32_t rows,
    uint32_t cols,
    int64_t reject_cost) {
    std::vector<int32_t> result(rows, -1);
    if (rows == 0 || cols == 0 || cost_matrix.size() < static_cast<size_t>(rows) * cols) {
        return result;
    }

    const uint32_t n = std::max(rows, cols);
    constexpr int64_t kMaxCost = std::numeric_limits<int64_t>::max() / 16;
    constexpr int64_t kInf = std::numeric_limits<int64_t>::max() / 4;
    const int64_t eff_reject = std::clamp(reject_cost, -kMaxCost, kMaxCost);

    // 1-indexed potentials and matching arrays for classic O(n^3) Kuhn-Munkres.
    std::vector<int64_t> u(n + 1, 0);
    std::vector<int64_t> v(n + 1, 0);
    std::vector<uint32_t> p(n + 1, 0);
    std::vector<uint32_t> way(n + 1, 0);
    std::vector<int64_t> minv(n + 1, kInf);
    std::vector<uint8_t> used(n + 1, 0);

    auto get_cost = [&](uint32_t r1, uint32_t c1) -> int64_t {
        if (r1 <= rows && c1 <= cols) {
            const int64_t raw = cost_matrix[static_cast<size_t>(r1 - 1) * cols + (c1 - 1)];
            if (raw >= reject_cost) {
                return eff_reject;
            }
            return std::clamp(raw, -kMaxCost, eff_reject);
        }
        return eff_reject;
    };

    for (uint32_t i = 1; i <= n; ++i) {
        p[0] = i;
        uint32_t j0 = 0;
        std::fill(minv.begin(), minv.end(), kInf);
        std::fill(used.begin(), used.end(), 0);

        do {
            used[j0] = 1;
            const uint32_t i0 = p[j0];
            int64_t delta = kInf;
            uint32_t j1 = 0;

            for (uint32_t j = 1; j <= n; ++j) {
                if (used[j]) continue;
                const int64_t cur = get_cost(i0, j) - u[i0] - v[j];
                if (cur < minv[j]) {
                    minv[j] = cur;
                    way[j] = j0;
                }
                if (minv[j] < delta) {
                    delta = minv[j];
                    j1 = j;
                }
            }

            for (uint32_t j = 0; j <= n; ++j) {
                if (used[j]) {
                    u[p[j]] += delta;
                    v[j] -= delta;
                } else {
                    minv[j] -= delta;
                }
            }
            j0 = j1;
        } while (p[j0] != 0);

        do {
            const uint32_t j1 = way[j0];
            p[j0] = p[j1];
            j0 = j1;
        } while (j0 != 0);
    }

    for (uint32_t j = 1; j <= cols; ++j) {
        if (p[j] >= 1 && p[j] <= rows) {
            const uint32_t r = p[j] - 1;
            const uint32_t c = j - 1;
            if (cost_matrix[static_cast<size_t>(r) * cols + c] < reject_cost) {
                result[r] = static_cast<int32_t>(c);
            }
        }
    }
    return result;
}

bool has_permutation_crossing(const std::vector<int32_t> &assignment) noexcept {
    int32_t prev = -1;
    for (int32_t col : assignment) {
        if (col < 0) continue;
        if (col <= prev) {
            return true;
        }
        prev = col;
    }
    return false;
}

} // namespace eidos
