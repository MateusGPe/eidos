#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

namespace eidos::fuzz {

inline constexpr size_t kMaxFuzzInputSize = 64u * 1024u;

class FuzzedInput {
public:
    FuzzedInput(const uint8_t *data, size_t size) noexcept
        : data_(data), size_(size) {}

    [[nodiscard]] bool empty() const noexcept { return pos_ >= size_; }
    [[nodiscard]] size_t bytes_left() const noexcept { return size_ - pos_; }

    uint8_t consume_byte() noexcept {
        if (pos_ >= size_) {
            return 0;
        }
        return data_[pos_++];
    }

    bool consume_bool() noexcept { return (consume_byte() & 1u) != 0u; }

    uint32_t consume_u32() noexcept {
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            v = (v << 8u) | static_cast<uint32_t>(consume_byte());
        }
        return v;
    }

    std::string_view consume_delimited(char delim = '\0') noexcept {
        if (pos_ >= size_) {
            return {};
        }
        const size_t start = pos_;
        while (pos_ < size_ && static_cast<char>(data_[pos_]) != delim) {
            ++pos_;
        }
        const size_t len = pos_ - start;
        if (pos_ < size_) {
            ++pos_;
        }
        return {reinterpret_cast<const char *>(data_ + start), len};
    }

    std::string_view remaining() noexcept {
        if (pos_ >= size_) {
            return {};
        }
        const size_t start = pos_;
        pos_ = size_;
        return {reinterpret_cast<const char *>(data_ + start), size_ - start};
    }

private:
    const uint8_t *data_;
    size_t size_;
    size_t pos_ = 0;
};

inline void assert_same_string(
    std::string_view a,
    std::string_view b,
    const char *label) noexcept {
    if (a != b) {
        std::fprintf(
            stderr,
            "EIDOS FUZZ DETERMINISM VIOLATION [%s]: len %zu != %zu\n",
            label,
            a.size(),
            b.size());
        std::abort();
    }
}

inline void assert_same_cstr(const char *a, const char *b, const char *label) noexcept {
    if ((a == nullptr) != (b == nullptr)) {
        std::fprintf(
            stderr,
            "EIDOS FUZZ DETERMINISM VIOLATION [%s]: null mismatch (%d vs %d)\n",
            label,
            a == nullptr ? 1 : 0,
            b == nullptr ? 1 : 0);
        std::abort();
    }
    if (a != nullptr && std::strcmp(a, b) != 0) {
        std::fprintf(
            stderr,
            "EIDOS FUZZ DETERMINISM VIOLATION [%s]: output bytes differ\n",
            label);
        std::abort();
    }
}

} // namespace eidos::fuzz
