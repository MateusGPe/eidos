#pragma once

#include "packs/pack_types.hpp"

#include <cstdint>
#include <span>
#include <string_view>

namespace eidos::packs {

[[nodiscard]] const ToolkitPack *find_toolkit_pack(std::string_view id) noexcept;
[[nodiscard]] const LanguagePack *find_language_pack(std::string_view id) noexcept;

[[nodiscard]] std::span<const std::string_view> default_toolkit_ids() noexcept;
[[nodiscard]] std::span<const std::string_view> default_language_ids() noexcept;

[[nodiscard]] uint32_t compute_toolkit_mask(std::span<const std::string_view> ids) noexcept;
[[nodiscard]] uint32_t compute_language_mask(std::span<const std::string_view> ids) noexcept;

} // namespace eidos::packs
