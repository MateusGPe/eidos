#pragma once

#include "common/utf8_text.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace eidos {

/// Compact, contiguous string interner mapping strings to uint32_t IDs.
/// ID 0 is reserved for the empty string.
class StringInterner {
public:
    StringInterner() {
        spans_.push_back({0, 0});
        buckets_.assign(64, 0);
    }

    [[nodiscard]] uint32_t intern(std::string_view s) {
        if (s.empty()) {
            return 0;
        }
        const uint64_t h = hash_sv(s);
        if ((spans_.size() * 10) >= (buckets_.size() * 7)) {
            rehash(buckets_.size() * 2);
        }
        const size_t mask = buckets_.size() - 1;
        size_t pos = static_cast<size_t>(h) & mask;
        while (buckets_[pos] != 0) {
            const uint32_t id = buckets_[pos];
            if (hashes_[id] == h && resolve(id) == s) {
                return id;
            }
            pos = (pos + 1) & mask;
        }
        const uint32_t new_id = static_cast<uint32_t>(spans_.size());
        const uint32_t off = static_cast<uint32_t>(pool_.size());
        pool_.append(s);
        spans_.push_back({off, static_cast<uint32_t>(s.size())});
        hashes_.push_back(h);
        buckets_[pos] = new_id;
        return new_id;
    }

    [[nodiscard]] uint32_t intern_lower(std::string_view s) {
        if (s.empty()) {
            return 0;
        }
        bool has_upper = false;
        for (unsigned char c : s) {
            if (c >= 'A' && c <= 'Z') {
                has_upper = true;
                break;
            }
        }
        if (!has_upper) {
            return intern(s);
        }
        if (s.size() <= 128) {
            char buf[128];
            for (size_t i = 0; i < s.size(); ++i) {
                unsigned char c = static_cast<unsigned char>(s[i]);
                buf[i] = (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : static_cast<char>(c);
            }
            return intern(std::string_view(buf, s.size()));
        }
        std::string lower(s);
        for (char &ch : lower) {
            unsigned char c = static_cast<unsigned char>(ch);
            if (c >= 'A' && c <= 'Z') {
                ch = static_cast<char>(c + 32);
            }
        }
        return intern(lower);
    }

    [[nodiscard]] uint32_t intern_lower_utf8(std::string_view s) {
        if (s.empty()) {
            return 0;
        }
        if (eidos::common::is_ascii_only(s)) {
            return intern_lower(s);
        }
        std::string folded;
        eidos::common::fold_case_utf8_into(s, folded);
        return intern(folded);
    }

    [[nodiscard]] uint32_t find(std::string_view s) const noexcept {
        if (s.empty()) {
            return 0;
        }
        const uint64_t h = hash_sv(s);
        const size_t mask = buckets_.size() - 1;
        size_t pos = static_cast<size_t>(h) & mask;
        while (buckets_[pos] != 0) {
            const uint32_t id = buckets_[pos];
            if (hashes_[id] == h && resolve(id) == s) {
                return id;
            }
            pos = (pos + 1) & mask;
        }
        return 0;
    }

    [[nodiscard]] std::string_view resolve(uint32_t id) const noexcept {
        if (id == 0 || id >= spans_.size()) {
            return {};
        }
        const Span &sp = spans_[id];
        return std::string_view(pool_.data() + sp.offset, sp.len);
    }

    [[nodiscard]] size_t size() const noexcept {
        return spans_.size();
    }

    void clear() {
        pool_.clear();
        spans_.resize(1);
        spans_[0] = {0, 0};
        hashes_.resize(1);
        hashes_[0] = 0;
        // Retain bucket capacity across calls to avoid repeated rehashes,
        // while capping oversized tables from outlier documents.
        if (buckets_.size() > 65536) {
            buckets_.assign(64, 0);
        } else {
            std::fill(buckets_.begin(), buckets_.end(), 0);
        }
    }

private:
    struct Span {
        uint32_t offset;
        uint32_t len;
    };

    static constexpr uint64_t hash_sv(std::string_view s) noexcept {
        uint64_t h = 14695981039346656037ULL;
        for (unsigned char c : s) {
            h ^= c;
            h *= 1099511628211ULL;
        }
        return h == 0 ? 1 : h;
    }

    void rehash(size_t new_cap) {
        std::vector<uint32_t> new_buckets(new_cap, 0);
        const size_t mask = new_cap - 1;
        for (uint32_t id = 1; id < static_cast<uint32_t>(spans_.size()); ++id) {
            size_t pos = static_cast<size_t>(hashes_[id]) & mask;
            while (new_buckets[pos] != 0) {
                pos = (pos + 1) & mask;
            }
            new_buckets[pos] = id;
        }
        buckets_.swap(new_buckets);
    }

    std::string pool_;
    std::vector<Span> spans_;
    std::vector<uint64_t> hashes_{0};
    std::vector<uint32_t> buckets_;
};

} // namespace eidos
