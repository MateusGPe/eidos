#include "mdr_cluster.hpp"

#include <algorithm>
#include <numeric>
#include <vector>

namespace eidos {

std::vector<uint32_t> build_suffix_array(std::span<const uint32_t> seq) {
    const size_t n = seq.size();
    std::vector<uint32_t> sa(n);
    if (n == 0) {
        return sa;
    }
    std::iota(sa.begin(), sa.end(), 0);
    if (n == 1) {
        return sa;
    }

    std::vector<int64_t> rk(n);
    std::vector<int64_t> tmp(n);
    for (size_t i = 0; i < n; ++i) {
        rk[i] = static_cast<int64_t>(seq[i]);
    }

    for (size_t k = 1; k < n; k <<= 1) {
        auto cmp = [&](uint32_t a, uint32_t b) {
            if (rk[a] != rk[b]) {
                return rk[a] < rk[b];
            }
            const int64_t ra = (a + k < n) ? rk[a + k] : -1;
            const int64_t rb = (b + k < n) ? rk[b + k] : -1;
            return ra < rb;
        };
        std::sort(sa.begin(), sa.end(), cmp);

        tmp[sa[0]] = 0;
        for (size_t i = 1; i < n; ++i) {
            tmp[sa[i]] = tmp[sa[i - 1]] + (cmp(sa[i - 1], sa[i]) ? 1 : 0);
        }
        rk.swap(tmp);
        if (rk[sa[n - 1]] == static_cast<int64_t>(n - 1)) {
            break;
        }
    }
    return sa;
}

std::vector<uint32_t> build_lcp_array(
    std::span<const uint32_t> seq,
    std::span<const uint32_t> sa) {
    const size_t n = seq.size();
    std::vector<uint32_t> lcp(n, 0);
    if (n <= 1 || sa.size() != n) {
        return lcp;
    }

    std::vector<uint32_t> rank(n, 0);
    for (size_t i = 0; i < n; ++i) {
        rank[sa[i]] = static_cast<uint32_t>(i);
    }

    uint32_t k = 0;
    for (size_t i = 0; i < n; ++i) {
        const uint32_t r = rank[i];
        if (r == 0) {
            k = 0;
            continue;
        }
        const uint32_t j = sa[r - 1];
        while (i + k < n && j + k < n && seq[i + k] == seq[j + k]) {
            ++k;
        }
        lcp[r] = k;
        if (k > 0) {
            --k;
        }
    }
    return lcp;
}

} // namespace eidos
