#include <catch2/catch_test_macros.hpp>
#include <jsoncons/json.hpp>

#include "classifier.hpp"
#include "context/runtime_context.hpp"
#include "css/class_classifier.hpp"
#include "eidos.h"

#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {

struct UniqueCtx {
    eidos_context_t *ptr = nullptr;
    explicit UniqueCtx(eidos_context_t *p = nullptr) : ptr(p) {}
    ~UniqueCtx() { eidos_context_free(ptr); }
    UniqueCtx(const UniqueCtx &) = delete;
    UniqueCtx &operator=(const UniqueCtx &) = delete;
};

struct UniqueModel {
    eidos_model_t *ptr = nullptr;
    explicit UniqueModel(eidos_model_t *p = nullptr) : ptr(p) {}
    ~UniqueModel() { eidos_free_model(ptr); }
    UniqueModel(const UniqueModel &) = delete;
    UniqueModel &operator=(const UniqueModel &) = delete;
};

std::string take_str(char *s) {
    if (!s) return {};
    std::string out(s);
    eidos_free_string(s);
    return out;
}

} // namespace

TEST_CASE("RuntimeContext JSON save/load round-trip and merge semantics", "[context]") {
    UniqueCtx ctx(eidos_context_create());
    REQUIRE(ctx.ptr != nullptr);

    const std::string initial_json = take_str(eidos_context_save_json(ctx.ptr));
    REQUIRE(!initial_json.empty());

    // Invalid JSON must fail without corrupting existing state
    REQUIRE_FALSE(eidos_context_load_json(ctx.ptr, "{bad json", 9, false));
    REQUIRE_FALSE(eidos_context_load_json(ctx.ptr, nullptr, 0, false));
    REQUIRE(take_str(eidos_context_save_json(ctx.ptr)) == initial_json);

    // Partial merge overlay updates only specified fields
    const std::string patch = R"({
        "currency_prefixes": ["CHF", "BTC"],
        "type_inference_min_ratio": 0.5
    })";
    REQUIRE(eidos_context_load_json(ctx.ptr, patch.data(), patch.size(), true));

    const auto snap = ctx.ptr->impl.snapshot();
    REQUIRE(snap->currency_prefixes.size() == 2);
    REQUIRE(snap->currency_prefixes[0] == "CHF");
    REQUIRE(snap->currency_prefixes[1] == "BTC");
    REQUIRE(snap->type_inference_min_ratio == 0.5f);
    // Unspecified fields preserved from defaults
    REQUIRE(!snap->purchase_cues.empty());
    REQUIRE(!snap->generic_classes.empty());

    // Full replace clears unspecified lists or resets to empty/default
    const std::string full = R"({
        "currency_prefixes": ["SEK"],
        "purchase_cues": ["kop"]
    })";
    REQUIRE(eidos_context_load_json(ctx.ptr, full.data(), full.size(), false));
    const auto snap2 = ctx.ptr->impl.snapshot();
    REQUIRE(snap2->currency_prefixes.size() == 1);
    REQUIRE(snap2->currency_prefixes[0] == "SEK");
    REQUIRE(snap2->purchase_cues.size() == 1);
    REQUIRE(snap2->purchase_cues[0] == "kop");
    REQUIRE(snap2->generic_classes.empty());

    // Round-trip save -> load -> save is a fixed point
    const std::string saved = take_str(eidos_context_save_json(ctx.ptr));
    UniqueCtx ctx2(eidos_context_create());
    REQUIRE(eidos_context_load_json(ctx2.ptr, saved.data(), saved.size(), false));
    REQUIRE(take_str(eidos_context_save_json(ctx2.ptr)) == saved);

    // Reset restores built-in defaults
    eidos_context_reset(ctx.ptr);
    REQUIRE(take_str(eidos_context_save_json(ctx.ptr)) == initial_json);
}

