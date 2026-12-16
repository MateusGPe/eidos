#include "mdr_cluster.hpp"

#include <algorithm>
#include <numeric>
#include <vector>

namespace eidos {
namespace {

void induced_sort(
    const std::vector<uint32_t> &s,
    std::vector<uint32_t> &sa,
    const std::vector<uint8_t> &is_s,
    std::vector<uint32_t> &bkt,
    const std::vector<uint32_t> &cnt,
    uint32_t alphabet_size) {
    const size_t n = s.size();
    // L-type pass (left to right)
    bkt[0] = 0;
    for (uint32_t c = 1; c < alphabet_size; ++c) {
        bkt[c] = bkt[c - 1] + cnt[c - 1];
    }
    for (size_t i = 0; i < n; ++i) {
        const uint32_t p = sa[i];
        if (p != UINT32_MAX && p > 0 && !is_s[p - 1]) {
            sa[bkt[s[p - 1]]++] = p - 1;
        }
    }

    // S-type pass (right to left)
    bkt[0] = cnt[0];
    for (uint32_t c = 1; c < alphabet_size; ++c) {
        bkt[c] = bkt[c - 1] + cnt[c];
    }
    for (size_t i = n; i-- > 0;) {
        const uint32_t p = sa[i];
        if (p != UINT32_MAX && p > 0 && is_s[p - 1]) {
            sa[--bkt[s[p - 1]]] = p - 1;
        }
    }
}

std::vector<uint32_t> sais_core(const std::vector<uint32_t> &s, uint32_t alphabet_size) {
    const size_t n = s.size();
    if (n == 1) {
        return {0};
    }
    if (n == 2) {
        return (s[0] < s[1]) ? std::vector<uint32_t>{0, 1} : std::vector<uint32_t>{1, 0};
    }

    std::vector<uint8_t> is_s(n, 0);
    is_s[n - 1] = 1;
    for (size_t i = n - 1; i-- > 0;) {
        if (s[i] < s[i + 1]) {
            is_s[i] = 1;
        } else if (s[i] == s[i + 1]) {
            is_s[i] = is_s[i + 1];
        } else {
            is_s[i] = 0;
        }
    }

    auto is_lms = [&](size_t i) noexcept -> bool {
        return i > 0 && is_s[i] && !is_s[i - 1];
    };

    std::vector<uint32_t> lms_pos;
    lms_pos.reserve(n / 2 + 1);
    for (size_t i = 1; i < n; ++i) {
        if (is_lms(i)) {
            lms_pos.push_back(static_cast<uint32_t>(i));
        }
    }

    std::vector<uint32_t> cnt(alphabet_size, 0);
    for (uint32_t ch : s) {
        cnt[ch] += 1;
    }
    std::vector<uint32_t> bkt(alphabet_size, 0);

    std::vector<uint32_t> sa(n, UINT32_MAX);
    bkt[0] = cnt[0];
    for (uint32_t c = 1; c < alphabet_size; ++c) {
        bkt[c] = bkt[c - 1] + cnt[c];
    }
    for (uint32_t p : lms_pos) {
        sa[--bkt[s[p]]] = p;
    }

    induced_sort(s, sa, is_s, bkt, cnt, alphabet_size);

    const size_t lms_count = lms_pos.size();
    std::vector<uint32_t> lms_names(n, UINT32_MAX);
    uint32_t cur_name = 0;
    uint32_t prev_lms = UINT32_MAX;
    for (size_t i = 0; i < n; ++i) {
        const uint32_t p = sa[i];
        if (!is_lms(p)) continue;
        if (prev_lms == UINT32_MAX) {
            lms_names[p] = cur_name;
            prev_lms = p;
            continue;
        }
        bool same = true;
        size_t len = 0;
        while (true) {
            if (s[p + len] != s[prev_lms + len] || is_s[p + len] != is_s[prev_lms + len]) {
                same = false;
                break;
            }
            if (len > 0 && (is_lms(p + len) || is_lms(prev_lms + len))) {
                if (is_lms(p + len) != is_lms(prev_lms + len)) {
                    same = false;
                }
                break;
            }
            ++len;
        }
        if (!same) {
            ++cur_name;
        }
        lms_names[p] = cur_name;
        prev_lms = p;
    }

    std::vector<uint32_t> reduced(lms_count);
    for (size_t i = 0; i < lms_count; ++i) {
        reduced[i] = lms_names[lms_pos[i]];
    }

    std::vector<uint32_t> lms_sa;
    if (cur_name + 1 < lms_count) {
        lms_sa = sais_core(reduced, cur_name + 1);
    } else {
        lms_sa.resize(lms_count);
        for (size_t i = 0; i < lms_count; ++i) {
            lms_sa[reduced[i]] = static_cast<uint32_t>(i);
        }
    }

    std::fill(sa.begin(), sa.end(), UINT32_MAX);
    bkt[0] = cnt[0];
    for (uint32_t c = 1; c < alphabet_size; ++c) {
        bkt[c] = bkt[c - 1] + cnt[c];
    }
    for (size_t i = lms_count; i-- > 0;) {
        const uint32_t p = lms_pos[lms_sa[i]];
        sa[--bkt[s[p]]] = p;
    }

    induced_sort(s, sa, is_s, bkt, cnt, alphabet_size);
    return sa;
}

} // namespace

std::vector<uint32_t> build_suffix_array_sais(std::span<const uint32_t> seq) {
    const size_t n = seq.size();
    if (n == 0) {
        return {};
    }
    if (n == 1) {
        return {0};
    }

    // Coordinate-compress into [1..K] and append sentinel 0 at index n.
    std::vector<uint32_t> order(n);
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
        return seq[a] < seq[b];
    });

    std::vector<uint32_t> s(n + 1, 0);
    uint32_t rank = 1;
    s[order[0]] = rank;
    for (size_t i = 1; i < n; ++i) {
        if (seq[order[i]] != seq[order[i - 1]]) {
            ++rank;
        }
        s[order[i]] = rank;
    }

    const std::vector<uint32_t> sa_with_sentinel = sais_core(s, rank + 1);
    std::vector<uint32_t> sa;
    sa.reserve(n);
    for (uint32_t p : sa_with_sentinel) {
        if (p < n) {
            sa.push_back(p);
        }
    }
    return sa;
}

} // namespace eidos
