#include <catch2/catch_test_macros.hpp>

#include "context/runtime_context.hpp"

#include <cmath>
#include <limits>
#include <string>
#include <vector>

TEST_CASE("RuntimeContext coverage: all slot types, locales & setter branches",
          "[context][coverage]") {
    eidos::RuntimeContext ctx;

    // Set every slot type in type_slot_names + an unknown slot type
    for (std::string_view type_name : {
             "text",
             "number",
             "currency",
             "url",
             "iso_date",
             "class_list",
             "phone",
             "email",
             "quantity",
             "duration",
             "boolean",
             "percentage",
             "ip_address",
             "uuid",
             "geo_coords",
             "nonexistent_slot_type",
         }) {
        CAPTURE(type_name);
        CHECK(ctx.set_map_entry("type_slot_names", std::string(type_name), "custom_" + std::string(type_name)));
    }
    CHECK_FALSE(ctx.set_map_entry("unknown_map", "k", "v"));
    CHECK_FALSE(ctx.set_map_entry("type_slot_names", "", "v"));
    CHECK_FALSE(ctx.set_map_entry("type_slot_names", "k", ""));

    auto snap = ctx.snapshot();
    CHECK(snap->lookup_type_slot(eidos::SlotType::IP_ADDRESS) == "custom_ip_address");
    CHECK(snap->lookup_type_slot(eidos::SlotType::UUID) == "custom_uuid");
    CHECK(snap->lookup_type_slot(eidos::SlotType::GEO_COORDS) == "custom_geo_coords");
    CHECK(snap->lookup_type_slot(static_cast<eidos::SlotType>(eidos::kSlotTypeCount + 5)).empty());

    // Non-alpha bigram guards
    CHECK_FALSE(snap->is_common_bigram('1', 'a'));
    CHECK_FALSE(snap->is_common_bigram('a', '9'));
    CHECK_FALSE(snap->is_common_bigram('A', 'b'));

    // Raw list field add_list_item + duplicate + unknown key
    CHECK(ctx.add_list_item("non_semantic_class_regexes", "^tmp_[0-9]+$"));
    CHECK(ctx.add_list_item("non_semantic_class_regexes", "^tmp_[0-9]+$")); // duplicate idempotent
    CHECK_FALSE(ctx.add_list_item("no_such_list_key", "val"));
    CHECK_FALSE(ctx.add_list_item("purchase_cues", ""));

    // Float & uint setters (valid + unknown keys)
    CHECK(ctx.set_float("css_obfuscation_threshold", 0.85f));
    CHECK(ctx.set_float("type_inference_min_ratio", 0.55f));
    CHECK_FALSE(ctx.set_float("no_such_float", 1.0f));
    CHECK(ctx.set_uint("css_min_hash_length", 7));
    CHECK(ctx.set_uint("css_max_utility_length", 6));
    CHECK_FALSE(ctx.set_uint("no_such_uint", 1));

    snap = ctx.snapshot();
    CHECK(snap->css_obfuscation_threshold == 0.85f);
    CHECK(snap->type_inference_min_ratio == 0.55f);
    CHECK(snap->css_min_hash_length == 7);
    CHECK(snap->css_max_utility_length == 6);

    // Locale presets via load_json
    const struct {
        const char *locale;
        char dec;
        char thou;
        const char *phone;
    } kLocales[] = {
        {"pt-BR", ',', '.', "BR"},
        {"de-DE", ',', '.', "DE"},
        {"es-ES", ',', '.', "ES"},
        {"it-IT", ',', '.', "IT"},
        {"fr-FR", ',', ' ', "FR"},
        {"en-US", '.', ',', "US"},
        {"en-GB", '.', ',', "GB"},
        {"ja-JP", '.', ',', "JP"},
    };
    for (const auto &tc : kLocales) {
        CAPTURE(tc.locale);
        std::string json = std::string(R"({"locale":")") + tc.locale + R"("})";
        REQUIRE(ctx.load_json(json, /*merge=*/false));
        auto s = ctx.snapshot();
        CHECK(s->decimal_separator == tc.dec);
        CHECK(s->thousands_separator == tc.thou);
        CHECK(s->default_phone_country == tc.phone);
    }

    // Explicit separator overrides over locale preset
    REQUIRE(ctx.load_json(R"({"locale":"pt-BR","decimal_separator":".","thousands_separator":","})", false));
    snap = ctx.snapshot();
    CHECK(snap->decimal_separator == '.');
    CHECK(snap->thousands_separator == ',');

    // Adversarial malformed JSON must return false without corrupting state
    CHECK_FALSE(ctx.load_json("{truncated", false));
    CHECK_FALSE(ctx.load_json("[]", false));
    CHECK_FALSE(ctx.load_json("", false));
    CHECK(ctx.snapshot()->decimal_separator == '.');

    ctx.reset();
    CHECK(ctx.snapshot()->css_min_hash_length == 5);
}
