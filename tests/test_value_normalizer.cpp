#include <catch2/catch_test_macros.hpp>

#include "context/runtime_context.hpp"
#include "eidos.h"
#include "eval/value_normalizer.hpp"
#include <jsoncons/json.hpp>

#include <string>

TEST_CASE("ValueNormalizer normalizes CURRENCY, NUMBER, ISO_DATE, URL, CLASS_LIST with fallback", "[eval][normalizer]") {
    std::string out;

    auto norm = [&](std::string_view raw, eidos::SlotType st, std::string_view base = "") {
        out.clear();
        eidos::eval::append_normalized_json_value(out, raw, st, base);
        return jsoncons::json::parse(out);
    };

    SECTION("CURRENCY") {
        auto usd = norm("$199.00", eidos::SlotType::CURRENCY);
        REQUIRE(usd.is_object());
        REQUIRE(usd["amount"].as<double>() == 199.0);
        REQUIRE(usd["currency"].as<std::string>() == "USD");

        auto gbp = norm("\xC2\xA3" "1,250.50", eidos::SlotType::CURRENCY);
        REQUIRE(gbp["amount"].as<double>() == 1250.5);
        REQUIRE(gbp["currency"].as<std::string>() == "GBP");

        auto brl = norm("R$ 89.90", eidos::SlotType::CURRENCY);
        REQUIRE(brl["amount"].as<double>() == 89.9);
        REQUIRE(brl["currency"].as<std::string>() == "BRL");

        auto chf = norm("100 CHF", eidos::SlotType::CURRENCY);
        REQUIRE(chf["amount"].as<double>() == 100.0);
        REQUIRE(chf["currency"].as<std::string>() == "CHF");

        auto fallback = norm("Free", eidos::SlotType::CURRENCY);
        REQUIRE(fallback.is_string());
        REQUIRE(fallback.as<std::string>() == "Free");
    }

    SECTION("NUMBER") {
        auto n1 = norm("42", eidos::SlotType::NUMBER);
        REQUIRE(n1.is_number());
        REQUIRE(n1.as<int64_t>() == 42);

        auto n2 = norm("1,234.56", eidos::SlotType::NUMBER);
        REQUIRE(n2.is_number());
        REQUIRE(n2.as<double>() == 1234.56);

        auto fallback = norm("N/A", eidos::SlotType::NUMBER);
        REQUIRE(fallback.is_string());
        REQUIRE(fallback.as<std::string>() == "N/A");
    }

    SECTION("ISO_DATE") {
        REQUIRE(norm("2026/12/15", eidos::SlotType::ISO_DATE).as<std::string>() == "2026-12-15");
        REQUIRE(norm("2026-12-15T10:30:00Z", eidos::SlotType::ISO_DATE).as<std::string>() == "2026-12-15T10:30:00Z");
    }

    SECTION("URL with base_url") {
        REQUIRE(norm("/p/123", eidos::SlotType::URL, "https://shop.example.com/catalog/list").as<std::string>() ==
                "https://shop.example.com/p/123");
        REQUIRE(norm("item.html", eidos::SlotType::URL, "https://shop.example.com/catalog/list").as<std::string>() ==
                "https://shop.example.com/catalog/item.html");
        REQUIRE(norm("//cdn.example.com/a.png", eidos::SlotType::URL, "https://shop.example.com/").as<std::string>() ==
                "https://cdn.example.com/a.png");
        REQUIRE(norm("https://other.com/x", eidos::SlotType::URL, "https://shop.example.com/").as<std::string>() ==
                "https://other.com/x");
    }

    SECTION("CLASS_LIST") {
        auto cls = norm("badge new featured", eidos::SlotType::CLASS_LIST);
        REQUIRE(cls.is_array());
        REQUIRE(cls.size() == 3);
        REQUIRE(cls[0].as<std::string>() == "badge");
        REQUIRE(cls[2].as<std::string>() == "featured");
    }
}

TEST_CASE("C ABI eidos_extract_html_with_options normalize_values is opt-in", "[eval][normalizer][capi]") {
    const std::string html =
        "<html><body><div class=\"list\">"
        "  <div class=\"item\"><a class=\"cta\" href=\"/p/1\">Widget A</a><span class=\"price\">$19.99</span><span class=\"qty\">5</span></div>"
        "  <div class=\"item\"><a class=\"cta\" href=\"/p/2\">Widget B</a><span class=\"price\">$29.50</span><span class=\"qty\">12</span></div>"
        "  <div class=\"item\"><a class=\"cta\" href=\"/p/3\">Widget C</a><span class=\"price\">$9.00</span><span class=\"qty\">1</span></div>"
        "</div></body></html>";

    const char *docs[] = {html.data()};
    const size_t lens[] = {html.size()};
    eidos_model_t *model = eidos_fit_html(docs, lens, 1, nullptr);
    REQUIRE(model != nullptr);

    // Default (normalize_values = false) emits raw strings
    char *raw_c = eidos_extract_html_json(model, html.data(), html.size());
    REQUIRE(raw_c != nullptr);
    auto raw_json = jsoncons::json::parse(raw_c);
    eidos_free_string(raw_c);
    REQUIRE(raw_json["records"][0]["price"].is_string());
    REQUIRE(raw_json["records"][0]["price"].as<std::string>() == "$19.99");

    // Opt-in normalize_values = true
    eidos_extract_options_t opts = eidos_default_extract_options();
    opts.normalize_values = true;
    opts.base_url = "https://shop.example.com/items/index.html";
    char *norm_c = eidos_extract_html_with_options(model, html.data(), html.size(), &opts);
    REQUIRE(norm_c != nullptr);
    auto norm_json = jsoncons::json::parse(norm_c);
    eidos_free_string(norm_c);

#if EIDOS_HAS_VALUE_NORMALIZATION
    REQUIRE(norm_json["records"][0]["price"].is_object());
    REQUIRE(norm_json["records"][0]["price"]["amount"].as<double>() == 19.99);
    REQUIRE(norm_json["records"][0]["price"]["currency"].as<std::string>() == "USD");
    REQUIRE(norm_json["records"][0]["qty"].is_number());
    REQUIRE(norm_json["records"][0]["qty"].as<int64_t>() == 5);
    INFO("norm_json: " << norm_json.to_string());
    REQUIRE(norm_json["records"][0]["cta_href"].as<std::string>() == "https://shop.example.com/p/1");
#else
    REQUIRE(norm_json["records"][0]["price"].is_string());
#endif

    eidos_free_model(model);
}

