#pragma once

#include "ahocorasick.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace eidos::common {

/// Unified, immutable-after-compile filter matcher supporting:
/// 1. Exact case-folded literals (sorted + binary_search)
/// 2. Case-folded prefix literals
/// 3. Multi-pattern case-folded substring matching via Aho-Corasick
/// 4. Multi-pattern case-folded whole-word matching via Aho-Corasick + Unicode word boundaries
/// 5. Optional RE2 regular expressions (when EIDOS_HAS_RE2=1)
class FilterMatcher {
public:
    FilterMatcher();
    ~FilterMatcher();
    FilterMatcher(FilterMatcher &&) noexcept;
    FilterMatcher &operator=(FilterMatcher &&) noexcept;
    FilterMatcher(const FilterMatcher &) = delete;
    FilterMatcher &operator=(const FilterMatcher &) = delete;

    void clear();

    void add_exact(std::string_view pattern);
    void add_prefix(std::string_view pattern);
    void add_substring(std::string_view pattern);
    void add_word(std::string_view pattern);

    /// Adds an RE2 regex pattern. Returns true if compiled successfully;
    /// when EIDOS_HAS_RE2=0, returns false and records an error if `err != nullptr`.
    bool add_regex(std::string_view pattern, std::string *err = nullptr);

    /// Finalizes internal arena, sorted exact list, and Aho-Corasick automata.
    void compile();

    /// Returns true if `input` matches any configured exact, prefix, substring,
    /// word, or RE2 rule.
    [[nodiscard]] bool matches(std::string_view input) const noexcept;

    [[nodiscard]] bool empty() const noexcept;
    [[nodiscard]] bool has_regexes() const noexcept;

private:
    struct RegexStorage;
    struct RegexDeleter {
        void operator()(RegexStorage *p) const noexcept;
    };

    std::vector<std::string> pending_exact_;
    std::vector<std::string> pending_prefix_;
    std::vector<std::string> pending_substring_;
    std::vector<std::string> pending_word_;

    struct ArenaSlice {
        uint32_t offset = 0;
        uint32_t len = 0;
    };

    std::string arena_;
    std::vector<ArenaSlice> exact_;
    std::vector<ArenaSlice> prefixes_;
    AhoCorasick substring_ac_;
    AhoCorasick word_ac_;
    std::unique_ptr<RegexStorage, RegexDeleter> regexes_;
    bool compiled_ = false;
};

} // namespace eidos::common
