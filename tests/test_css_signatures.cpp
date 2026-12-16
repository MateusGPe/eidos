#ifdef EIDOS_HAS_CSS_SIGNATURES

#include "eidos.h"
#include "eidos_css.h"
#include "eidos_css.hpp"
#include "eidos_lxq.hpp"
#include "fingerprint.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>

using namespace eidos::css;

TEST_CASE("Lexbor CSS parser canonicalizes declarations regardless of property order", "[css]") {
    const std::string css1 = R"css(
        .sc-a1b2c3 {
            color: #111;
            display: flex;
            padding: 8px 12px;
        }
    )css";
    const std::string css2 = R"css(
        .sc-x9y8z7 {
            padding:   8px   12px;
            display: flex;
            color: #111;
        }
    )css";

    const auto s1 = analyze_css_and_html({css1}, {});
    const auto s2 = analyze_css_and_html({css2}, {});

    REQUIRE(s1.signatures.size() == 1);
    REQUIRE(s2.signatures.size() == 1);
    CHECK(s1.signatures[0].is_random_or_minified);
    CHECK(s1.signatures[0].token_kind == "hashed");
    CHECK(s2.signatures[0].is_random_or_minified);
    CHECK(s1.signatures[0].prop_hash == s2.signatures[0].prop_hash);
    CHECK(s1.signatures[0].prop_hash != 0);
}

TEST_CASE("Detects random and minified classes while sparing semantic classes", "[css]") {
    const std::string css = R"css(
        .a { display: flex; gap: 8px; }
        .b1 { padding: 4px; color: red; }
        ._c { margin: 0; }
        .css-1x9a2bc { font-weight: bold; }
        .Card_root__a7B2c { border: 1px solid #ccc; }
        .product-card { display: grid; }
        .nav { display: flex; }
    )css";

    const auto store = analyze_css_and_html({css}, {});
    std::unordered_map<std::string, const CssClassSignature *> by_name;
    for (const auto &s : store.signatures) {
        by_name[s.class_name] = &s;
    }

    REQUIRE(by_name.count("a") == 1);
    CHECK(by_name["a"]->is_random_or_minified);
    CHECK(by_name["a"]->token_kind == "minified");

    REQUIRE(by_name.count("b1") == 1);
    CHECK(by_name["b1"]->is_random_or_minified);
    CHECK(by_name["b1"]->token_kind == "minified");

    REQUIRE(by_name.count("_c") == 1);
    CHECK(by_name["_c"]->is_random_or_minified);

    REQUIRE(by_name.count("css-1x9a2bc") == 1);
    CHECK(by_name["css-1x9a2bc"]->is_random_or_minified);
    CHECK(by_name["css-1x9a2bc"]->token_kind == "hashed");

    REQUIRE(by_name.count("Card_root__a7B2c") == 1);
    CHECK(by_name["Card_root__a7B2c"]->is_random_or_minified);

    REQUIRE(by_name.count("product-card") == 1);
    CHECK_FALSE(by_name["product-card"]->is_random_or_minified);
    CHECK(by_name["product-card"]->token_kind == "semantic");

    REQUIRE(by_name.count("nav") == 1);
    CHECK_FALSE(by_name["nav"]->is_random_or_minified);
}