TEST_CASE("ValueNormalizer normalizes extended SlotTypes and locale options", "[eval][normalizer]") {
    eidos::RuntimeContext ctx;
    const auto snap = ctx.snapshot();
    std::string out;

    auto norm_ctx = [&](std::string_view raw, eidos::SlotType st, const eidos::CompiledContext &c, std::string_view base = "") {
        out.clear();
        eidos::eval::append_normalized_json_value(out, raw, st, base, &c);
        return jsoncons::json::parse(out);
    };

#if EIDOS_HAS_VALUE_NORMALIZATION
    SECTION("PHONE E.164 normalization with default_phone_country") {
        REQUIRE(norm_ctx("+1 (555) 123-4567", eidos::SlotType::PHONE, *snap).as<std::string>() == "+15551234567");
        REQUIRE(norm_ctx("tel:+55 11 98765-4321", eidos::SlotType::PHONE, *snap).as<std::string>() == "+5511987654321");
        REQUIRE(norm_ctx("(555) 234-5678", eidos::SlotType::PHONE, *snap).as<std::string>() == "+15552345678");

        eidos::RuntimeContext br_ctx;
        REQUIRE(br_ctx.load_json(R"({"locale": "pt-BR"})", true));
        const auto br_snap = br_ctx.snapshot();
        REQUIRE(norm_ctx("(11) 98765-4321", eidos::SlotType::PHONE, *br_snap).as<std::string>() == "+5511987654321");
    }

    SECTION("EMAIL, UUID, IP_ADDRESS, BOOLEAN, PERCENTAGE") {
        REQUIRE(norm_ctx("mailto:Support@Example.COM", eidos::SlotType::EMAIL, *snap).as<std::string>() == "support@example.com");
        REQUIRE(norm_ctx("550E8400-E29B-41D4-A716-446655440000", eidos::SlotType::UUID, *snap).as<std::string>() == "550e8400-e29b-41d4-a716-446655440000");
        REQUIRE(norm_ctx("192.168.1.1", eidos::SlotType::IP_ADDRESS, *snap).as<std::string>() == "192.168.1.1");

        REQUIRE(norm_ctx("yes", eidos::SlotType::BOOLEAN, *snap).as<bool>() == true);
        REQUIRE(norm_ctx("OFF", eidos::SlotType::BOOLEAN, *snap).as<bool>() == false);

        REQUIRE(norm_ctx("45.5%", eidos::SlotType::PERCENTAGE, *snap).as<double>() == 45.5);
    }

    SECTION("QUANTITY, DURATION, GEO_COORDS") {
        auto q = norm_ctx("500 mg", eidos::SlotType::QUANTITY, *snap);
        REQUIRE(q.is_object());
        REQUIRE(q["value"].as<double>() == 500.0);
        REQUIRE(q["unit"].as<std::string>() == "mg");

        REQUIRE(norm_ctx("1h 30m", eidos::SlotType::DURATION, *snap).as<double>() == 5400.0);
        REQUIRE(norm_ctx("00:01:30", eidos::SlotType::DURATION, *snap).as<double>() == 90.0);

        auto geo = norm_ctx("37.7749° N, 122.4194° W", eidos::SlotType::GEO_COORDS, *snap);
        REQUIRE(geo.is_object());
        REQUIRE(geo["lat"].as<double>() == 37.7749);
        REQUIRE(geo["lon"].as<double>() == -122.4194);
    }

    SECTION("NUMBER scientific notation and locale decimal_separator") {
        auto sci = norm_ctx("1.5e-3", eidos::SlotType::NUMBER, *snap);
        REQUIRE(sci.is_number());
        REQUIRE(sci.as<double>() == 0.0015);

        eidos::RuntimeContext br_ctx;
        REQUIRE(br_ctx.load_json(R"({"locale": "pt-BR"})", true));
        const auto br_snap = br_ctx.snapshot();
        REQUIRE(norm_ctx("1.234,56", eidos::SlotType::NUMBER, *br_snap).as<double>() == 1234.56);
        REQUIRE(norm_ctx("1.234", eidos::SlotType::NUMBER, *br_snap).as<int64_t>() == 1234);
    }
#endif
}
