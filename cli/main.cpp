#include "eidos.h"
#ifdef EIDOS_HAS_CSS_SIGNATURES
#include "eidos_css.h"
#include "eidos_css.hpp"
#include <unordered_map>
#endif

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#ifndef EIDOS_VERSION
#define EIDOS_VERSION "0.1.0"
#endif

namespace {

struct ModelDeleter {
    void operator()(eidos_model_t *m) const noexcept { eidos_free_model(m); }
};
struct StringDeleter {
    void operator()(char *s) const noexcept { eidos_free_string(s); }
};
struct ContextDeleter {
    void operator()(eidos_context_t *c) const noexcept { eidos_context_free(c); }
};
using UniqueModel = std::unique_ptr<eidos_model_t, ModelDeleter>;
using UniqueCString = std::unique_ptr<char, StringDeleter>;
using UniqueContext = std::unique_ptr<eidos_context_t, ContextDeleter>;

#ifdef EIDOS_HAS_CSS_SIGNATURES
struct CssStoreDeleter {
    void operator()(eidos_css_store_t *s) const noexcept { eidos_css_store_free(s); }
};
using UniqueCssStore = std::unique_ptr<eidos_css_store_t, CssStoreDeleter>;
#endif

struct CliCssOptions {
    bool enabled = false;
    std::vector<std::string> css_files;
    std::string css_store_path;
    std::string base_dir;
    bool resolve_links = false;

