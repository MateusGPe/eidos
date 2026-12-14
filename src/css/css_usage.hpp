#pragma once

#include "eidos_css.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>

namespace eidos::css::detail {

struct UsageAccumulator {
    std::unordered_map<std::string, uint32_t> tag_counts;
    std::unordered_map<std::string, uint32_t> parent_tag_counts;
    uint64_t depth_sum = 0;
    uint32_t count = 0;
    std::array<int32_t, 64> bit_votes{};

    void add(std::string_view tag, std::string_view parent_tag, uint16_t depth, uint64_t simhash);
    [[nodiscard]] HtmlUsageProfile finalize() const;
};

void merge_usage_profiles(HtmlUsageProfile &dst, const HtmlUsageProfile &src);

[[nodiscard]] bool html_usages_compatible(
    const HtmlUsageProfile *a,
    const HtmlUsageProfile *b,
    uint8_t max_simhash_hamming) noexcept;

[[nodiscard]] bool read_local_css_file(
    const std::filesystem::path &base_dir,
    std::string_view href,
    std::string &out_css);

} // namespace eidos::css::detail
