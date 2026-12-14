#include <catch2/catch_test_macros.hpp>

#include "ahocorasick.hpp"

#include <cstdint>
#include <stdexcept>
#include <string>

TEST_CASE("AhoCorasick basic AddPattern, Find, and FindAny", "[ahocorasick]") {
  AhoCorasick ac;
  REQUIRE(ac.IsEmpty());
  REQUIRE_FALSE(ac.IsCompiled());

  const uint32_t id_he = ac.AddPattern("he");
  const uint32_t id_she = ac.AddPattern("she");
  const uint32_t id_his = ac.AddPattern("his");
  const uint32_t id_hers = ac.AddPattern("hers");

  REQUIRE(id_he == 0u);
  REQUIRE(id_she == 1u);
  REQUIRE(id_his == 2u);
  REQUIRE(id_hers == 3u);

  // Duplicate pattern returns original ID, empty pattern is ignored.
  REQUIRE(ac.AddPattern("she") == id_she);
  REQUIRE(ac.AddPattern("") == AhoCorasick::kInvalidPattern);
  REQUIRE(ac.PatternCount() == 4u);

  ac.Compile();
  REQUIRE(ac.IsCompiled());

  AhoCorasick::MatchList matches;
  REQUIRE(ac.Find("ushers", matches));
  REQUIRE(matches.size() == 3u);

  // "she" at [1, 4), "he" at [2, 4), "hers" at [2, 6)
  REQUIRE(matches[0].start == 1u);
  REQUIRE(matches[0].length == 3u);
  REQUIRE(matches[0].pattern_id == id_she);

  REQUIRE(matches[1].start == 2u);
  REQUIRE(matches[1].length == 2u);
  REQUIRE(matches[1].pattern_id == id_he);

  REQUIRE(matches[2].start == 2u);
  REQUIRE(matches[2].length == 4u);
  REQUIRE(matches[2].pattern_id == id_hers);

  AhoCorasick::MatchList any_matches;
  REQUIRE(ac.FindAny("ushers", any_matches));
  REQUIRE(any_matches.size() == 2u);
  REQUIRE(any_matches[0].pattern_id == id_she);
  REQUIRE(any_matches[1].pattern_id == id_hers);
}

TEST_CASE("AhoCorasick HasAnyPattern and HasAllPatterns", "[ahocorasick]") {
  AhoCorasick ac;
  ac.Compile();
  REQUIRE(ac.IsEmpty());
  REQUIRE_FALSE(ac.HasAnyPattern("anything"));
  REQUIRE(ac.HasAllPatterns("anything"));

  ac.Clear();
  REQUIRE_FALSE(ac.IsCompiled());
  ac.AddPattern("alpha");
  ac.AddPattern("beta");
  ac.AddPattern("gamma");
  ac.Compile();

  REQUIRE(ac.HasAnyPattern("xxbetayy"));
  REQUIRE_FALSE(ac.HasAnyPattern("xxdeltayy"));
  REQUIRE(ac.HasAllPatterns("gamma-alpha-beta"));
  REQUIRE_FALSE(ac.HasAllPatterns("gamma-alpha"));
}

TEST_CASE("AhoCorasick HasAllPatterns bitmask boundary and >64 fallback",
          "[ahocorasick]") {
  // Exact 64-pattern boundary
  {
    AhoCorasick ac64;
    std::string haystack;
    for (uint32_t i = 0; i < 64u; ++i) {
      std::string pat = "p_" + std::to_string(i) + "_";
      REQUIRE(ac64.AddPattern(pat) == i);
      haystack += pat;
    }
    ac64.Compile();
    REQUIRE(ac64.HasAllPatterns(haystack));
    REQUIRE_FALSE(ac64.HasAllPatterns("p_0_p_1_"));
  }

  // > 64 patterns fallback path
  {
    AhoCorasick ac80;
    std::string haystack;
    for (uint32_t i = 0; i < 80u; ++i) {
      std::string pat = "k_" + std::to_string(i) + "_";
      REQUIRE(ac80.AddPattern(pat) == i);
      haystack += pat;
    }
    ac80.Compile();
    REQUIRE(ac80.HasAllPatterns(haystack));
    REQUIRE_FALSE(ac80.HasAllPatterns(haystack.substr(0, haystack.size() - 5)));
  }
}