    std::vector<std::string> css_bufs;
    std::vector<const char *> css_ptrs;
    std::vector<size_t> css_lens;
#ifdef EIDOS_HAS_CSS_SIGNATURES
    eidos_css_config_t css_cfg = eidos_css_default_config();
    UniqueCssStore store;
#endif
};

// Returns: 0 = not a css flag, 1 = consumed, -1 = error
int try_parse_css_flag(int &i, int argc, char **argv, CliCssOptions &opt) {
    const std::string_view arg = argv[i];
    if (arg == "--css-canonicalize") {
        opt.enabled = true;
        return 1;
    }
    if (arg == "--css-resolve-links") {
        opt.enabled = true;
        opt.resolve_links = true;
        return 1;
    }
    if (arg == "--css") {
        if (i + 1 >= argc) {
            std::cerr << "Error: missing argument for --css\n";
            return -1;
        }
        opt.enabled = true;
        opt.css_files.emplace_back(argv[++i]);
        return 1;
    }
    if (arg == "--css-store") {
        if (i + 1 >= argc) {
            std::cerr << "Error: missing argument for --css-store\n";
            return -1;
        }
        opt.enabled = true;
        opt.css_store_path = argv[++i];
        return 1;
    }
    if (arg == "--css-base-dir") {
        if (i + 1 >= argc) {
            std::cerr << "Error: missing argument for --css-base-dir\n";
            return -1;
        }
        opt.enabled = true;
        opt.base_dir = argv[++i];
        return 1;
    }
    return 0;
}

bool read_file_bytes(const std::string &path, std::string &out) {
    if (path == "-") {
        std::ostringstream ss;
        ss << std::cin.rdbuf();
        out = ss.str();
        return true;
    }
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        return false;
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    out = ss.str();
    return true;
}

#ifdef EIDOS_HAS_CSS_SIGNATURES
bool load_cli_css_options(CliCssOptions &opt) {
    opt.css_bufs.clear();
    opt.css_ptrs.clear();
    opt.css_lens.clear();
    opt.css_bufs.reserve(opt.css_files.size());
    for (const auto &p : opt.css_files) {
        std::string b;
        if (!read_file_bytes(p, b)) {
            std::cerr << "Error: cannot read CSS file '" << p << "'\n";
            return false;
        }
        opt.css_bufs.push_back(std::move(b));
    }
    for (const auto &b : opt.css_bufs) {
        opt.css_ptrs.push_back(b.data());
        opt.css_lens.push_back(b.size());
    }
    if (!opt.css_store_path.empty()) {
        std::string sjson;
        if (!read_file_bytes(opt.css_store_path, sjson)) {
            std::cerr << "Error: cannot read CSS store '" << opt.css_store_path << "'\n";
            return false;
        }
        opt.store.reset(eidos_css_import_json(sjson.data(), sjson.size()));
        if (!opt.store) {
            std::cerr << "Error: invalid CSS store JSON '" << opt.css_store_path << "'\n";
            return false;
        }
    }
    opt.css_cfg = eidos_css_default_config();
    opt.css_cfg.resolve_local_links = opt.resolve_links;
    opt.css_cfg.base_dir = opt.base_dir.empty() ? nullptr : opt.base_dir.c_str();
    return true;
}
#endif

bool write_file_bytes(const std::string &path, std::string_view content) {
    std::ofstream ofs(path, std::ios::binary);
    if (!ofs.is_open()) {
        return false;
    }
    ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
    return ofs.good();
}

void print_version() {
    std::cout << "eidos " << EIDOS_VERSION << "\n";
}

void print_usage() {
    std::cout
        << "eidos " << EIDOS_VERSION << " - Deterministic HTML Template Induction & Structured Extraction Engine\n\n"
        << "Usage:\n"
        << "  eidos <command> [options] [args]\n"
        << "  eidos [global-options]\n\n"
        << "Commands:\n"
        << "  fit           Induce a reusable extraction schema (rules.json) from HTML example(s)\n"
        << "  extract       Extract structured JSON records from an HTML document using a model\n"
        << "  bind          Rename slots and set required/optional flags on an existing model\n"
        << "  distill       Emit a token-minimized structural HTML or JSON digest of a page\n"
        << "  template      Emit a reduced Jinja2 or Mustache HTML template from a model\n"
        << "  export-xsel2  Export a runnable xsel2 DSL pipeline from a model\n"
#ifdef EIDOS_HAS_CSS_SIGNATURES
        << "  css           Analyze CSS property signatures, detect random/minified classes, and group by HTML use\n"
#endif
        << "  help          Show general help or detailed help for a specific command\n\n"
        << "Global Options:\n"
        << "  -h, --help     Show this help message and exit\n"
        << "  -V, --version  Print version information and exit\n\n"
        << "Examples:\n"
        << "  eidos fit page1.html page2.html -o rules.json\n"
        << "  eidos extract --model rules.json page_new.html\n"
        << "  curl -s https://example.com/list | eidos extract -m rules.json -\n"
        << "  eidos template --model rules.json --dialect jinja2\n"
        << "  eidos export-xsel2 --model rules.json\n\n"
        << "Run 'eidos help <command>' or 'eidos <command> --help' for command options, defaults, and exit codes.\n";
}

void print_help_fit() {
    std::cout
        << "Usage:\n"
        << "  eidos fit <html1> [html2 ...] [options]\n\n"
        << "Description:\n"
        << "  Induces a deterministic extraction schema from one or more HTML documents.\n"
        << "  When a single document contains repeating items (e.g. product cards, table rows,\n"
        << "  search results), eidos discovers the repeating container and aligns its records.\n"
        << "  When multiple detail pages are provided without repeating records, eidos aligns\n"
        << "  the documents at the root level to extract page-level fields.\n\n"
        << "Arguments:\n"
        << "  <html1> [html2 ...]        One or more input HTML file paths (use '-' to read from stdin)\n\n"
        << "Options:\n"
        << "  -o, --output <rules.json>  Write induced model JSON to file (default: stdout)\n"
        << "  --seed <str>               Wanted seed string to guide container/slot discovery\n"
        << "                             (repeatable; AutoScraper-style example text)\n"
        << "  --labeled-seed <k=v>       Labeled seed (slot_name=example_value) to guide discovery\n"
        << "                             and bind semantic slot names (repeatable)\n"
        << "  --similarity <float>       Minimum structural similarity threshold in [0.0, 1.0]\n"
        << "                             (default: 0.65)\n"
        << "  --simhash-hamming <n>      Maximum SimHash Hamming distance in bits for clustering\n"
        << "                             (default: 12)\n"
        << "  --min-entropy <float>      Minimum normalized Shannon entropy to keep a dynamic slot\n"
        << "                             in [0.0, 1.0]; drops static boilerplate (default: 0.05)\n"
        << "  --keep-hashed-classes      Retain CSS-in-JS / utility hash classes during fingerprinting\n"
        << "                             and rule compilation (default: filtered out)\n"
        << "  --mode <mode>              Induction mode: auto|list|page|hybrid (default: auto)\n"
        << "  --top-k <n>                Emit up to N repeating regions in the model (default: 1)\n"
        << "  --all-regions              Emit all high-confidence repeating regions (top-k = 16)\n"
        << "  --iterative-full-page      Gated iterative region + <head>/<meta> full-page induction\n"
        << "  --keep-all-attrs           Retain analytics/plumbing attributes as slots\n"
        << "  -h, --help                 Show this help message and exit\n\n"
        << "Exit Codes:\n"
        << "  0  Schema induced and serialized successfully\n"
        << "  1  Invalid arguments, unreadable input, or schema induction failure\n\n"
        << "Examples:\n"
        << "  eidos fit train.html -o rules.json\n"
        << "  eidos fit detail1.html detail2.html --seed \"In Stock\" --min-entropy 0.0 -o detail.json\n"
        << "  eidos fit cards.html --similarity 0.70 --simhash-hamming 8 -o cards.json\n";
}

void print_help_extract() {
    std::cout
        << "Usage:\n"
        << "  eidos extract --model <rules.json> [--diagnostics] [--strict] <html_file|->\n\n"
        << "Description:\n"
        << "  Applies a previously induced model (rules.json) to an HTML document and\n"
        << "  prints extracted records to stdout as JSON: {\"records\": [...]}.\n\n"
        << "Arguments:\n"
        << "  <html_file|->              Input HTML file path, or '-' to read HTML from stdin\n\n"
        << "Options:\n"
        << "  -m, --model <rules.json>   Path to the induced rules JSON file (required)\n"
        << "  --diagnostics              Include drift/health telemetry and enforce Exam Gates\n"
        << "  --strict                   Enforce Exam Gates (exit 2 on failure) with normal output\n"
        << "  -h, --help                 Show this help message and exit\n\n"
        << "Exit Codes:\n"
        << "  0  Extraction succeeded (and Exam Gates passed when --diagnostics/--strict is set)\n"
        << "  1  Invalid arguments, unreadable model/HTML, or extraction failure\n"
        << "  2  Exam Gate failure (drift, missing container, or required slot / type violation)\n\n"
        << "Examples:\n"
        << "  eidos extract --model rules.json test.html\n"
        << "  eidos extract --model rules.json --diagnostics test.html\n"
        << "  cat test.html | eidos extract -m rules.json -\n";
}

void print_help_distill() {
    std::cout
        << "Usage:\n"
        << "  eidos distill <html_file|-> [options]\n\n"
        << "Description:\n"
        << "  Produces a token-minimized structural HTML or JSON digest of an HTML document.\n\n"
        << "Arguments:\n"
        << "  <html_file|->              Input HTML file path, or '-' to read HTML from stdin\n\n"
        << "Options:\n"
        << "  --format <html|json>       Output format (default: html)\n"
        << "  --top-k <n>                Maximum candidate containers to keep (default: 3)\n"
        << "  --max-instances <n>        Sample instances per repeating container (default: 2)\n"
        << "  --max-text <n>             Max characters per text node (default: 120)\n"
        << "  --max-bytes <n>            Maximum output size in bytes (default: 16384)\n"
        << "  --keep-hashed-classes      Retain CSS-in-JS / utility hash classes (default: filtered out)\n"
        << "  -h, --help                 Show this help message and exit\n\n"
        << "Exit Codes:\n"
        << "  0  Distilled digest emitted to stdout\n"
        << "  1  Invalid arguments, unreadable HTML, or distillation failure\n\n"
        << "Examples:\n"
        << "  eidos distill page.html\n"
        << "  eidos distill page.html --format json --top-k 5\n"
        << "  cat page.html | eidos distill - --max-bytes 8192\n";
}

void print_help_bind() {
    std::cout
        << "Usage:\n"
        << "  eidos bind --model <rules.json> --map <file|json> [-o <out.json>]\n\n"
        << "Description:\n"
        << "  Applies semantic slot renames and required/optional flags to a rules.json model.\n\n"
        << "Options:\n"
        << "  -m, --model <rules.json>   Input rules JSON file (required)\n"
        << "  --map <file|json>          Mapping JSON string or path to JSON file (required)\n"
        << "  -o, --output <out.json>    Write updated rules JSON to file (default: stdout)\n"
        << "  -h, --help                 Show this help message and exit\n\n"
        << "Exit Codes:\n"
        << "  0  Bound model serialized successfully\n"
        << "  1  Invalid arguments, unreadable model/mapping, or invalid mapping JSON\n\n"
        << "Examples:\n"
        << "  eidos bind --model rules.json --map '{\"rename\":{\"col_0\":\"title\"},\"required\":[\"title\"]}' -o bound.json\n"
        << "  eidos bind -m rules.json --map mapping.json -o bound.json\n";
}

void print_help_template() {
    std::cout
        << "Usage:\n"
        << "  eidos template --model <rules.json> [--dialect jinja2|mustache]\n\n"
        << "Description:\n"
        << "  Emits a reduced HTML template representing the induced schema, with static\n"
        << "  boilerplate collapsed and dynamic slots bound to template variables.\n\n"
        << "Options:\n"
        << "  -m, --model <rules.json>   Path to the induced rules JSON file (required)\n"
        << "  --dialect <name>           Template syntax: 'jinja2' or 'mustache' (default: jinja2)\n"
        << "  -h, --help                 Show this help message and exit\n\n"
        << "Exit Codes:\n"
        << "  0  Template emitted to stdout\n"
        << "  1  Invalid arguments, unreadable model, or template emission failure\n\n"
        << "Examples:\n"
        << "  eidos template --model rules.json\n"
        << "  eidos template -m rules.json --dialect mustache > template.mustache\n";
}

void print_help_export_xsel2() {
    std::cout
        << "Usage:\n"
        << "  eidos export-xsel2 --model <rules.json>\n\n"
        << "Description:\n"
        << "  Exports the induced model as a runnable xsel2 DSL pipeline to stdout.\n\n"
        << "Options:\n"
        << "  -m, --model <rules.json>   Path to the induced rules JSON file (required)\n"
        << "  -h, --help                 Show this help message and exit\n\n"
        << "Exit Codes:\n"
        << "  0  xsel2 pipeline exported to stdout\n"
        << "  1  Invalid arguments, unreadable model, or export failure\n\n"
        << "Example:\n"
        << "  eidos export-xsel2 --model rules.json > scraper.xsel2\n";
}

int cmd_help(int argc, char **argv) {
    if (argc < 3) {
        print_usage();
        return 0;
    }
    const std::string_view topic = argv[2];
    if (topic == "fit") {
        print_help_fit();
        return 0;
    }
    if (topic == "extract") {
        print_help_extract();
        return 0;
    }
    if (topic == "bind") {
        print_help_bind();
        return 0;
    }
    if (topic == "distill") {
        print_help_distill();
        return 0;
    }
    if (topic == "template") {
        print_help_template();
        return 0;
    }
    if (topic == "export-xsel2") {
        print_help_export_xsel2();
        return 0;
    }
#ifdef EIDOS_HAS_CSS_SIGNATURES
    if (topic == "css") {
        std::cout
            << "Usage:\n"
            << "  eidos css analyze [options] [html1 ...]\n"
            << "  eidos css match --signatures <sigs.json> [options] [html1 ...]\n\n"
            << "Description:\n"
            << "  Parses external .css files, embedded <style> blocks, and inline style=\"...\" attributes\n"
            << "  via Lexbor, detects random/minified classes by property signature, groups them by HTML\n"
            << "  usage similarity, and exports/imports signature JSON.\n\n"
            << "Options:\n"
            << "  --css <file>               External CSS file (repeatable)\n"
            << "  --base-dir <dir>           Base directory for local relative <link rel=\"stylesheet\">\n"
            << "  --resolve-links            Resolve local relative <link rel=\"stylesheet\"> under --base-dir\n"
            << "  --import, --signatures <f> Import reference signatures JSON\n"
            << "  --export, -o <file>        Export analyzed signatures JSON to <file>\n"
            << "  --min-jaccard <float>      Minimum property Jaccard similarity (default: 0.75)\n"
            << "  --max-hamming <n>          Maximum HTML SimHash Hamming distance (default: 14)\n"
            << "  --no-inline                Ignore inline style=\"...\" attributes\n"
            << "  --no-minified              Disable minified short-class detection\n"
            << "  --format <json|text>       Output format (default: json)\n"
            << "  -h, --help                 Show this help message and exit\n";
        return 0;
    }
#endif
    if (topic == "-h" || topic == "--help" || topic == "help") {
        print_usage();
        return 0;
    }
    std::cerr << "Error: unknown help topic '" << topic << "'\n\n";
    print_usage();
    return 1;
}

UniqueModel load_model_from_file(const std::string &model_path) {
    std::string rules;
    if (!read_file_bytes(model_path, rules)) {
        std::cerr << "Error: cannot read model file '" << model_path << "'\n";
        return nullptr;
    }
    UniqueModel model(eidos_load_rules_json(rules.data(), rules.size()));
    if (!model) {
        std::cerr << "Error: invalid rules JSON in '" << model_path << "'\n";
        return nullptr;
    }
    return model;
}

UniqueContext load_context_file(const std::string &ctx_path) {
    std::string json_buf;
    if (!read_file_bytes(ctx_path, json_buf)) {
        std::cerr << "Error: cannot read context file '" << ctx_path << "'\n";
        return nullptr;
    }
    UniqueContext ctx(eidos_context_create());
    if (!ctx || !eidos_context_load_json(ctx.get(), json_buf.data(), json_buf.size(), true)) {
        std::cerr << "Error: invalid context JSON in '" << ctx_path << "'\n";
        return nullptr;
    }
    return ctx;
}

int cmd_fit(int argc, char **argv) {
    eidos_config_t cfg = eidos_default_config();
    std::string out_path;
    std::string context_path;
    UniqueContext ctx;
    CliCssOptions css_opt;
    std::vector<std::string> html_files;
    std::vector<std::string> seed_storage;
    std::map<std::string, std::vector<std::string>> labeled_seed_map;

    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "-o" || arg == "--output") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for " << arg << "\n";
                return 1;
            }
            out_path = argv[++i];
        } else if (arg == "--seed") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for --seed\n";
                return 1;
            }
            seed_storage.emplace_back(argv[++i]);
        } else if (arg == "--labeled-seed") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for --labeled-seed\n";
                return 1;
            }
            const std::string_view kv = argv[++i];
            const size_t eq = kv.find('=');
            if (eq == std::string_view::npos || eq == 0 || eq + 1 >= kv.size()) {
                std::cerr << "Error: --labeled-seed must be formatted as slot_name=value\n";
                return 1;
            }
            labeled_seed_map[std::string(kv.substr(0, eq))].emplace_back(kv.substr(eq + 1));
        } else if (arg == "--similarity") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for --similarity\n";
                return 1;
            }
            cfg.similarity_threshold = std::strtof(argv[++i], nullptr);
        } else if (arg == "--simhash-hamming") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for --simhash-hamming\n";
                return 1;
            }
            cfg.simhash_max_hamming = static_cast<uint8_t>(std::strtoul(argv[++i], nullptr, 10));
        } else if (arg == "--min-entropy") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for --min-entropy\n";
                return 1;
            }
            cfg.min_slot_entropy = std::strtof(argv[++i], nullptr);
        } else if (arg == "--keep-hashed-classes") {
            cfg.ignore_hashed_classes = false;
        } else if (arg == "--mode") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for --mode\n";
                return 1;
            }
            const std::string_view m = argv[++i];
            if (m == "auto") cfg.fit_mode = EIDOS_FIT_MODE_AUTO;
            else if (m == "list") cfg.fit_mode = EIDOS_FIT_MODE_LIST;
            else if (m == "page") cfg.fit_mode = EIDOS_FIT_MODE_PAGE;
            else if (m == "hybrid") cfg.fit_mode = EIDOS_FIT_MODE_HYBRID;
            else {
                std::cerr << "Error: invalid --mode '" << m << "' (expected auto|list|page|hybrid)\n";
                return 1;
            }
        } else if (arg == "--top-k") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for --top-k\n";
                return 1;
            }
            cfg.top_k_regions = static_cast<uint32_t>(std::strtoul(argv[++i], nullptr, 10));
            if (cfg.top_k_regions == 0) cfg.top_k_regions = 1;
        } else if (arg == "--all-regions") {
            cfg.top_k_regions = 16;
        } else if (arg == "--iterative-full-page" || arg == "--full-page-refine") {
            cfg.enable_iterative_full_page = true;
        } else if (arg == "--keep-all-attrs") {
            cfg.keep_all_attrs = true;
        } else if (arg == "--context") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for --context\n";
                return 1;
            }
            context_path = argv[++i];
        } else if (int css_rc = try_parse_css_flag(i, argc, argv, css_opt); css_rc != 0) {
            if (css_rc < 0) return 1;
        } else if (arg == "-h" || arg == "--help") {
            print_help_fit();
            return 0;
        } else if (arg.starts_with("-")) {
            std::cerr << "Error: unknown option '" << arg << "'\n";
            return 1;
        } else {
            html_files.emplace_back(arg);
        }
    }

    if (html_files.empty()) {
        std::cerr << "Error: at least one HTML input file is required for 'fit'\n";
        return 1;
    }

    std::vector<std::string> contents;
    contents.reserve(html_files.size());
    for (const auto &path : html_files) {
        std::string buf;
        if (!read_file_bytes(path, buf)) {
            std::cerr << "Error: cannot read HTML file '" << path << "'\n";
            return 1;
        }
        contents.push_back(std::move(buf));
    }

    std::vector<const char *> ptrs;
    std::vector<size_t> lens;
    ptrs.reserve(contents.size());
    lens.reserve(contents.size());
    for (const auto &s : contents) {
        ptrs.push_back(s.data());
        lens.push_back(s.size());
    }

    std::vector<const char *> seed_ptrs;
    seed_ptrs.reserve(seed_storage.size());
    for (const auto &s : seed_storage) {
        seed_ptrs.push_back(s.c_str());
    }
    cfg.wanted_seeds = seed_ptrs.empty() ? nullptr : seed_ptrs.data();
    cfg.wanted_seeds_count = seed_ptrs.size();

    std::vector<std::vector<const char *>> labeled_val_ptrs;
    std::vector<eidos_labeled_seed_t> labeled_structs;
    labeled_val_ptrs.reserve(labeled_seed_map.size());
    labeled_structs.reserve(labeled_seed_map.size());
    for (const auto &[sname, vals] : labeled_seed_map) {
        std::vector<const char *> vptrs;
        vptrs.reserve(vals.size());
        for (const auto &v : vals) {
            vptrs.push_back(v.c_str());
        }
        labeled_val_ptrs.push_back(std::move(vptrs));
        eidos_labeled_seed_t ls{};
        ls.slot_name = sname.c_str();
        ls.values = labeled_val_ptrs.back().data();
        ls.values_count = labeled_val_ptrs.back().size();
        labeled_structs.push_back(ls);
    }
    cfg.labeled_seeds = labeled_structs.empty() ? nullptr : labeled_structs.data();
    cfg.labeled_seeds_count = labeled_structs.size();

    if (!context_path.empty()) {
        ctx = load_context_file(context_path);
        if (!ctx) return 1;
        cfg.context = ctx.get();
    }

    if (css_opt.enabled) {
#ifndef EIDOS_HAS_CSS_SIGNATURES
        std::cerr << "Error: CSS canonicalization requires Lexbor backend\n";
        return 1;
#else
        if (!load_cli_css_options(css_opt)) return 1;
        cfg.enable_css_canonicalization = true;
        cfg.css_buffers = css_opt.css_ptrs.empty() ? nullptr : css_opt.css_ptrs.data();
        cfg.css_lens = css_opt.css_lens.empty() ? nullptr : css_opt.css_lens.data();
        cfg.css_buffers_count = css_opt.css_ptrs.size();
        cfg.css_store = css_opt.store.get();
        cfg.css_config = &css_opt.css_cfg;
#endif
    }

    UniqueModel model(eidos_fit_html(ptrs.data(), lens.data(), ptrs.size(), &cfg));
    if (!model) {
        std::cerr << "Error: failed to induce schema from provided HTML document(s)\n";
        return 1;
    }

    UniqueCString rules(eidos_save_rules_json(model.get()));
    if (!rules) {
        std::cerr << "Error: failed to serialize induced model\n";
        return 1;
    }

    if (out_path.empty()) {
        std::cout << rules.get() << "\n";
    } else if (!write_file_bytes(out_path, rules.get())) {
        std::cerr << "Error: failed to write rules to '" << out_path << "'\n";
        return 1;
    }
    return 0;
}