TEST_CASE("Reads embedded <style> and inline style attributes, groups by HTML similar use", "[css]") {
    const std::string html1 = R"html(
        <html><head><style>
            .a { display: flex; padding: 12px; border: 1px solid #ddd; }
            .x1 { color: #222; font-weight: 700; }
        </style></head>
        <body>
            <ul class="catalog">
                <li class="a"><span class="x1">Item 1</span><em style="color: green; font-size: 12px;">In stock</em></li>
                <li class="a"><span class="x1">Item 2</span></li>
            </ul>
        </body></html>
    )html";

    const std::string html2 = R"html(
        <html><head><style>
            .b { border: 1px solid #ddd; padding: 12px; display: flex; }
            .y2 { font-weight: 700; color: #222; }
            .z9 { display: flex; padding: 12px; border: 1px solid #ddd; }
        </style></head>
        <body>
            <ul class="catalog">
                <li class="b"><span class="y2">Item 3</span><em>In stock</em></li>
                <li class="b"><span class="y2">Item 4</span></li>
            </ul>
            <footer><button class="z9">Subscribe</button></footer>
        </body></html>
    )html";

    const auto store = analyze_css_and_html({}, {html1, html2});

    // Inline style="..." parsed
    REQUIRE(store.inline_signatures.size() == 1);
    CHECK(store.inline_signatures[0].token_kind == "inline");
    CHECK(store.inline_signatures[0].prop_hash != 0);

    // .a and .b share property signature AND <li> HTML usage -> grouped together
    // .z9 shares property signature with .a/.b, but is on <button> inside <footer> -> separate group!
    bool found_ab_group = false;
    bool z9_separated = false;
    for (const auto &g : store.groups) {
        bool has_a = false, has_b = false, has_z9 = false;
        for (const auto &m : g.members) {
            if (m == "a") has_a = true;
            if (m == "b") has_b = true;
            if (m == "z9") has_z9 = true;
        }
        if (has_a && has_b && !has_z9) {
            found_ab_group = true;
        }
        if (has_z9 && !has_a && !has_b) {
            z9_separated = true;
        }
    }
    CHECK(found_ab_group);
    CHECK(z9_separated);
}

TEST_CASE("Resolves local relative <link rel=stylesheet> when base_dir is set", "[css]") {
    namespace fs = std::filesystem;
    const fs::path tmp_dir = fs::temp_directory_path() / "eidos_css_link_test";
    fs::create_directories(tmp_dir);
    {
        std::ofstream ofs(tmp_dir / "app.css");
        ofs << ".sc-9a8b7c { display: block; margin: 4px; }\n";
    }

    const std::string html = R"html(
        <html><head><link rel="stylesheet" href="app.css"></head>
        <body><div class="sc-9a8b7c">Hello</div></body></html>
    )html";

    CssAnalyzeConfig cfg;
    cfg.resolve_local_links = true;
    cfg.base_dir = tmp_dir.string();

    const auto store = analyze_css_and_html({}, {html}, nullptr, cfg);
    fs::remove_all(tmp_dir);

    REQUIRE(store.signatures.size() == 1);
    CHECK(store.signatures[0].class_name == "sc-9a8b7c");
    CHECK(store.signatures[0].is_random_or_minified);
}

TEST_CASE("JSON export/import round-trip and cross-build class matching + canonicalization", "[css]") {
    const std::string train_css = R"css(
        .sc-old111 { display: flex; padding: 10px; border-radius: 4px; }
        .sc-old222 { font-size: 18px; color: #333; }
    )css";
    const std::string train_html = R"html(
        <html><body><div class="list">
            <div class="sc-old111"><span class="sc-old222">A</span></div>
            <div class="sc-old111"><span class="sc-old222">B</span></div>
        </div></body></html>
    )html";

    const auto ref_store = analyze_css_and_html({train_css}, {train_html});
    const std::string exported = export_signatures_json(ref_store);

    CssSignatureStore imported;
    std::string err;
    REQUIRE(import_signatures_json(exported, imported, &err));
    CHECK(imported.signatures.size() == ref_store.signatures.size());
    CHECK(imported.groups.size() == ref_store.groups.size());

    // New build rotates random class names
    const std::string test_css = R"css(
        .sc-new888 { border-radius: 4px; padding: 10px; display: flex; }
        .sc-new999 { color: #333; font-size: 18px; }
    )css";
    const std::string test_html = R"html(
        <html><body><div class="list">
            <div class="sc-new888"><span class="sc-new999">C</span></div>
        </div></body></html>
    )html";

    const auto obs_store = analyze_css_and_html({test_css}, {test_html});
    const auto matched = match_classes_to_groups(obs_store, imported);

    REQUIRE(matched.count("sc-new888") == 1);
    REQUIRE(matched.count("sc-new999") == 1);
    CHECK(matched.at("sc-new888") != matched.at("sc-new999"));

    // Verify canonicalize_flat_dom_classes rewrites tokens to stable eidos-css:<group_id>
    lq_document_t *doc = eidos_doc_parse_html(test_html.data(), test_html.size());
    REQUIRE(doc != nullptr);
    eidos::StringInterner interner;
    eidos::FlatDom dom;
    REQUIRE(eidos::ingest_document(*doc->doc, interner, dom));
    eidos_doc_free(doc);

    canonicalize_flat_dom_classes(dom, interner, matched);
    bool found_canonical = false;
    for (uint32_t cid : dom.class_token_ids) {
        if (interner.resolve(cid).starts_with("eidos-css:grp_")) {
            found_canonical = true;
            break;
        }
    }
    CHECK(found_canonical);
}

