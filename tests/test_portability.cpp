#include <catch2/catch_test_macros.hpp>

#include "common/portability.hpp"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <string>

namespace {

struct TempDirGuard {
    std::filesystem::path dir;
    explicit TempDirGuard(const std::string &name) {
        dir = std::filesystem::temp_directory_path() / name;
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
    }
    ~TempDirGuard() {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
};

} // namespace

TEST_CASE("AtomicSharedPtr supports load, store, exchange, and compare_exchange", "[portability]") {
    eidos::AtomicSharedPtr<int> ptr(std::make_shared<int>(10));
    auto loaded = ptr.load(std::memory_order_acquire);
    REQUIRE(loaded != nullptr);
    REQUIRE(*loaded == 10);

    ptr.store(std::make_shared<int>(20), std::memory_order_release);
    loaded = ptr.load(std::memory_order_acquire);
    REQUIRE(loaded != nullptr);
    REQUIRE(*loaded == 20);

    auto prev = ptr.exchange(std::make_shared<int>(30), std::memory_order_acq_rel);
    REQUIRE(prev != nullptr);
    REQUIRE(*prev == 20);
    REQUIRE(*ptr.load() == 30);

    auto expected = ptr.load();
    auto wrong = std::make_shared<int>(99);
    REQUIRE_FALSE(ptr.compare_exchange_strong(wrong, std::make_shared<int>(40)));
    REQUIRE(wrong != nullptr);
    REQUIRE(*wrong == 30);

    REQUIRE(ptr.compare_exchange_strong(expected, std::make_shared<int>(40)));
    REQUIRE(*ptr.load() == 40);

    expected = ptr.load();
    auto desired = std::make_shared<int>(50);
    bool swapped = false;
    for (int i = 0; i < 8 && !swapped; ++i) {
        swapped = ptr.compare_exchange_weak(expected, desired);
    }
    REQUIRE(swapped);
    REQUIRE(*ptr.load() == 50);
}

TEST_CASE("parse_double_c and append_fixed_4 handle valid and invalid inputs", "[portability]") {
    double val = 0.0;
    REQUIRE(eidos::common::parse_double_c("123.45", val));
    REQUIRE(val > 123.44);
    REQUIRE(val < 123.46);

    REQUIRE(eidos::common::parse_double_c("-0.5", val));
    REQUIRE(val == -0.5);

    REQUIRE_FALSE(eidos::common::parse_double_c("", val));
    REQUIRE_FALSE(eidos::common::parse_double_c("12.3abc", val));
    REQUIRE_FALSE(eidos::common::parse_double_c(" 12.3", val));
    REQUIRE_FALSE(eidos::common::parse_double_c("abc", val));

    std::string out;
    eidos::common::append_fixed_4(out, 1.25);
    REQUIRE(out == "1.2500");

    out.clear();
    eidos::common::append_fixed_4(out, 0.0);
    REQUIRE(out == "0.0000");
}

TEST_CASE("ASCII helpers are locale-independent and case-insensitive", "[portability]") {
    REQUIRE(eidos::common::ascii_isspace(' '));
    REQUIRE(eidos::common::ascii_isspace('\t'));
    REQUIRE(eidos::common::ascii_isspace('\n'));
    REQUIRE(eidos::common::ascii_isspace('\r'));
    REQUIRE_FALSE(eidos::common::ascii_isspace('a'));

    REQUIRE(eidos::common::ascii_tolower('A') == 'a');
    REQUIRE(eidos::common::ascii_tolower('Z') == 'z');
    REQUIRE(eidos::common::ascii_tolower('a') == 'a');
    REQUIRE(eidos::common::ascii_tolower('5') == '5');

    REQUIRE(eidos::common::ascii_iequals("StyleSheet", "stylesheet"));
    REQUIRE_FALSE(eidos::common::ascii_iequals("style", "styles"));
}

TEST_CASE("read_contained_regular_file enforces containment and reads local files", "[portability]") {
    TempDirGuard guard("eidos_portability_test");
    const auto sub = guard.dir / "css";
    std::filesystem::create_directories(sub);
    {
        std::ofstream f(sub / "app.css", std::ios::binary);
        f << ".card { color: red; }";
    }
    const auto outside = guard.dir.parent_path() / "eidos_outside_secret.css";
    {
        std::ofstream f(outside, std::ios::binary);
        f << ".secret { display: none; }";
    }

    std::string css;
    REQUIRE(eidos::common::read_contained_regular_file(guard.dir.string(), "css/app.css?v=42#top", css));
    REQUIRE(css == ".card { color: red; }");

    css.clear();
    REQUIRE_FALSE(eidos::common::read_contained_regular_file(guard.dir.string(), "../eidos_outside_secret.css", css));
    REQUIRE_FALSE(eidos::common::read_contained_regular_file(guard.dir.string(), "https://example.com/a.css", css));
    REQUIRE_FALSE(eidos::common::read_contained_regular_file(guard.dir.string(), "//cdn.example.com/a.css", css));
    REQUIRE_FALSE(eidos::common::read_contained_regular_file(guard.dir.string(), "/etc/passwd", css));
    REQUIRE_FALSE(eidos::common::read_contained_regular_file(guard.dir.string(), "css/missing.css", css));
    REQUIRE_FALSE(eidos::common::read_contained_regular_file(guard.dir.string(), "", css));

    std::error_code ec;
    std::filesystem::remove(outside, ec);
}

TEST_CASE("parse_double_c rejects malformed numbers strictly", "[portability][hardening]") {
    double v = 0.0;

    for (std::string_view s : {"12.3 ", "12.3+", "1,2.3", "--1", "1.2.3",
                               ".", "-", "+", "1e", "1e+", "1e-", "nan", "inf", "infinity"}) {
        INFO("input: '" << s << "'");
        REQUIRE_FALSE(eidos::common::parse_double_c(std::string(s), v));
    }

    REQUIRE(eidos::common::parse_double_c("0", v));
    REQUIRE(v == 0.0);
    REQUIRE(eidos::common::parse_double_c("-0", v));
    REQUIRE(eidos::common::parse_double_c("1e5", v));
    REQUIRE(v > 99999.0);
    REQUIRE(v < 100001.0);
    REQUIRE(eidos::common::parse_double_c("1.5e-3", v));
    REQUIRE(v > 0.00149);
    REQUIRE(v < 0.00151);
}

TEST_CASE("append_fixed_4 handles negative and large values", "[portability][hardening]") {
    std::string s;
    eidos::common::append_fixed_4(s, -1.25);
    REQUIRE(s == "-1.2500");

    s.clear();
    eidos::common::append_fixed_4(s, 1000000.0);
    REQUIRE(s == "1000000.0000");

    s.clear();
    eidos::common::append_fixed_4(s, 123.4);
    REQUIRE(s == "123.4000");

    s.clear();
    eidos::common::append_fixed_4(s, 0.5);
    REQUIRE(s == "0.5000");
}

TEST_CASE("append_double_c formats finite and non-finite doubles portably", "[portability][hardening]") {
    std::string s;
    eidos::common::append_double_c(s, 0.0);
    REQUIRE(s == "0");

    s.clear();
    eidos::common::append_double_c(s, 5400.0);
    REQUIRE(s == "5400");

    s.clear();
    eidos::common::append_double_c(s, -122.4194);
    REQUIRE(s == "-122.4194");

    s.clear();
    eidos::common::append_double_c(s, 37.774929);
    REQUIRE(s == "37.774929");

    s.clear();
    eidos::common::append_double_c(s, std::numeric_limits<double>::quiet_NaN());
    REQUIRE(s == "0");

    s.clear();
    eidos::common::append_double_c(s, std::numeric_limits<double>::infinity());
    REQUIRE(s == "0");
}