int cmd_extract(int argc, char **argv) {
    std::string model_path;
    std::string html_path;
    bool diagnostics = false;
    bool strict = false;
    bool normalize_values = false;
    std::string base_url;
    CliCssOptions css_opt;

    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--model" || arg == "-m") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for " << arg << "\n";
                return 1;
            }
            model_path = argv[++i];
        } else if (arg == "--diagnostics") {
            diagnostics = true;
        } else if (arg == "--strict") {
            strict = true;
        } else if (arg == "--normalize") {
            normalize_values = true;
        } else if (arg == "--base-url") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for " << arg << "\n";
                return 1;
            }
            base_url = argv[++i];
        } else if (int css_rc = try_parse_css_flag(i, argc, argv, css_opt); css_rc != 0) {
            if (css_rc < 0) return 1;
        } else if (arg == "-h" || arg == "--help") {
            print_help_extract();
            return 0;
        } else if (arg.starts_with("-") && arg != "-") {
            std::cerr << "Error: unknown option '" << arg << "'\n";
            return 1;
        } else {
            html_path = std::string(arg);
        }
    }

    if (model_path.empty() || html_path.empty()) {
        std::cerr << "Error: 'extract' requires --model <rules.json> and <html_file|->\n";
        return 1;
    }

    UniqueModel model = load_model_from_file(model_path);
    if (!model) {
        return 1;
    }

    std::string html;
    if (!read_file_bytes(html_path, html)) {
        std::cerr << "Error: cannot read HTML file '" << html_path << "'\n";
        return 1;
    }

    eidos_extract_options_t ext_opts = eidos_default_extract_options();
    ext_opts.normalize_values = normalize_values;
    ext_opts.base_url = base_url.empty() ? nullptr : base_url.c_str();
    if (css_opt.enabled) {
#ifndef EIDOS_HAS_CSS_SIGNATURES
        std::cerr << "Error: CSS canonicalization requires Lexbor backend\n";
        return 1;
#else
        if (!load_cli_css_options(css_opt)) return 1;
        ext_opts.css_buffers = css_opt.css_ptrs.empty() ? nullptr : css_opt.css_ptrs.data();
        ext_opts.css_lens = css_opt.css_lens.empty() ? nullptr : css_opt.css_lens.data();
        ext_opts.css_buffers_count = css_opt.css_ptrs.size();
        ext_opts.css_store = css_opt.store.get();
        ext_opts.css_config = &css_opt.css_cfg;
#endif
    }

    if (diagnostics || strict) {
        UniqueCString diag_out(eidos_extract_html_with_diag_options(
            model.get(), html.data(), html.size(), &ext_opts));
        if (!diag_out) {
            std::cerr << "Error: extraction failed\n";
            return 1;
        }
        const std::string_view diag_sv(diag_out.get());
        const bool unhealthy = diag_sv.find("\"diagnostics\":{\"healthy\":false") != std::string_view::npos;
        if (diagnostics) {
            std::cout << diag_sv << "\n";
        } else {
            UniqueCString rec_out(eidos_extract_html_with_options(
                model.get(), html.data(), html.size(), &ext_opts));
            if (!rec_out) {
                std::cerr << "Error: extraction failed\n";
                return 1;
            }
            std::cout << rec_out.get() << "\n";
        }
        return unhealthy ? 2 : 0;
    }

    UniqueCString json_out(eidos_extract_html_with_options(
        model.get(), html.data(), html.size(), &ext_opts));
    if (!json_out) {
        std::cerr << "Error: extraction failed\n";
        return 1;
    }
    std::cout << json_out.get() << "\n";
    return 0;
}

