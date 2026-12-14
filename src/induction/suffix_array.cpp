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

    std::vector<uint32_t> rk(n);
    std::vector<uint32_t> tmp(n);
    for (size_t i = 0; i < n; ++i) {
        rk[i] = seq[i];
    }

    // Coordinate-compress initial ranks so rk[i] + 1 fits in uint32_t (0 reserved for out-of-bounds).
    std::sort(sa.begin(), sa.end(), [&](uint32_t a, uint32_t b) {
        return seq[a] < seq[b];
    });
    tmp[sa[0]] = 1;
    for (size_t i = 1; i < n; ++i) {
        tmp[sa[i]] = tmp[sa[i - 1]] + (seq[sa[i]] != seq[sa[i - 1]] ? 1u : 0u);
    }
    rk.swap(tmp);
    if (rk[sa[n - 1]] == static_cast<uint32_t>(n)) {
        return sa;
    }

    struct KeyIdx {
        uint64_t key;
        uint32_t idx;
    };
    std::vector<KeyIdx> items(n);

    for (size_t k = 1; k < n; k <<= 1) {
        for (size_t i = 0; i < n; ++i) {
            const uint32_t r2 = (i + k < n) ? rk[i + k] : 0u;
            items[i] = KeyIdx{(static_cast<uint64_t>(rk[i]) << 32) | r2, static_cast<uint32_t>(i)};
        }
        std::sort(items.begin(), items.end(), [](const KeyIdx &a, const KeyIdx &b) noexcept {
            return a.key < b.key;
        });

        for (size_t i = 0; i < n; ++i) {
            sa[i] = items[i].idx;
        }
        tmp[sa[0]] = 1;
        for (size_t i = 1; i < n; ++i) {
            tmp[sa[i]] = tmp[sa[i - 1]] + (items[i].key != items[i - 1].key ? 1u : 0u);
        }
        rk.swap(tmp);
        if (rk[sa[n - 1]] == static_cast<uint32_t>(n)) {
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