TEST_CASE("Custom currencies and type_inference_min_ratio decouple slot type inference", "[context]") {
    UniqueCtx ctx(eidos_context_create());
    REQUIRE(ctx.ptr != nullptr);

    const std::string html =
        "<ul>"
        "<li><span class='v'>XAF 19.90</span></li>"
        "<li><span class='v'>XAF 25.00</span></li>"
        "<li><span class='v'>XAF 9.50</span></li>"
        "</ul>";
    const char *docs[] = {html.c_str()};
    const size_t lens[] = {html.size()};

    // With default context, XAF is not a built-in currency prefix -> LCS strips "XAF " -> NUMBER
    {
        eidos_config_t cfg = eidos_default_config();
        cfg.context = ctx.ptr;
        UniqueModel m(eidos_fit_html(docs, lens, 1, &cfg));
        REQUIRE(m.ptr != nullptr);
        const auto rules = jsoncons::json::parse(take_str(eidos_save_rules_json(m.ptr)));
        bool found_number = false;
        for (const auto &s : rules["slots"].array_range()) {
            if (s["name"].as<std::string>() == "v") {
                found_number = (s["inferred_type"].as<int>() == static_cast<int>(eidos::SlotType::NUMBER));
            }
        }
        REQUIRE(found_number);
    }

    // Add XAF at runtime -> inferred as CURRENCY
    REQUIRE(eidos_context_add_list_item(ctx.ptr, "currency_prefixes", "XAF"));
    {
        eidos_config_t cfg = eidos_default_config();
        cfg.context = ctx.ptr;
        UniqueModel m(eidos_fit_html(docs, lens, 1, &cfg));
        REQUIRE(m.ptr != nullptr);
        const auto rules = jsoncons::json::parse(take_str(eidos_save_rules_json(m.ptr)));
        bool found_currency = false;
        for (const auto &s : rules["slots"].array_range()) {
            if (s["name"].as<std::string>() == "v") {
                found_currency = (s["inferred_type"].as<int>() == static_cast<int>(eidos::SlotType::CURRENCY));
            }
        }
        REQUIRE(found_currency);
    }

    // Test custom type_inference_min_ratio (2/4 = 0.50)
    const std::vector<std::string> mixed = {"CHF 10", "CHF 20", "N/A", "TBD"};
    {
        const auto snap = ctx.ptr->impl.snapshot();
        REQUIRE(eidos::infer_slot_type(mixed, "", *snap) == eidos::SlotType::TEXT);
    }
    REQUIRE(eidos_context_set_float(ctx.ptr, "type_inference_min_ratio", 0.50f));
    {
        const auto snap = ctx.ptr->impl.snapshot();
        REQUIRE(eidos::infer_slot_type(mixed, "", *snap) == eidos::SlotType::CURRENCY);
    }
}

TEST_CASE("Custom language purchase cues, exclusions, and slot naming overrides", "[context]") {
    UniqueCtx ctx(eidos_context_create());
    REQUIRE(ctx.ptr != nullptr);

    // German e-commerce page with bare numeric price + German CTA "In den Warenkorb"
    // and German rating class "bewertung"
    const std::string html =
        "<div class='grid'>"
        "  <div class='card'>"
        "    <h1>Produkt A</h1>"
        "    <span class='wert'>19.90</span>"
        "    <span class='bewertung'>4.8</span>"
        "    <button>In den Warenkorb</button>"
        "  </div>"
        "  <div class='card'>"
        "    <h1>Produkt B</h1>"
        "    <span class='wert'>29.90</span>"
        "    <span class='bewertung'>4.5</span>"
        "    <button>In den Warenkorb</button>"
        "  </div>"
        "</div>";
    const char *docs[] = {html.c_str()};
    const size_t lens[] = {html.size()};

    const char *cues[] = {"warenkorb", "kaufen"};
    const char *excludes[] = {"bewertung"};
    REQUIRE(eidos_context_set_list(ctx.ptr, "purchase_cues", cues, 2));
    REQUIRE(eidos_context_set_list(ctx.ptr, "non_price_number_exclusions", excludes, 1));
    REQUIRE(eidos_context_set_map_entry(ctx.ptr, "tag_slot_names", "h1", "titel"));
    REQUIRE(eidos_context_set_map_entry(ctx.ptr, "type_slot_names", "CURRENCY", "preis"));

    eidos_config_t cfg = eidos_default_config();
    cfg.context = ctx.ptr;
    UniqueModel m(eidos_fit_html(docs, lens, 1, &cfg));
    REQUIRE(m.ptr != nullptr);

    const auto rules = jsoncons::json::parse(take_str(eidos_save_rules_json(m.ptr)));
    bool titel_ok = false;
    bool wert_is_currency = false;
    bool bewertung_is_number = false;
    for (const auto &s : rules["slots"].array_range()) {
        const std::string name = s["name"].as<std::string>();
        const int type = s["inferred_type"].as<int>();
        if (name == "titel") titel_ok = true;
        if (name == "wert") wert_is_currency = (type == static_cast<int>(eidos::SlotType::CURRENCY));
        if (name == "bewertung") bewertung_is_number = (type == static_cast<int>(eidos::SlotType::NUMBER));
    }
    INFO("rules=" << rules.to_string());
    REQUIRE(titel_ok);
    REQUIRE(wert_is_currency);
    REQUIRE(bewertung_is_number);
}

