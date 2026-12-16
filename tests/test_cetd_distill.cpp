#include <catch2/catch_test_macros.hpp>

#include "eidos.h"

#include <string>

TEST_CASE("CETD: boilerplate removal prunes link-heavy nav and footer blocks during distillation", "[cetd][distill]") {
    const std::string html = R"HTML(
        <html><body>
            <div class="top-nav">
                <a href="/1">Home</a> <a href="/2">News</a> <a href="/3">Sports</a>
                <a href="/4">Tech</a> <a href="/5">Science</a> <a href="/6">Culture</a>
                <a href="/7">Opinion</a> <a href="/8">Video</a> <a href="/9">Podcasts</a>
            </div>
            <article class="main-story">
                <h1>Breakthrough in Deterministic Extraction</h1>
                <p>Researchers demonstrated a linear-time structural parser capable of isolating main article prose from dense navigation chrome without relying on visual rendering engines.</p>
                <p>The composite text density metric evaluates character-to-tag ratios weighted against hyperlink density across nested visual blocks.</p>
            </article>
            <div class="footer-links">
                <a href="/a">Privacy</a> <a href="/b">Terms</a> <a href="/c">Advertise</a>
                <a href="/d">Jobs</a> <a href="/e">Contact</a> <a href="/f">Help</a>
            </div>
        </body></html>
    )HTML";

    eidos_distill_config_t dcfg = eidos_default_distill_config();
    dcfg.enable_cetd_boilerplate_removal = true;
    dcfg.top_k_containers = 3;

    char *distilled = eidos_distill_html(html.c_str(), html.size(), &dcfg);
    REQUIRE(distilled != nullptr);
    const std::string out(distilled);
    eidos_free_string(distilled);

    CHECK(out.find("Researchers demonstrated a linear-time structural parser") != std::string::npos);
    CHECK(out.find("top-nav") == std::string::npos);
    CHECK(out.find("footer-links") == std::string::npos);
}
