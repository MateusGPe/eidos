#include "css/css_usage.hpp"

#include "fingerprint.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>

namespace eidos::css::detail {
namespace {

void sort_tag_counts(std::vector<std::pair<std::string, uint32_t>> &counts) {
    std::sort(counts.begin(), counts.end(), [](const auto &a, const auto &b) {
        if (a.second != b.second) return a.second > b.second;
        return a.first < b.first;
    });
}

} // namespace

void UsageAccumulator::add(
    std::string_view tag,
    std::string_view parent_tag,
    uint16_t depth,
    uint64_t simhash) {
    ++tag_counts[std::string(tag)];
    if (!parent_tag.empty()) {
        ++parent_tag_counts[std::string(parent_tag)];
    }
    depth_sum += depth;
    ++count;
    for (int b = 0; b < 64; ++b) {
        if (((simhash >> b) & 1ULL) != 0) {
            ++bit_votes[static_cast<size_t>(b)];
        } else {
            --bit_votes[static_cast<size_t>(b)];
        }
    }
}

HtmlUsageProfile UsageAccumulator::finalize() const {
    HtmlUsageProfile p;
    p.occurrence_count = count;
    p.avg_depth = (count > 0) ? static_cast<float>(depth_sum) / static_cast<float>(count) : 0.0f;

    p.tag_counts.reserve(tag_counts.size());
    for (const auto &[k, v] : tag_counts) {
        p.tag_counts.emplace_back(k, v);
    }
    sort_tag_counts(p.tag_counts);

    p.parent_tag_counts.reserve(parent_tag_counts.size());
    for (const auto &[k, v] : parent_tag_counts) {
        p.parent_tag_counts.emplace_back(k, v);
    }
    sort_tag_counts(p.parent_tag_counts);

    uint64_t centroid = 0;
    for (int b = 0; b < 64; ++b) {
        if (bit_votes[static_cast<size_t>(b)] > 0) {
            centroid |= (1ULL << b);
        }
    }
    p.centroid_simhash = centroid;
    return p;
}

void merge_usage_profiles(HtmlUsageProfile &dst, const HtmlUsageProfile &src) {
    std::unordered_map<std::string, uint32_t> tags;
    for (const auto &[k, v] : dst.tag_counts) tags[k] += v;
    for (const auto &[k, v] : src.tag_counts) tags[k] += v;

    std::unordered_map<std::string, uint32_t> ptags;
    for (const auto &[k, v] : dst.parent_tag_counts) ptags[k] += v;
    for (const auto &[k, v] : src.parent_tag_counts) ptags[k] += v;

    const uint32_t total = dst.occurrence_count + src.occurrence_count;
    if (total > 0) {
        dst.avg_depth = (dst.avg_depth * static_cast<float>(dst.occurrence_count) +
                         src.avg_depth * static_cast<float>(src.occurrence_count)) /
                        static_cast<float>(total);
        uint64_t blended = 0;
        for (int b = 0; b < 64; ++b) {
            const uint32_t w_dst = ((dst.centroid_simhash >> b) & 1ULL) ? dst.occurrence_count : 0;
            const uint32_t w_src = ((src.centroid_simhash >> b) & 1ULL) ? src.occurrence_count : 0;
            if ((w_dst + w_src) * 2 >= total) {
                blended |= (1ULL << b);
            }
        }
        dst.centroid_simhash = blended;
    }
    dst.occurrence_count = total;

    dst.tag_counts.assign(tags.begin(), tags.end());
    sort_tag_counts(dst.tag_counts);

    dst.parent_tag_counts.assign(ptags.begin(), ptags.end());
    sort_tag_counts(dst.parent_tag_counts);
}

bool html_usages_compatible(
    const HtmlUsageProfile *a,
    const HtmlUsageProfile *b,
    uint8_t max_simhash_hamming) noexcept {
    if (a == nullptr || b == nullptr || a->occurrence_count == 0 || b->occurrence_count == 0) {
        return true;
    }
    bool tag_overlap = false;
    for (const auto &[ta, _] : a->tag_counts) {
        for (const auto &[tb, __] : b->tag_counts) {
            if (ta == tb) {
                tag_overlap = true;
                break;
            }
        }
        if (tag_overlap) break;
    }
    if (!tag_overlap) {
        return false;
    }
    return eidos::hamming_distance(a->centroid_simhash, b->centroid_simhash) <= max_simhash_hamming;
}

bool read_local_css_file(
    const std::filesystem::path &base_dir,
    std::string_view href,
    std::string &out_css) {
    if (href.empty()) {
        return false;
    }
    if (href.find("://") != std::string_view::npos || href.starts_with("//")) {
        return false;
    }
    const size_t q = href.find_first_of("?#");
    if (q != std::string_view::npos) {
        href = href.substr(0, q);
    }
    if (href.empty()) {
        return false;
    }

    std::error_code ec;
    const std::filesystem::path rel(href);
    if (rel.is_absolute()) {
        return false;
    }
    const std::filesystem::path canon_base = std::filesystem::weakly_canonical(base_dir, ec);
    if (ec) {
        return false;
    }
    const std::filesystem::path target = std::filesystem::weakly_canonical(canon_base / rel, ec);
    if (ec) {
        return false;
    }
    auto b_it = canon_base.begin();
    auto t_it = target.begin();
    for (; b_it != canon_base.end(); ++b_it, ++t_it) {
        if (t_it == target.end() || *b_it != *t_it) {
            return false;
        }
    }
    if (!std::filesystem::is_regular_file(target, ec) || ec) {
        return false;
    }

    std::ifstream in(target, std::ios::binary);
    if (!in) {
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    out_css = ss.str();
    return true;
}

} // namespace eidos::css::detail