TEST_CASE("C11 ABI eidos_css_* lifecycle and round-trip", "[css]") {
    const char *css = ".a1 { display: flex; color: blue; }";
    const char *html = "<html><body><div class=\"a1\">hi</div></body></html>";

    eidos_css_config_t cfg = eidos_css_default_config();
    eidos_css_store_t *store = eidos_css_analyze(&css, nullptr, 1, &html, nullptr, 1, nullptr, &cfg);
    REQUIRE(store != nullptr);

    char *json = eidos_css_export_json(store);
    REQUIRE(json != nullptr);

    eidos_css_store_t *reimported = eidos_css_import_json(json, 0);
    REQUIRE(reimported != nullptr);

    char *matched_json = eidos_css_match_json(store, reimported, cfg.min_prop_jaccard, cfg.max_simhash_hamming);
    REQUIRE(matched_json != nullptr);
    CHECK(std::string(matched_json).find("a1") != std::string::npos);

    eidos_css_free_string(matched_json);
    eidos_css_free_string(json);
    eidos_css_store_free(reimported);
    eidos_css_store_free(store);
}

TEST_CASE("classify_class_token exposes scores, reasons, and DOM frequency adjustment", "[css]") {
    const auto bundler = classify_class_token("svelte-1a2b3c", 0, true, false);
    CHECK(bundler.is_obfuscated);
    CHECK(bundler.score >= 0.90f);
    CHECK(std::string(bundler.reason) == "known_bundler_signature");

    const auto minified = classify_class_token("a", 0, true, false);
    CHECK(minified.is_obfuscated);
    CHECK(std::string(minified.reason) == "minified_short");

    const auto semantic = classify_class_token("product-card-header", 0, true, false);
    CHECK_FALSE(semantic.is_obfuscated);
    CHECK(semantic.score < 0.50f);

    // Borderline statistical token: singleton DOM occurrence boosts, repeated (>= 5) suppresses
    const auto singleton = classify_class_token("q7z9k2", 1, false, false);
    const auto repeated = classify_class_token("q7z9k2", 5, false, false);
    CHECK(singleton.score > repeated.score);
    CHECK(singleton.is_obfuscated);
    CHECK_FALSE(repeated.is_obfuscated);
}

TEST_CASE("Subject-only attribution and pseudo-state scoping preserve base declarations", "[css]") {
    const std::string css = R"css(
        .sc-parent { display: flex; gap: 12px; }
        .sc-child { color: #111; font-size: 16px; }
        .sc-parent .sc-child { font-weight: 700; }
        .sc-child:hover { color: #f00; }
        .sc-child::before { content: '*'; color: #0a7; }
    )css";

    const auto store = analyze_css_and_html({css}, {});
    std::unordered_map<std::string, const CssClassSignature *> by_name;
    for (const auto &s : store.signatures) {
        by_name[s.class_name] = &s;
    }

    REQUIRE(by_name.count("sc-parent") == 1);
    REQUIRE(by_name.count("sc-child") == 1);

    // .sc-parent must NOT receive font-weight from ".sc-parent .sc-child"
    for (const auto &d : by_name["sc-parent"]->declarations) {
        CHECK(d.property != "font-weight");
    }

    // .sc-child must keep base color: #111111, gain font-weight, and scope :hover / ::before
    std::unordered_map<std::string, std::string> child_props;
    for (const auto &d : by_name["sc-child"]->declarations) {
        child_props[d.property] = d.value;
    }
    CHECK(child_props["color"] == "#111111");
    CHECK(child_props["font-weight"] == "700");
    CHECK(child_props[":hover|color"] == "#ff0000");
    CHECK(child_props["::before|color"] == "#00aa77");
}

TEST_CASE("Recursive @media/@layer/@supports/@container parsing and @keyframes skipping", "[css]") {
    const std::string css = R"css(
        @layer base {
            .sc-grid11 { display: grid; gap: 8px; }
        }
        @supports (display: grid) {
            .sc-grid11 { grid-template-columns: 1fr 1fr; }
        }
        @media (min-width: 768px) {
            .sc-grid11 { grid-template-columns: 1fr 1fr 1fr; }
        }
        @container (min-width: 400px) {
            .sc-grid11 { padding: 16px; }
        }
        @keyframes fadeIn {
            from { opacity: 0; }
            to { opacity: 1; }
        }
    )css";

    const auto store = analyze_css_and_html({css}, {});
    REQUIRE(store.signatures.size() == 1);
    const auto &sig = store.signatures[0];
    CHECK(sig.class_name == "sc-grid11");

    std::unordered_map<std::string, std::string> props;
    for (const auto &d : sig.declarations) {
        props[d.property] = d.value;
    }
    CHECK(props["display"] == "grid");
    CHECK(props["grid-template-columns"] == "1fr 1fr");
    CHECK(props["@media|grid-template-columns"] == "1fr 1fr 1fr");
    CHECK(props["@container|padding"] == "16px");
}

TEST_CASE("Value normalization and redundant vendor-prefix deduplication", "[css]") {
    const std::string css1 = R"css(
        .sc-norm11 {
            color: #FFF;
            margin: 0px 0em 0rem 0%;
            font-family: 'Roboto', sans-serif;
            -webkit-box-sizing: border-box;
            box-sizing: border-box;
        }
    )css";
    const std::string css2 = R"css(
        .sc-norm22 {
            box-sizing: border-box;
            font-family: "Roboto", sans-serif;
            margin: 0 0 0 0;
            color: #ffffff;
        }
    )css";

    const auto s1 = analyze_css_and_html({css1}, {});
    const auto s2 = analyze_css_and_html({css2}, {});
    REQUIRE(s1.signatures.size() == 1);
    REQUIRE(s2.signatures.size() == 1);
    CHECK(s1.signatures[0].prop_hash == s2.signatures[0].prop_hash);
}

