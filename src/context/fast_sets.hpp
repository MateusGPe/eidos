#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace eidos {

/// Cache-friendly sorted exact-match set with 32-byte first-byte bitmask
/// and 64-bit length bitmask for ~2-instruction rejection on non-matching keys.
/// All string_views must remain valid for the lifetime of this object.
class SortedExactSet {
public:
    void build(std::span<const std::string_view> src) {
        char_mask_.fill(0);
        len_mask_ = 0;
        items_.clear();
        items_.reserve(src.size());
        for (std::string_view s : src) {
            if (!s.empty()) {
                items_.push_back(s);
            }
        }
        std::sort(items_.begin(), items_.end());
        items_.erase(std::unique(items_.begin(), items_.end()), items_.end());
        for (std::string_view s : items_) {
            const uint8_t b = static_cast<uint8_t>(s[0]);
            char_mask_[b >> 6] |= (1ULL << (b & 63));
            const size_t lbit = s.size() < 63 ? s.size() : 63;
            len_mask_ |= (1ULL << lbit);
        }
    }

    void build(std::initializer_list<std::string_view> src) {
        build(std::span<const std::string_view>(src.begin(), src.size()));
    }

    [[nodiscard]] inline bool contains(std::string_view val) const noexcept {
        if (val.empty()) {
            return false;
        }
        const uint8_t b = static_cast<uint8_t>(val[0]);
        if ((char_mask_[b >> 6] & (1ULL << (b & 63))) == 0) {
            return false;
        }
        const size_t lbit = val.size() < 63 ? val.size() : 63;
        if ((len_mask_ & (1ULL << lbit)) == 0) {
            return false;
        }
        return std::binary_search(items_.begin(), items_.end(), val);
    }

    [[nodiscard]] bool empty() const noexcept { return items_.empty(); }
    [[nodiscard]] size_t size() const noexcept { return items_.size(); }

private:
    std::array<uint64_t, 4> char_mask_{};
    uint64_t len_mask_ = 0;
    std::vector<std::string_view> items_;
};

/// First-byte bucketed prefix matcher with 32-byte fast-reject bitmask.
class BucketedPrefixSet {
public:
    void build(std::span<const std::string_view> src) {
        char_mask_.fill(0);
        buckets_.fill({0, 0});
        items_.clear();
        items_.reserve(src.size());
        for (std::string_view s : src) {
            if (!s.empty()) {
                items_.push_back(s);
            }
        }
        std::sort(items_.begin(), items_.end(), [](std::string_view a, std::string_view b) {
            const uint8_t ba = static_cast<uint8_t>(a[0]);
            const uint8_t bb = static_cast<uint8_t>(b[0]);
            if (ba != bb) return ba < bb;
            return a < b;
        });
        items_.erase(std::unique(items_.begin(), items_.end()), items_.end());

        uint32_t i = 0;
        const uint32_t n = static_cast<uint32_t>(items_.size());
        while (i < n) {
            const uint8_t b = static_cast<uint8_t>(items_[i][0]);
            const uint32_t start = i;
            while (i < n && static_cast<uint8_t>(items_[i][0]) == b) {
                ++i;
            }
            buckets_[b] = {start, i - start};
            char_mask_[b >> 6] |= (1ULL << (b & 63));
        }
    }

    void build(std::initializer_list<std::string_view> src) {
        build(std::span<const std::string_view>(src.begin(), src.size()));
    }

    [[nodiscard]] inline std::string_view find_match(std::string_view val) const noexcept {
        if (val.empty()) {
            return {};
        }
        const uint8_t b = static_cast<uint8_t>(val[0]);
        if ((char_mask_[b >> 6] & (1ULL << (b & 63))) == 0) {
            return {};
        }
        const auto [off, cnt] = buckets_[b];
        for (uint32_t i = 0; i < cnt; ++i) {
            if (val.starts_with(items_[off + i])) {
                return items_[off + i];
            }
        }
        return {};
    }

    [[nodiscard]] inline bool matches(std::string_view val) const noexcept {
        return !find_match(val).empty();
    }

    [[nodiscard]] bool empty() const noexcept { return items_.empty(); }
    [[nodiscard]] size_t size() const noexcept { return items_.size(); }

protected:
    std::array<uint64_t, 4> char_mask_{};
    std::array<std::pair<uint32_t, uint32_t>, 256> buckets_{};
    std::vector<std::string_view> items_;
};

/// First-byte bucketed semantic-prefix matcher:
/// prefixes ending in '-' match via starts_with; others match exact or "prefix-*".
class BucketedSemanticPrefixSet : public BucketedPrefixSet {
public:
    [[nodiscard]] inline bool matches_semantic(std::string_view token) const noexcept {
        if (token.empty()) {
            return false;
        }
        const uint8_t b = static_cast<uint8_t>(token[0]);
        if ((char_mask_[b >> 6] & (1ULL << (b & 63))) == 0) {
            return false;
        }
        const auto [off, cnt] = buckets_[b];
        for (uint32_t i = 0; i < cnt; ++i) {
            const std::string_view prefix = items_[off + i];
            if (prefix.back() == '-') {
                if (token.starts_with(prefix)) {
                    return true;
                }
            } else {
                if (token == prefix ||
                    (token.starts_with(prefix) && token.size() > prefix.size() &&
                     token[prefix.size()] == '-')) {
                    return true;
                }
            }
        }
        return false;
    }
};

} // namespace eidos