int cmd_distill(int argc, char **argv) {
    eidos_distill_config_t cfg = eidos_default_distill_config();
    std::string html_path;
    std::string context_path;
    UniqueContext ctx;
    CliCssOptions css_opt;

    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--format") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for --format\n";
                return 1;
            }
            const std::string_view fmt = argv[++i];
            if (fmt == "html") {
                cfg.format = EIDOS_DISTILL_HTML;
            } else if (fmt == "json") {
                cfg.format = EIDOS_DISTILL_JSON;
            } else if (fmt == "overlay-html") {
                cfg.format = EIDOS_DISTILL_OVERLAY_HTML;
            } else {
                std::cerr << "Error: unknown format '" << fmt << "' (expected html, json, or overlay-html)\n";
                return 1;
            }
        } else if (arg == "--top-k") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for --top-k\n";
                return 1;
            }
            cfg.top_k_containers = static_cast<uint32_t>(std::strtoul(argv[++i], nullptr, 10));
        } else if (arg == "--max-instances") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for --max-instances\n";
                return 1;
            }
            cfg.max_instances_per_container = static_cast<uint32_t>(std::strtoul(argv[++i], nullptr, 10));
        } else if (arg == "--max-text") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for --max-text\n";
                return 1;
            }
            cfg.max_text_chars = static_cast<uint32_t>(std::strtoul(argv[++i], nullptr, 10));
        } else if (arg == "--max-bytes") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for --max-bytes\n";
                return 1;
            }
            cfg.max_output_bytes = static_cast<size_t>(std::strtoull(argv[++i], nullptr, 10));
        } else if (arg == "--keep-hashed-classes") {
            cfg.ignore_hashed_classes = false;
        } else if (arg == "--context") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for --context\n";
                return 1;
            }
            context_path = argv[++i];
        } else if (int css_rc = try_parse_css_flag(i, argc, argv, css_opt); css_rc != 0) {
            if (css_rc < 0) return 1;
        } else if (arg == "-h" || arg == "--help") {
            print_help_distill();
            return 0;
        } else if (arg.starts_with("-") && arg != "-") {
            std::cerr << "Error: unknown option '" << arg << "'\n";
            return 1;
        } else {
            html_path = std::string(arg);
        }
    }

    if (html_path.empty()) {
        std::cerr << "Error: 'distill' requires <html_file|->\n";
        return 1;
    }

    std::string html;
    if (!read_file_bytes(html_path, html)) {
        std::cerr << "Error: cannot read HTML file '" << html_path << "'\n";
        return 1;
    }

    if (!context_path.empty()) {
        ctx = load_context_file(context_path);
        if (!ctx) return 1;
        cfg.context = ctx.get();
    }

    if (css_opt.enabled) {
#ifndef EIDOS_HAS_CSS_SIGNATURES
        std::cerr << "Error: CSS canonicalization requires Lexbor backend\n";
        return 1;
#else
        if (!load_cli_css_options(css_opt)) return 1;
        cfg.enable_css_canonicalization = true;
        cfg.css_buffers = css_opt.css_ptrs.empty() ? nullptr : css_opt.css_ptrs.data();
        cfg.css_lens = css_opt.css_lens.empty() ? nullptr : css_opt.css_lens.data();
        cfg.css_buffers_count = css_opt.css_ptrs.size();
        cfg.css_store = css_opt.store.get();
        cfg.css_config = &css_opt.css_cfg;
#endif
    }

    UniqueCString out(eidos_distill_html(html.data(), html.size(), &cfg));
    if (!out) {
        std::cerr << "Error: distillation failed\n";
        return 1;
    }
    std::cout << out.get() << "\n";
    return 0;
}

