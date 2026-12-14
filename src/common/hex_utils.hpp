#pragma once

#include <cstdint>
#include <cstdio>
#include <string>

namespace eidos::common {

/// Formats a 64-bit unsigned integer as 16 lowercase hexadecimal digits.
[[nodiscard]] inline std::string u64_to_hex(uint64_t val) {
    char buf[17];
    std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(val));
    return std::string(buf, 16);
}

} // namespace eidos::common