TEST_CASE("AhoCorasick handles full 256-byte alphabet without overflow",
          "[ahocorasick]") {
  AhoCorasick ac;
  for (uint32_t b = 0; b < 256u; ++b) {
    std::string pat(1, static_cast<char>(b));
    pat.push_back('!');
    ac.AddPattern(pat);
  }
  ac.Compile();
  REQUIRE(ac.AlphabetSize() == 257u);

  std::string probe;
  probe.push_back(static_cast<char>(0));
  probe.push_back('!');
  probe.push_back(static_cast<char>(255));
  probe.push_back('!');

  AhoCorasick::MatchList matches;
  REQUIRE(ac.Find(probe, matches));
  REQUIRE(matches.size() == 2u);
  REQUIRE(matches[0].pattern_id == 0u);
  REQUIRE(matches[1].pattern_id == 255u);
}

TEST_CASE("AhoCorasick handles very long pattern without stack overflow",
          "[ahocorasick]") {
  AhoCorasick ac;
  const std::string long_pat(20000u, 'x');
  ac.AddPattern(long_pat);
  ac.Compile();

  REQUIRE(ac.HasAnyPattern(long_pat));
  REQUIRE_FALSE(ac.HasAnyPattern(std::string(19999u, 'x')));
}

TEST_CASE("AhoCorasick handles duplicate patterns, empty inputs, and Clear reuse",
          "[ahocorasick]") {
  AhoCorasick ac;
  CHECK(ac.AddPattern("") == AhoCorasick::kInvalidPattern);
  const uint32_t p0 = ac.AddPattern("alpha");
  const uint32_t p0_dup = ac.AddPattern("alpha");
  CHECK(p0 == 0u);
  CHECK(p0_dup == p0);
  CHECK(ac.PatternCount() == 1u);

  ac.Compile();
  CHECK_THROWS_AS(ac.AddPattern("beta"), std::logic_error);
  CHECK_FALSE(ac.HasAnyPattern(""));
  CHECK_FALSE(ac.HasAllPatterns(""));

  ac.Clear();
  CHECK(ac.IsEmpty());
  CHECK_FALSE(ac.IsCompiled());
  CHECK(ac.AddPattern("gamma") == 0u);
  ac.Compile();
  CHECK(ac.HasAnyPattern("delta gamma"));
  CHECK_FALSE(ac.HasAnyPattern("delta alpha"));
}

TEST_CASE("AhoCorasick handles overlapping prefix/suffix chains and embedded NULs",
          "[ahocorasick][edge]") {
  AhoCorasick ac;
  const uint32_t id_a = ac.AddPattern("a");
  const uint32_t id_ab = ac.AddPattern("ab");
  const uint32_t id_abc = ac.AddPattern("abc");
  const uint32_t id_bc = ac.AddPattern("bc");
  const uint32_t id_c = ac.AddPattern("c");
  const std::string nul_pat("x\0y", 3);
  const uint32_t id_nul = ac.AddPattern(nul_pat);
  ac.Compile();

  AhoCorasick::MatchList matches;
  REQUIRE(ac.Find("abc", matches));
  REQUIRE(matches.size() == 5u);
  CHECK(matches[0].pattern_id == id_a);
  CHECK(matches[1].pattern_id == id_ab);
  CHECK(matches[2].pattern_id == id_abc);
  CHECK(matches[3].pattern_id == id_bc);
  CHECK(matches[4].pattern_id == id_c);

  const std::string hay("zzx\0yzz", 7);
  AhoCorasick::MatchList nul_matches;
  REQUIRE(ac.Find(hay, nul_matches));
  REQUIRE(nul_matches.size() == 1u);
  CHECK(nul_matches[0].pattern_id == id_nul);
  CHECK(nul_matches[0].start == 2u);
  CHECK(nul_matches[0].length == 3u);
}