int cmd_bind(int argc, char **argv) {
    std::string model_path;
    std::string map_arg;
    std::string out_path;

    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--model" || arg == "-m") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for " << arg << "\n";
                return 1;
            }
            model_path = argv[++i];
        } else if (arg == "--map") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for --map\n";
                return 1;
            }
            map_arg = argv[++i];
        } else if (arg == "--output" || arg == "-o") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for " << arg << "\n";
                return 1;
            }
            out_path = argv[++i];
        } else if (arg == "-h" || arg == "--help") {
            print_help_bind();
            return 0;
        } else {
            std::cerr << "Error: unknown option '" << arg << "'\n";
            return 1;
        }
    }

    if (model_path.empty() || map_arg.empty()) {
        std::cerr << "Error: 'bind' requires --model <rules.json> and --map <file|json>\n";
        return 1;
    }

    UniqueModel model = load_model_from_file(model_path);
    if (!model) {
        return 1;
    }

    std::string map_json;
    if (!map_arg.empty() && map_arg.front() == '{') {
        map_json = map_arg;
    } else if (!read_file_bytes(map_arg, map_json)) {
        std::cerr << "Error: cannot read mapping file '" << map_arg << "'\n";
        return 1;
    }

    UniqueModel bound(eidos_bind_slots(model.get(), map_json.data(), map_json.size()));
    if (!bound) {
        std::cerr << "Error: invalid slot binding mapping\n";
        return 1;
    }

    UniqueCString rules(eidos_save_rules_json(bound.get()));
    if (!rules) {
        std::cerr << "Error: failed to serialize bound model\n";
        return 1;
    }
    if (out_path.empty()) {
        std::cout << rules.get() << "\n";
    } else if (!write_file_bytes(out_path, rules.get())) {
        std::cerr << "Error: failed to write rules to '" << out_path << "'\n";
        return 1;
    }
    return 0;
}