TEST_CASE("Semantic classes are excluded from match_classes_to_groups", "[css]") {
    const std::string ref_css = ".sc-a1b2c3 { display: flex; padding: 12px; color: #111; }";
    const std::string ref_html = "<html><body><div class=\"sc-a1b2c3\">A</div></body></html>";
    const auto ref = analyze_css_and_html({ref_css}, {ref_html});

    const std::string obs_css = ".product-card { display: flex; padding: 12px; color: #111; }";
    const std::string obs_html = "<html><body><div class=\"product-card\">B</div></body></html>";
    const auto obs = analyze_css_and_html({obs_css}, {obs_html});

    const auto matched = match_classes_to_groups(obs, ref);
    CHECK(matched.count("product-card") == 0);
}

TEST_CASE("Anchor-bounded clustering prevents transitive chaining", "[css]") {
    // A shares 3/4 with B (0.75) and B shares 3/4 with C (0.75),
    // but A and C only share 2/4 (0.50) < 0.75 -> A and C must NOT end up in the same group.
    const std::string css = R"css(
        .sc-aaa111 { display: flex; padding: 10px; color: #111; margin: 4px; }
        .sc-bbb222 { display: flex; padding: 10px; color: #111; gap: 8px; }
        .sc-ccc333 { display: flex; padding: 10px; border: 1px solid #ccc; gap: 8px; }
    )css";
    const auto store = analyze_css_and_html({css}, {});
    for (const auto &grp : store.groups) {
        bool has_a = false;
        bool has_c = false;
        for (const auto &m : grp.members) {
            if (m == "sc-aaa111") has_a = true;
            if (m == "sc-ccc333") has_c = true;
        }
        CHECK_FALSE((has_a && has_c));
    }
}

TEST_CASE("Colliding (prop_hash, primary_tag) groups in distinct DOM contexts get unique group_ids", "[css]") {
    const std::string css = R"css(
        .sc-aside11 { display: flex; padding: 12px; border: 1px solid #ccc; }
        .sc-main22 { display: flex; padding: 12px; border: 1px solid #ccc; }
    )css";
    const std::string html = R"html(
        <html><body>
            <aside><nav><div class="sc-aside11"><span>Promo</span></div></nav></aside>
            <main><article><h2>Title</h2><section><div class="sc-main22"><span>Item</span><p>Desc</p></div></section></article></main>
        </body></html>
    )html";

    const auto store = analyze_css_and_html({css}, {html});
    REQUIRE(store.groups.size() == 2);
    CHECK(store.groups[0].group_id != store.groups[1].group_id);
}

TEST_CASE("Colliding groups with identical DOM context disambiguate deterministically", "[css][determinism]") {
    const std::string css = R"css(
        .sc-dup111 { display: flex; padding: 12px; border: 1px solid #ccc; }
        .sc-dup222 { display: flex; padding: 12px; border: 1px solid #ccc; }
    )css";
    const std::string html = R"html(
        <html><body>
            <main><div class="sc-dup111"><span>Alpha Beta Gamma Delta</span><a href="/1">Link One</a></div></main>
            <main><div class="sc-dup222"><b>100</b><em>200</em><p>Paragraph text here</p></div></main>
        </body></html>
    )html";

    CssAnalyzeConfig cfg;
    cfg.max_simhash_hamming = 0;
    const auto s1 = analyze_css_and_html({css}, {html}, nullptr, cfg);
    const auto s2 = analyze_css_and_html({css}, {html}, nullptr, cfg);
    REQUIRE(s1.groups.size() == 2);
    REQUIRE(s2.groups.size() == 2);
    CHECK(s1.groups[0].group_id != s1.groups[1].group_id);
    CHECK(s1.groups[0].group_id == s2.groups[0].group_id);
    CHECK(s1.groups[1].group_id == s2.groups[1].group_id);
}

#endif // EIDOS_HAS_CSS_SIGNATURES