TEST_CASE("Custom CSS heuristics and analytics attr prefixes", "[context]") {
    UniqueCtx ctx(eidos_context_create());
    REQUIRE(ctx.ptr != nullptr);

    REQUIRE(eidos_context_add_list_item(ctx.ptr, "css_hash_prefixes", "myhash-"));
    REQUIRE(eidos_context_add_list_item(ctx.ptr, "css_semantic_prefixes", "mysem-"));

    const auto snap = ctx.ptr->impl.snapshot();
    eidos::css_heuristics::ClassifierConfig ccfg;
    const auto r_hash = eidos::css_heuristics::classify_class_name("myhash-9a8b7c", ccfg, 1, *snap);
    REQUIRE(r_hash.is_obfuscated);

    const auto r_sem = eidos::css_heuristics::classify_class_name("mysem-header", ccfg, 1, *snap);
    REQUIRE_FALSE(r_sem.is_obfuscated);
}

TEST_CASE("RuntimeContext is thread-safe under concurrent readers and writers", "[context]") {
    UniqueCtx ctx(eidos_context_create());
    REQUIRE(ctx.ptr != nullptr);

    std::atomic<bool> stop{false};
    std::vector<std::thread> readers;
    for (int t = 0; t < 4; ++t) {
        readers.emplace_back([&]() {
            const std::vector<std::string> vals = {"$10.00", "$20.00"};
            while (!stop.load(std::memory_order_relaxed)) {
                const auto snap = ctx.ptr->impl.snapshot();
                (void)eidos::infer_slot_type(vals, "", *snap);
            }
        });
    }

    for (int i = 0; i < 50; ++i) {
        const char *list_a[] = {"$", "CHF"};
        const char *list_b[] = {"$", "EUR", "GBP"};
        if (i % 2 == 0) {
            REQUIRE(eidos_context_set_list(ctx.ptr, "currency_prefixes", list_a, 2));
        } else {
            REQUIRE(eidos_context_set_list(ctx.ptr, "currency_prefixes", list_b, 3));
        }
    }
    stop.store(true, std::memory_order_relaxed);
    for (auto &th : readers) {
        th.join();
    }
}

TEST_CASE("RuntimeContext add_list_item persists across subsequent language/toolkit narrowing", "[context][packs]") {
    UniqueCtx ctx(eidos_context_create());
    REQUIRE(ctx.ptr != nullptr);
    REQUIRE(eidos_context_add_list_item(ctx.ptr, "currency_prefixes", "CHF"));
    const char *langs[] = {"en"};
    REQUIRE(eidos_context_set_list(ctx.ptr, "languages", langs, 1));
    char *saved_c = eidos_context_save_json(ctx.ptr);
    REQUIRE(saved_c != nullptr);
    const std::string saved(saved_c);
    eidos_free_string(saved_c);
    REQUIRE(saved.find("\"CHF\"") != std::string::npos);
}

TEST_CASE("RuntimeContext handles malformed JSON and unknown list keys gracefully", "[context][adversarial]") {
    UniqueCtx ctx(eidos_context_create());
    REQUIRE(ctx.ptr != nullptr);

    const std::string bad_json = "{not valid json";
    REQUIRE_FALSE(eidos_context_load_json(ctx.ptr, bad_json.data(), bad_json.size(), true));
    REQUIRE_FALSE(eidos_context_load_json(ctx.ptr, nullptr, 0, true));
    REQUIRE_FALSE(eidos_context_add_list_item(ctx.ptr, "nonexistent_list_key", "foo"));
    const char *items[] = {"a"};
    REQUIRE_FALSE(eidos_context_set_list(ctx.ptr, "nonexistent_list_key", items, 1));
    REQUIRE_FALSE(eidos_context_set_list(ctx.ptr, nullptr, items, 1));
}