int cmd_template(int argc, char **argv) {
    std::string model_path;
    eidos_template_dialect_t dialect = EIDOS_TEMPLATE_JINJA2;

    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--model" || arg == "-m") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for " << arg << "\n";
                return 1;
            }
            model_path = argv[++i];
        } else if (arg == "--dialect") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for --dialect\n";
                return 1;
            }
            const std::string_view d = argv[++i];
            if (d == "jinja2") {
                dialect = EIDOS_TEMPLATE_JINJA2;
            } else if (d == "mustache") {
                dialect = EIDOS_TEMPLATE_MUSTACHE;
            } else {
                std::cerr << "Error: unknown dialect '" << d << "' (expected jinja2 or mustache)\n";
                return 1;
            }
        } else if (arg == "-h" || arg == "--help") {
            print_help_template();
            return 0;
        } else {
            std::cerr << "Error: unknown option '" << arg << "'\n";
            return 1;
        }
    }

    if (model_path.empty()) {
        std::cerr << "Error: 'template' requires --model <rules.json>\n";
        return 1;
    }

    UniqueModel model = load_model_from_file(model_path);
    if (!model) {
        return 1;
    }

    UniqueCString tmpl(eidos_emit_template(model.get(), dialect));
    if (!tmpl) {
        std::cerr << "Error: failed to emit template\n";
        return 1;
    }
    std::cout << tmpl.get();
    return 0;
}