TEST_CASE("AhoCorasick searching before Compile or after Clear throws logic_error",
          "[ahocorasick][edge]") {
  AhoCorasick ac;
  REQUIRE(ac.AddPattern("abc") == 0u);
  AhoCorasick::MatchList matches;
  CHECK_THROWS_AS(ac.Find("abc", matches), std::logic_error);
  CHECK_THROWS_AS(ac.FindAny("abc", matches), std::logic_error);
  CHECK_THROWS_AS(ac.HasAnyPattern("abc"), std::logic_error);
  CHECK(matches.empty());

  ac.Compile();
  REQUIRE(ac.Find("abc", matches));
  CHECK(matches.size() == 1u);

  ac.Clear();
  CHECK(ac.PatternCount() == 0u);
  CHECK(ac.AlphabetSize() == 1u);
  CHECK_THROWS_AS(ac.Find("abc", matches), std::logic_error);
  CHECK_THROWS_AS(ac.HasAllPatterns("abc"), std::logic_error);
}

TEST_CASE("AhoCorasick empty automaton, double Compile, FindAny suffix chain, and >64 patterns",
          "[ahocorasick][edge]") {
  AhoCorasick empty_ac;
  CHECK(empty_ac.AlphabetSize() == 1u);
  empty_ac.Compile();
  empty_ac.Compile();
  AhoCorasick::MatchList matches;
  CHECK_FALSE(empty_ac.Find("abc", matches));
  CHECK_FALSE(empty_ac.FindAny("abc", matches));

  AhoCorasick chain;
  for (const char *p : {"a", "ab", "abc", "bc", "c"}) {
    chain.AddPattern(p);
  }
  chain.Compile();
  chain.Compile();
  matches.push_back({999, 1, 1});
  REQUIRE(chain.FindAny("zzabc", matches));
  CHECK(matches.size() > 1u); // appends to existing MatchList
  CHECK(matches[0].start == 999u);

  // Out-of-alphabet byte resets failure link
  AhoCorasick reset_ac;
  reset_ac.AddPattern("ab");
  reset_ac.Compile();
  AhoCorasick::MatchList rmatches;
  REQUIRE(reset_ac.Find("a\xFF" "ab", rmatches));
  REQUIRE(rmatches.size() == 1u);
  CHECK(rmatches[0].start == 2u);

  // >64 patterns with HasAllPatterns on "" and repeated hits
  AhoCorasick many;
  std::string hay;
  for (int i = 0; i < 70; ++i) {
    const std::string pat = "p" + std::to_string(i) + "_";
    many.AddPattern(pat);
    hay += pat + pat;
  }
  many.Compile();
  CHECK_FALSE(many.HasAllPatterns(""));
  CHECK(many.HasAllPatterns(hay));
}

TEST_CASE("AhoCorasick reports every overlapping occurrence of one pattern",
          "[ahocorasick][edge]") {
  AhoCorasick ac;
  const uint32_t id = ac.AddPattern("aa");
  ac.Compile();

  AhoCorasick::MatchList matches;
  REQUIRE(ac.Find("aaaa", matches));
  REQUIRE(matches.size() == 3u);
  for (size_t i = 0; i < matches.size(); ++i) {
    CHECK(matches[i].pattern_id == id);
    CHECK(matches[i].start == i);
    CHECK(matches[i].length == 2u);
  }
}

TEST_CASE("AhoCorasick returns no matches for empty or non-matching haystacks",
          "[ahocorasick][edge]") {
  AhoCorasick ac;
  ac.AddPattern("needle");
  ac.Compile();

  AhoCorasick::MatchList matches;
  CHECK_FALSE(ac.Find("", matches));
  CHECK(matches.empty());
  CHECK_FALSE(ac.Find("needl", matches));
  CHECK(matches.empty());
  CHECK_FALSE(ac.FindAny("haystack without it", matches));
  CHECK(matches.empty());
  CHECK_FALSE(ac.HasAnyPattern("needl"));
}

