#pragma once

#include <cctype>
#include <string_view>

namespace eidos::api {

[[nodiscard]] inline bool is_ascii_blank(std::string_view s) noexcept {
    for (unsigned char c : s) {
        if (!std::isspace(c)) {
            return false;
        }
    }
    return true;
}

} // namespace eidos::api