int cmd_export_xsel2(int argc, char **argv) {
    std::string model_path;

    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--model" || arg == "-m") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for " << arg << "\n";
                return 1;
            }
            model_path = argv[++i];
        } else if (arg == "-h" || arg == "--help") {
            print_help_export_xsel2();
            return 0;
        } else {
            std::cerr << "Error: unknown option '" << arg << "'\n";
            return 1;
        }
    }

    if (model_path.empty()) {
        std::cerr << "Error: 'export-xsel2' requires --model <rules.json>\n";
        return 1;
    }

    UniqueModel model = load_model_from_file(model_path);
    if (!model) {
        return 1;
    }

    UniqueCString dsl(eidos_export_xsel2_spec(model.get()));
    if (!dsl) {
        std::cerr << "Error: failed to export xsel2 spec\n";
        return 1;
    }
    std::cout << dsl.get();
    return 0;
}

int cmd_export_schema(int argc, char **argv) {
    std::string model_path;
    eidos_schema_format_t fmt = EIDOS_SCHEMA_JSON_SCHEMA;

    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if ((arg == "--model" || arg == "-m") && i + 1 < argc) {
            model_path = argv[++i];
        } else if (arg == "--format" && i + 1 < argc) {
            const std::string_view f = argv[++i];
            if (f == "json-schema") {
                fmt = EIDOS_SCHEMA_JSON_SCHEMA;
            } else if (f == "pydantic") {
                fmt = EIDOS_SCHEMA_PYDANTIC;
            } else if (f == "typescript" || f == "ts") {
                fmt = EIDOS_SCHEMA_TYPESCRIPT;
            } else {
                std::cerr << "Error: unknown schema format '" << f
                          << "' (expected json-schema, pydantic, or typescript)\n";
                return 1;
            }
        } else if (arg == "-h" || arg == "--help") {
            std::cout << "Usage: eidos export-schema --model <rules.json> [--format json-schema|pydantic|typescript]\n";
            return 0;
        } else if (arg.starts_with("-")) {
            std::cerr << "Error: unknown option '" << arg << "'\n";
            return 1;
        }
    }

    if (model_path.empty()) {
        std::cerr << "Error: 'export-schema' requires --model <rules.json>\n";
        return 1;
    }

    UniqueModel model = load_model_from_file(model_path);
    if (!model) {
        return 1;
    }

    UniqueCString schema(eidos_export_schema(model.get(), fmt));
    if (!schema) {
        std::cerr << "Error: schema export failed or is disabled at compile time\n";
        return 1;
    }
    std::cout << schema.get() << "\n";
    return 0;
}

int cmd_inspect(int argc, char **argv) {
    std::string model_path;
    std::string html_path;

    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if ((arg == "--model" || arg == "-m") && i + 1 < argc) {
            model_path = argv[++i];
        } else if (arg == "-h" || arg == "--help") {
            std::cout << "Usage: eidos inspect --model <rules.json> <html_file|->\n";
            return 0;
        } else if (arg.starts_with("-") && arg != "-") {
            std::cerr << "Error: unknown option '" << arg << "'\n";
            return 1;
        } else {
            html_path = std::string(arg);
        }
    }

    if (model_path.empty() || html_path.empty()) {
        std::cerr << "Error: 'inspect' requires --model <rules.json> and <html_file|->\n";
        return 1;
    }

    UniqueModel model = load_model_from_file(model_path);
    if (!model) return 1;

    std::string html;
    if (!read_file_bytes(html_path, html)) {
        std::cerr << "Error: cannot read HTML file '" << html_path << "'\n";
        return 1;
    }

    UniqueCString overlay(eidos_inspect_html(model.get(), html.data(), html.size(), nullptr));
    if (!overlay) {
        std::cerr << "Error: inspect failed or is disabled at compile time\n";
        return 1;
    }
    std::cout << overlay.get() << "\n";
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 2) {
        print_usage();
        return 1;
    }
    const std::string_view subcmd = argv[1];
    if (subcmd == "-h" || subcmd == "--help") {
        print_usage();
        return 0;
    }
    if (subcmd == "-V" || subcmd == "--version") {
        print_version();
        return 0;
    }
    if (subcmd == "help") {
        return cmd_help(argc, argv);
    }
    if (subcmd == "fit") {
        return cmd_fit(argc, argv);
    }
    if (subcmd == "extract") {
        return cmd_extract(argc, argv);
    }
    if (subcmd == "bind") {
        return cmd_bind(argc, argv);
    }
    if (subcmd == "distill") {
        return cmd_distill(argc, argv);
    }
    if (subcmd == "template") {
        return cmd_template(argc, argv);
    }
    if (subcmd == "export-xsel2") {
        return cmd_export_xsel2(argc, argv);
    }
    if (subcmd == "export-schema") {
        return cmd_export_schema(argc, argv);
    }
    if (subcmd == "inspect") {
        return cmd_inspect(argc, argv);
    }