TEST_CASE("AhoCorasick matches raw non-UTF-8 byte patterns",
          "[ahocorasick][edge]") {
  AhoCorasick ac;
  const std::string bad_pat("\xFF\xFE\x80", 3);
  const uint32_t id = ac.AddPattern(bad_pat);
  ac.Compile();

  const std::string hay = std::string("ok") + bad_pat + "\xC3";
  AhoCorasick::MatchList matches;
  REQUIRE(ac.Find(hay, matches));
  REQUIRE(matches.size() == 1u);
  CHECK(matches[0].pattern_id == id);
  CHECK(matches[0].start == 2u);
  CHECK(matches[0].length == 3u);
}


TEST_CASE("Expanded TDD: AhoCorasick empty patterns, single-byte, and Clear >64 reuse",
          "[ahocorasick][tdd][edge]") {
  AhoCorasick ac;
  // Empty pattern is ignored or handled safely without infinite loop
  ac.AddPattern("");
  const uint32_t id_a = ac.AddPattern("a");
  ac.Compile();

  AhoCorasick::MatchList matches;
  CHECK(ac.Find("aba", matches));
  REQUIRE(matches.size() == 2u);
  CHECK(matches[0].pattern_id == id_a);
  CHECK(matches[0].start == 0u);
  CHECK(matches[1].start == 2u);

  // Clear and re-populate with >64 patterns (fallback bitset/vector path)
  ac.Clear();
  std::string hay;
  for (int i = 0; i < 70; ++i) {
    const std::string pat = "p" + std::to_string(i) + "_";
    ac.AddPattern(pat);
    hay += pat;
  }
  ac.Compile();
  CHECK(ac.HasAllPatterns(hay));
  CHECK_FALSE(ac.HasAllPatterns(hay.substr(0, hay.size() - 5)));
}

// ===== Adversarial additions =====

TEST_CASE("AhoCorasick overlapping self-matches report every occurrence", "[ahocorasick][hardening]") {
  AhoCorasick ac;
  const uint32_t a = ac.AddPattern("aa");
  const uint32_t aaa = ac.AddPattern("aaa");
  ac.Compile();

  AhoCorasick::MatchList m;
  REQUIRE(ac.Find("aaaa", m));
  // "aa"@0,1,2 ; "aaa"@0,1  => 5 matches
  REQUIRE(m.size() == 5u);
  size_t cnt_a = 0, cnt_aaa = 0;
  for (const auto &x : m) {
    if (x.pattern_id == a) {
      ++cnt_a;
      REQUIRE(x.length == 2u);
      REQUIRE(x.start <= 2u);
    } else {
      REQUIRE(x.pattern_id == aaa);
      ++cnt_aaa;
      REQUIRE(x.length == 3u);
      REQUIRE(x.start <= 1u);
    }
  }
  REQUIRE(cnt_a == 3u);
  REQUIRE(cnt_aaa == 2u);
}

TEST_CASE("AhoCorasick handles NUL and high-bit bytes in patterns and text", "[ahocorasick][hardening]") {
  AhoCorasick ac;
  const std::string nul_pat("a\0b", 3);
  const std::string hi_pat("\xFF\xFE", 2);
  const uint32_t id_nul = ac.AddPattern(nul_pat);
  const uint32_t id_hi = ac.AddPattern(hi_pat);
  REQUIRE(id_nul == 0u);
  REQUIRE(id_hi == 1u);
  ac.Compile();

  const std::string text("xx a\0b yy \xFF\xFE zz \xFF", 17);
  AhoCorasick::MatchList m;
  REQUIRE(ac.Find(text, m));
  REQUIRE(m.size() == 2u);
  REQUIRE(m[0].pattern_id == id_nul);
  REQUIRE(m[0].start == 3u);
  REQUIRE(m[0].length == 3u);
  REQUIRE(m[1].pattern_id == id_hi);
  REQUIRE(text.substr(m[1].start, m[1].length) == hi_pat);

  // Text with NUL only should not match "a\0b" prefix-confusion.
  AhoCorasick::MatchList none;
  REQUIRE_FALSE(ac.Find(std::string("a\0c", 3), none));
  REQUIRE(none.empty());
}

