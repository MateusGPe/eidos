#include <catch2/catch_test_macros.hpp>

#include "classifier.hpp"
#include "context/runtime_context.hpp"
#include "eidos.h"

#include <string>
#include <vector>

using namespace eidos;

TEST_CASE("slot_type_inference: UTF-8 NBSP currency and extensible RE2 type_pattern_regexes", "[pattern_detectors]") {
    RuntimeContext ctx;
    REQUIRE(ctx.load_json(R"({
        "type_pattern_regexes": {
            "CURRENCY": ["^(?i)BRL\\s+[0-9]+([.,][0-9]{2})?$"],
            "ISO_DATE": ["^[0-9]{2}/[0-9]{2}/[0-9]{4}$"]
        }
    })", true));
    const auto snap = ctx.snapshot();

#if EIDOS_HAS_UTF8PROC
    const std::vector<std::string> nbsp_prices = {
        "\xC2\xA0R$\xC2\xA0" "19,90\xC2\xA0",
        "R$\xC2\xA0" "29,90",
        "\xE2\x82\xAC\xC2\xA0" "49.00"
    };
    REQUIRE(infer_slot_type(nbsp_prices, "", *snap) == SlotType::CURRENCY);
    REQUIRE(value_matches_slot_type("R$\xC2\xA0" "99,00", SlotType::CURRENCY, "", *snap));
#endif

#if EIDOS_HAS_RE2
    const std::vector<std::string> brl_prices = {"BRL 10.50", "BRL 25.00", "BRL 99"};
    REQUIRE(infer_slot_type(brl_prices, "", *snap) == SlotType::CURRENCY);
    REQUIRE(value_matches_slot_type("BRL 42.90", SlotType::CURRENCY, "", *snap));

    const std::vector<std::string> br_dates = {"14/12/2026", "01/01/2027"};
    REQUIRE(infer_slot_type(br_dates, "", *snap) == SlotType::ISO_DATE);
#endif
}

TEST_CASE("classifier: purchase_cues UTF-8 and regexes boost numeric price slots", "[pattern_detectors]") {
    RuntimeContext ctx;
    REQUIRE(ctx.load_json(R"({
        "purchase_cues": ["pre\u00e7o", "comprar"],
        "purchase_cue_regexes": ["(?i)\\badd\\s+to\\s+basket\\b"],
        "non_price_number_exclusion_regexes": ["^rating-\\d+$"]
    })", true));

    const std::string html = R"(
        <html><body><div class="list">
          <div class="card">
            <span class="val">19.90</span>
            <button class="cta">Ver Pre)" "\xC3\x87" R"(o</button>
          </div>
          <div class="card">
            <span class="val">29.90</span>
            <button class="cta">Add to   basket</button>
          </div>
          <div class="card">
            <span class="val">39.90</span>
            <button class="cta">COMPRAR</button>
          </div>
        </div></body></html>
    )";

    eidos_context_t c_ctx;
    REQUIRE(c_ctx.impl.load_json(ctx.save_json(), false));

    eidos_config_t cfg = eidos_default_config();
    cfg.context = &c_ctx;
    const char *docs[] = {html.c_str()};
    const size_t lens[] = {html.size()};

    eidos_model_t *m = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(m != nullptr);
    char *rules = eidos_save_rules_json(m);
    REQUIRE(rules != nullptr);
    const std::string rules_str(rules);
    eidos_free_string(rules);
    eidos_free_model(m);

#if EIDOS_HAS_UTF8PROC && EIDOS_HAS_RE2
    // With UTF-8 "preço" + regex "add to basket" + "comprar" cues, numeric ".val" is promoted to CURRENCY (2).
    REQUIRE(rules_str.find("\"inferred_type\":2") != std::string::npos);
#endif
}

TEST_CASE("RuntimeContext: non_semantic_class_regexes and transient_state_class_regexes filter in pipeline", "[pattern_detectors]") {
    RuntimeContext ctx;
    REQUIRE(ctx.load_json(R"({
        "non_semantic_class_regexes": ["^tw-[a-z0-9-]+$"],
        "transient_state_class_regexes": ["^anim-[a-z]+$"]
    })", true));

    const std::string html = R"(
        <html><body><section class="feed anim-fade">
          <article class="product-row anim-enter">
            <h2 class="tw-text-lg title">Alpha Widget</h2>
            <span class="tw-font-bold price">$10.00</span>
          </article>
          <article class="product-row anim-enter">
            <h2 class="tw-text-lg title">Beta Widget</h2>
            <span class="tw-font-bold price">$20.00</span>
          </article>
          <article class="product-row anim-enter">
            <h2 class="tw-text-lg title">Gamma Widget</h2>
            <span class="tw-font-bold price">$30.00</span>
          </article>
        </section></body></html>
    )";

    eidos_context_t c_ctx;
    REQUIRE(c_ctx.impl.load_json(ctx.save_json(), false));

    eidos_config_t cfg = eidos_default_config();
    cfg.context = &c_ctx;
    const char *docs[] = {html.c_str()};
    const size_t lens[] = {html.size()};

    eidos_model_t *m = eidos_fit_html(docs, lens, 1, &cfg);
    REQUIRE(m != nullptr);
    char *rules = eidos_save_rules_json(m);
    REQUIRE(rules != nullptr);
    const std::string rules_str(rules);
    eidos_free_string(rules);
    eidos_free_model(m);

#if EIDOS_HAS_RE2
    // tw-* classes should be skipped in slot naming, so "title" and "price" win.
    REQUIRE(rules_str.find("\"title\"") != std::string::npos);
    REQUIRE(rules_str.find("\"price\"") != std::string::npos);
    REQUIRE(rules_str.find("tw_text_lg") == std::string::npos);
#endif
}
