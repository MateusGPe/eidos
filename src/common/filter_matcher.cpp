#include "common/filter_matcher.hpp"
#include "common/utf8_text.hpp"

#include <algorithm>
#include <array>

#if EIDOS_HAS_RE2
#include <re2/re2.h>
#endif

namespace eidos::common {

struct FilterMatcher::RegexStorage {
#if EIDOS_HAS_RE2
    std::vector<std::unique_ptr<re2::RE2>> compiled;
#endif
};

void FilterMatcher::RegexDeleter::operator()(RegexStorage *p) const noexcept {
    delete p;
}

FilterMatcher::FilterMatcher() = default;
FilterMatcher::~FilterMatcher() = default;
FilterMatcher::FilterMatcher(FilterMatcher &&) noexcept = default;
FilterMatcher &FilterMatcher::operator=(FilterMatcher &&) noexcept = default;

void FilterMatcher::clear() {
    pending_exact_.clear();
    pending_prefix_.clear();
    pending_substring_.clear();
    pending_word_.clear();
    arena_.clear();
    exact_.clear();
    prefixes_.clear();
    substring_ac_.Clear();
    word_ac_.Clear();
    regexes_.reset();
    compiled_ = false;
}

void FilterMatcher::add_exact(std::string_view pattern) {
    if (!pattern.empty()) {
        pending_exact_.push_back(fold_case_utf8(pattern));
        compiled_ = false;
    }
}

void FilterMatcher::add_prefix(std::string_view pattern) {
    if (!pattern.empty()) {
        pending_prefix_.push_back(fold_case_utf8(pattern));
        compiled_ = false;
    }
}

void FilterMatcher::add_substring(std::string_view pattern) {
    if (!pattern.empty()) {
        pending_substring_.push_back(fold_case_utf8(pattern));
        compiled_ = false;
    }
}

void FilterMatcher::add_word(std::string_view pattern) {
    if (!pattern.empty()) {
        pending_word_.push_back(fold_case_utf8(pattern));
        compiled_ = false;
    }
}

bool FilterMatcher::add_regex(std::string_view pattern, std::string *err) {
#if EIDOS_HAS_RE2
    if (pattern.empty()) {
        if (err) *err = "empty regex pattern";
        return false;
    }
    re2::RE2::Options opts;
    opts.set_log_errors(false);
    opts.set_encoding(re2::RE2::Options::EncodingUTF8);
    auto re = std::make_unique<re2::RE2>(
        re2::StringPiece(pattern.data(), pattern.size()), opts);
    if (!re->ok()) {
        if (err) *err = re->error();
        return false;
    }
    if (!regexes_) {
        regexes_.reset(new RegexStorage());
    }
    regexes_->compiled.push_back(std::move(re));
    return true;
#else
    (void)pattern;
    if (err) *err = "RE2 support is disabled at compile time";
    return false;
#endif
}

void FilterMatcher::compile() {
    arena_.clear();
    exact_.clear();
    prefixes_.clear();
    substring_ac_.Clear();
    word_ac_.Clear();

    std::sort(pending_exact_.begin(), pending_exact_.end());
    pending_exact_.erase(
        std::unique(pending_exact_.begin(), pending_exact_.end()),
        pending_exact_.end());

    std::sort(pending_prefix_.begin(), pending_prefix_.end());
    pending_prefix_.erase(
        std::unique(pending_prefix_.begin(), pending_prefix_.end()),
        pending_prefix_.end());

    size_t total = 0;
    for (const auto &s : pending_exact_) total += s.size();
    for (const auto &s : pending_prefix_) total += s.size();
    arena_.reserve(total);

    auto push_slice = [&](const std::string &s) -> ArenaSlice {
        const auto off = static_cast<uint32_t>(arena_.size());
        const auto len = static_cast<uint32_t>(s.size());
        arena_.append(s);
        return ArenaSlice{off, len};
    };

    exact_.reserve(pending_exact_.size());
    for (const auto &s : pending_exact_) {
        exact_.push_back(push_slice(s));
    }
    prefixes_.reserve(pending_prefix_.size());
    for (const auto &s : pending_prefix_) {
        prefixes_.push_back(push_slice(s));
    }

    for (const auto &s : pending_substring_) {
        substring_ac_.AddPattern(s);
    }
    substring_ac_.Compile();

    for (const auto &s : pending_word_) {
        word_ac_.AddPattern(s);
    }
    word_ac_.Compile();

    compiled_ = true;
}

bool FilterMatcher::matches(std::string_view input) const noexcept {
    if (input.empty() || empty()) {
        return false;
    }

    const bool has_literal =
        !exact_.empty() || !prefixes_.empty() ||
        !substring_ac_.IsEmpty() || !word_ac_.IsEmpty();

    if (has_literal) {
        std::array<char, 256> stack_buf{};
        std::string heap_buf;
        std::string_view folded = input;

        if (is_ascii_only(input)) {
            bool has_upper = false;
            for (unsigned char c : input) {
                if (c >= 'A' && c <= 'Z') {
                    has_upper = true;
                    break;
                }
            }
            if (has_upper) {
                if (input.size() <= stack_buf.size()) {
                    for (size_t i = 0; i < input.size(); ++i) {
                        const unsigned char c = static_cast<unsigned char>(input[i]);
                        stack_buf[i] = (c >= 'A' && c <= 'Z')
                            ? static_cast<char>(c + 32)
                            : static_cast<char>(c);
                    }
                    folded = std::string_view(stack_buf.data(), input.size());
                } else {
                    heap_buf.resize(input.size());
                    for (size_t i = 0; i < input.size(); ++i) {
                        const unsigned char c = static_cast<unsigned char>(input[i]);
                        heap_buf[i] = (c >= 'A' && c <= 'Z')
                            ? static_cast<char>(c + 32)
                            : static_cast<char>(c);
                    }
                    folded = heap_buf;
                }
            }
        } else {
            fold_case_utf8_into(input, heap_buf);
            folded = heap_buf;
        }

        const auto slice_view = [this](ArenaSlice sl) noexcept -> std::string_view {
            return std::string_view(arena_.data() + sl.offset, sl.len);
        };
        if (!exact_.empty()) {
            const auto it = std::lower_bound(
                exact_.begin(),
                exact_.end(),
                folded,
                [&slice_view](ArenaSlice sl, std::string_view key) {
                    return slice_view(sl) < key;
                });
            if (it != exact_.end() && slice_view(*it) == folded) {
                return true;
            }
        }
        for (ArenaSlice p : prefixes_) {
            if (folded.starts_with(slice_view(p))) {
                return true;
            }
        }
        if (!substring_ac_.IsEmpty() && substring_ac_.HasAnyPattern(folded)) {
            return true;
        }
        if (!word_ac_.IsEmpty()) {
            std::vector<AhoCorasick::Match> hits;
            word_ac_.Find(folded, hits);
            for (const auto &m : hits) {
                if (is_word_boundary_at(folded, m.start, m.length)) {
                    return true;
                }
            }
        }
    }

#if EIDOS_HAS_RE2
    if (regexes_) {
        const re2::StringPiece sp(input.data(), input.size());
        for (const auto &re : regexes_->compiled) {
            if (re && re2::RE2::PartialMatch(sp, *re)) {
                return true;
            }
        }
    }
#endif

    return false;
}

bool FilterMatcher::empty() const noexcept {
    return exact_.empty() && prefixes_.empty() &&
           substring_ac_.IsEmpty() && word_ac_.IsEmpty() && !has_regexes();
}

bool FilterMatcher::has_regexes() const noexcept {
#if EIDOS_HAS_RE2
    return regexes_ != nullptr && !regexes_->compiled.empty();
#else
    return false;
#endif
}

} // namespace eidos::common
