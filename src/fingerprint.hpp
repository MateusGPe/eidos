#pragma once

#include "flat_dom.hpp"
#include "interner.hpp"

#include <array>
#include <bit>
#include <cstdint>
#include <string_view>

namespace eidos {

[[nodiscard]] constexpr uint64_t mix64(uint64_t x) noexcept {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

[[nodiscard]] constexpr uint64_t fnv1a_64(std::string_view s) noexcept {
    uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    return h;
}

[[nodiscard]] constexpr uint8_t hamming_distance(uint64_t a, uint64_t b) noexcept {
    return static_cast<uint8_t>(std::popcount(a ^ b));
}

/// Detects generated CSS-in-JS / CSS Module / Tailwind arbitrary tokens.
[[nodiscard]] bool is_hashed_class(std::string_view token) noexcept;

/// Computes bottom-up 64-bit structural Merkle hashes in O(N).
void compute_merkle_hashes(FlatDom &dom) noexcept;

/// Computes 64-bit SimHash structural shingle signatures across FlatDom nodes.
void compute_simhashes(FlatDom &dom, const StringInterner &interner, bool ignore_hashed_classes);

using MinHashSig = std::array<uint32_t, 32>;

/// Computes 32-lane MinHash over parent->child and sibling->sibling subtree shingles.
[[nodiscard]] MinHashSig compute_subtree_minhash(
    const FlatDom &dom,
    uint32_t root_idx,
    const StringInterner &interner,
    bool ignore_hashed_classes);

/// Estimates Jaccard similarity in [0.0, 1.0] between two MinHash signatures.
[[nodiscard]] double minhash_jaccard(const MinHashSig &a, const MinHashSig &b) noexcept;

} // namespace eidos