TEST_CASE("AhoCorasick HasAllPatterns around the 64/65 pattern fast-path boundary", "[ahocorasick][hardening]") {
  for (const uint32_t n : {63u, 64u, 65u, 70u}) {
    AhoCorasick ac;
    std::string all_text;
    for (uint32_t i = 0; i < n; ++i) {
      std::string p = "p" + std::to_string(1000 + i);
      REQUIRE(ac.AddPattern(p) == i);
      all_text += p + "|";
    }
    ac.Compile();
    REQUIRE(ac.PatternCount() == n);
    REQUIRE(ac.HasAllPatterns(all_text));

    // Remove the last pattern (highest pattern_id) -> must be false.
    const std::string last = "p" + std::to_string(1000 + n - 1);
    std::string missing_last = all_text;
    missing_last.erase(missing_last.find(last), last.size());
    REQUIRE_FALSE(ac.HasAllPatterns(missing_last));

    // Remove the first pattern -> must be false.
    std::string missing_first = all_text.substr(all_text.find('|') + 1);
    REQUIRE_FALSE(ac.HasAllPatterns(missing_first));
  }
}

TEST_CASE("AhoCorasick lifecycle misuse throws logic_error and Clear() restores usability", "[ahocorasick][hardening]") {
  AhoCorasick ac;
  REQUIRE(ac.AddPattern("abc") == 0u);

  AhoCorasick::MatchList m;
  REQUIRE_THROWS_AS(ac.Find("abc", m), std::logic_error);
  REQUIRE_THROWS_AS(ac.FindAny("abc", m), std::logic_error);
  REQUIRE_THROWS_AS(ac.HasAnyPattern("abc"), std::logic_error);
  REQUIRE_THROWS_AS(ac.HasAllPatterns("abc"), std::logic_error);

  ac.Compile();
  ac.Compile(); // idempotent
  REQUIRE_THROWS_AS(ac.AddPattern("x"), std::logic_error);

  ac.Clear();
  REQUIRE_FALSE(ac.IsCompiled());
  REQUIRE(ac.IsEmpty());
  REQUIRE(ac.AddPattern("xyz") == 0u); // ids restart after Clear
  ac.Compile();
  REQUIRE_FALSE(ac.HasAnyPattern("abc")); // old pattern gone
  REQUIRE(ac.HasAnyPattern("..xyz.."));
}

TEST_CASE("AhoCorasick Find appends to caller's list and never reports out-of-range spans", "[ahocorasick][hardening]") {
  AhoCorasick ac;
  ac.AddPattern("ab");
  ac.AddPattern("b");
  ac.AddPattern("bab");
  ac.Compile();

  const std::string text = "ababab";
  AhoCorasick::MatchList m;
  m.push_back({999, 1, 42});
  REQUIRE(ac.Find(text, m));
  REQUIRE(m[0].pattern_id == 42u); // pre-existing entry preserved
  // ab@0,2,4 ; b@1,3,5 ; bab@1,3  => 8 new
  REQUIRE(m.size() == 1u + 8u);
  for (size_t i = 1; i < m.size(); ++i) {
    REQUIRE(m[i].start + m[i].length <= text.size());
    REQUIRE(text.substr(m[i].start, m[i].length) ==
            (m[i].pattern_id == 0u ? "ab" : m[i].pattern_id == 1u ? "b" : "bab"));
  }
  // Empty text: no matches, no change.
  const size_t before = m.size();
  REQUIRE_FALSE(ac.Find("", m));
  REQUIRE(m.size() == before);
}
