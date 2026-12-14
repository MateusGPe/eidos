#pragma once

#include <cstdlib>
#include <cstring>
#include <string_view>

namespace eidos::common {

/// Allocates a null-terminated heap copy of `s` via std::malloc for C ABI return values.
[[nodiscard]] inline char *dup_cstr(std::string_view s) noexcept {
    char *buf = static_cast<char *>(std::malloc(s.size() + 1));
    if (buf == nullptr) {
        return nullptr;
    }
    if (!s.empty()) {
        std::memcpy(buf, s.data(), s.size());
    }
    buf[s.size()] = '\0';
    return buf;
}

} // namespace eidos::common
