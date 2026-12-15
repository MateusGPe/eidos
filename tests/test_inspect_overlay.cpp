#include <catch2/catch_test_macros.hpp>

#include "eidos.h"

#include <string>

TEST_CASE("Visual HTML debug overlay for model inspect and model-free distill", "[eval][distill][inspect]") {
    const std::string train_html =
        "<html><body><section class=\"grid\">"
        "  <article class=\"card\"><h2 class=\"title\">Alpha</h2><span class=\"price\">$10</span></article>"
        "  <article class=\"card\"><h2 class=\"title\">Beta</h2><span class=\"price\">$20</span></article>"
        "  <article class=\"card\"><h2 class=\"title\">Gamma</h2><span class=\"price\">$30</span></article>"
        "</section></body></html>";

    const std::string test_html =
        "<html><body><section class=\"grid\">"
        "  <article class=\"card\"><h2 class=\"title\">Delta</h2><span class=\"price\">$40</span></article>"
        "  <article class=\"card\"><div><div><div><span><i><b>Outlier</b></i></span></div></div></div></article>"
        "</section></body></html>";

    const char *docs[] = {train_html.data()};
    const size_t lens[] = {train_html.size()};
    eidos_model_t *model = eidos_fit_html(docs, lens, 1, nullptr);
    REQUIRE(model != nullptr);

    REQUIRE(eidos_inspect_html(nullptr, test_html.data(), test_html.size(), nullptr) == nullptr);

#if EIDOS_HAS_INSPECT_OVERLAY
    SECTION("Model-based eidos_inspect_html highlights container, records, slots, and outliers") {
        char *rep_c = eidos_inspect_html(model, test_html.data(), test_html.size(), nullptr);
        REQUIRE(rep_c != nullptr);
        const std::string rep(rep_c);
        eidos_free_string(rep_c);
        INFO("rep: " << rep);

        REQUIRE(rep.find("<!DOCTYPE html>") != std::string::npos);
        REQUIRE(rep.find("eidos-overlay-legend") != std::string::npos);
        REQUIRE(rep.find("eidos-container") != std::string::npos);
        REQUIRE(rep.find("eidos-record") != std::string::npos);
        REQUIRE(rep.find("Delta") != std::string::npos);
        REQUIRE(rep.find("eidos-slot") != std::string::npos);
    }

    SECTION("Model-free distill EIDOS_DISTILL_OVERLAY_HTML highlights MDR candidates") {
        eidos_distill_config_t dcfg = eidos_default_distill_config();
        dcfg.format = EIDOS_DISTILL_OVERLAY_HTML;
        char *ov_c = eidos_distill_html(train_html.data(), train_html.size(), &dcfg);
        REQUIRE(ov_c != nullptr);
        const std::string ov(ov_c);
        eidos_free_string(ov_c);

        REQUIRE(ov.find("<!DOCTYPE html>") != std::string::npos);
        REQUIRE(ov.find("eidos-overlay-legend") != std::string::npos);
        REQUIRE(ov.find("eidos-mdr-candidate") != std::string::npos);
        REQUIRE(ov.find("Alpha") != std::string::npos);
    }
#else
    REQUIRE(eidos_inspect_html(model, test_html.data(), test_html.size(), nullptr) == nullptr);
#endif

    eidos_free_model(model);
}