#ifdef EIDOS_HAS_CSS_SIGNATURES
    if (subcmd == "css") {
        if (argc >= 3 && (std::string_view(argv[2]) == "-h" || std::string_view(argv[2]) == "--help")) {
            char help_topic[] = "css";
            char *hargv[] = {argv[0], argv[1], help_topic};
            return cmd_help(3, hargv);
        }
        if (argc < 3) {
            std::cerr << "Error: 'eidos css' requires a sub-action: 'analyze' or 'match'\n";
            return 1;
        }
        const std::string_view action = argv[2];
        if (action != "analyze" && action != "match") {
            std::cerr << "Error: unknown 'eidos css' action '" << action << "' (expected 'analyze' or 'match')\n";
            return 1;
        }
        std::vector<std::string> css_files;
        std::vector<std::string> html_files;
        std::string import_path;
        std::string export_path;
        std::string format = "json";
        eidos::css::CssAnalyzeConfig css_cfg;

        for (int i = 3; i < argc; ++i) {
            const std::string_view arg = argv[i];
            if (arg == "--css" && i + 1 < argc) {
                css_files.emplace_back(argv[++i]);
            } else if (arg == "--base-dir" && i + 1 < argc) {
                css_cfg.base_dir = argv[++i];
            } else if (arg == "--resolve-links") {
                css_cfg.resolve_local_links = true;
            } else if ((arg == "--import" || arg == "--signatures") && i + 1 < argc) {
                import_path = argv[++i];
            } else if ((arg == "--export" || arg == "-o") && i + 1 < argc) {
                export_path = argv[++i];
            } else if (arg == "--min-jaccard" && i + 1 < argc) {
                css_cfg.min_prop_jaccard = std::strtof(argv[++i], nullptr);
            } else if (arg == "--max-hamming" && i + 1 < argc) {
                css_cfg.max_simhash_hamming = static_cast<uint8_t>(std::strtoul(argv[++i], nullptr, 10));
            } else if (arg == "--no-inline") {
                css_cfg.include_inline_styles = false;
            } else if (arg == "--no-minified") {
                css_cfg.detect_minified = false;
            } else if (arg == "--format" && i + 1 < argc) {
                format = argv[++i];
            } else if (arg == "-h" || arg == "--help") {
                char help_topic[] = "css";
                char *hargv[] = {argv[0], argv[1], help_topic};
                return cmd_help(3, hargv);
            } else if (arg.starts_with("-") && arg != "-") {
                std::cerr << "Error: unknown option '" << arg << "'\n";
                return 1;
            } else {
                html_files.emplace_back(arg);
            }
        }

        std::vector<std::string> css_bufs;
        for (const auto &p : css_files) {
            std::string b;
            if (!read_file_bytes(p, b)) {
                std::cerr << "Error: cannot read CSS file '" << p << "'\n";
                return 1;
            }
            css_bufs.push_back(std::move(b));
        }
        std::vector<std::string> html_bufs;
        for (const auto &p : html_files) {
            std::string b;
            if (!read_file_bytes(p, b)) {
                std::cerr << "Error: cannot read HTML file '" << p << "'\n";
                return 1;
            }
            html_bufs.push_back(std::move(b));
        }

        eidos::css::CssSignatureStore ref_store;
        const eidos::css::CssSignatureStore *ref_ptr = nullptr;
        if (!import_path.empty()) {
            std::string sig_json;
            if (!read_file_bytes(import_path, sig_json)) {
                std::cerr << "Error: cannot read signatures file '" << import_path << "'\n";
                return 1;
            }
            std::string err;
            if (!eidos::css::import_signatures_json(sig_json, ref_store, &err)) {
                std::cerr << "Error: invalid signatures JSON: " << err << "\n";
                return 1;
            }
            ref_ptr = &ref_store;
        }

        std::vector<std::string_view> css_views;
        css_views.reserve(css_bufs.size());
        for (const auto &s : css_bufs) css_views.emplace_back(s);
        std::vector<std::string_view> html_views;
        html_views.reserve(html_bufs.size());
        for (const auto &s : html_bufs) html_views.emplace_back(s);

        if (action == "match") {
            if (ref_ptr == nullptr) {
                std::cerr << "Error: 'eidos css match' requires --signatures <sigs.json>\n";
                return 1;
            }
            auto obs = eidos::css::analyze_css_and_html(css_views, html_views, nullptr, css_cfg);
            auto matched = eidos::css::match_classes_to_groups(
                obs, *ref_ptr, css_cfg.min_prop_jaccard, css_cfg.max_simhash_hamming);
            std::cout << "{\n";
            size_t idx = 0;
            for (const auto &[k, v] : matched) {
                std::cout << "  \"" << k << "\": \"" << v << "\"";
                if (++idx < matched.size()) std::cout << ",";
                std::cout << "\n";
            }
            std::cout << "}\n";
            return 0;
        }

        auto store = eidos::css::analyze_css_and_html(css_views, html_views, ref_ptr, css_cfg);
        const std::string out_json = eidos::css::export_signatures_json(store);
        if (!export_path.empty()) {
            if (!write_file_bytes(export_path, out_json)) {
                std::cerr << "Error: cannot write signatures to '" << export_path << "'\n";
                return 1;
            }
        }
        if (format == "text") {
            std::cout << "Signatures: " << store.signatures.size()
                      << ", Groups: " << store.groups.size()
                      << ", Inline: " << store.inline_signatures.size() << "\n";
            for (const auto &g : store.groups) {
                std::cout << "  [" << g.group_id << "] members=";
                for (size_t k = 0; k < g.members.size(); ++k) {
                    if (k > 0) std::cout << ",";
                    std::cout << g.members[k];
                }
                std::cout << "\n";
            }
        } else if (export_path.empty()) {
            std::cout << out_json;
        }
        return 0;
    }
#endif
    std::cerr << "Error: unknown subcommand '" << subcmd << "'\n";
    print_usage();
    return 1;
}
