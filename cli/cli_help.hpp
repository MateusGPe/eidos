#pragma once

#include "cli_term.hpp"

#include <iostream>
#include <string_view>

#ifndef EIDOS_VERSION
#define EIDOS_VERSION "0.1.2"
#endif

namespace eidos_cli {

inline TermStyle help_style() noexcept {
    return TermStyle{color_enabled(stdout_is_tty())};
}

inline void print_version() {
    std::cout << "eidos " << EIDOS_VERSION << "\n";
}

inline void print_usage() {
    const TermStyle s = help_style();
    std::cout
        << s.bold("eidos") << " " << EIDOS_VERSION
        << " - Deterministic HTML Template Induction & Structured Extraction Engine\n\n"
        << s.bold("Usage:\n")
        << "  eidos <command> [options] [args]\n"
        << "  eidos [global-options]\n\n"
        << s.bold("Commands:\n")
        << "  " << s.cyan("run") << "           One-shot induce + extract from HTML without saving a rules file\n"
        << "  " << s.cyan("fit") << "           Induce a reusable extraction schema (rules.json) from HTML example(s)\n"
        << "  " << s.cyan("extract") << "       Extract structured records from HTML document(s) using a model\n"
        << "  " << s.cyan("bind") << "          Rename slots and set required/optional flags on an existing model\n"
        << "  " << s.cyan("distill") << "       Emit a token-minimized structural HTML or JSON digest of a page\n"
        << "  " << s.cyan("template") << "      Emit a reduced Jinja2 or Mustache HTML template from a model\n"
        << "  " << s.cyan("export-xsel2") << "     Export a runnable xsel2 DSL pipeline from a model\n"
        << "  " << s.cyan("export-schema") << "    Compile an induced model into JSON Schema, Pydantic v2, or TypeScript\n"
        << "  " << s.cyan("export-selectors") << " Export stable CSS classes and recommended selectors from a model or HTML\n"
        << "  " << s.cyan("inspect") << "       Render a visual HTML debug overlay for a model and HTML document\n"
        << "  " << s.cyan("context") << "       Inspect defaults or merge RuntimeContext JSON overlays and overrides\n"
        << "  " << s.cyan("presets") << "       List built-in option presets and inspect their expanded flags\n"
#ifdef EIDOS_HAS_CSS_SIGNATURES
        << "  " << s.cyan("css") << "           Analyze CSS property signatures, detect minified classes, and group by HTML use\n"
#endif
        << "  " << s.cyan("completions") << "   Generate shell tab-completion scripts (bash, zsh, fish)\n"
        << "  " << s.cyan("help") << "          Show general help or detailed help for a specific command\n\n"
        << s.bold("Global Options:\n")
        << "  -h, --help     Show this help message and exit\n"
        << "  -V, --version  Print version information and exit\n\n"
        << s.bold("Examples:\n")
        << "  eidos run page.html --format table\n"
        << "  eidos fit page1.html page2.html -o rules.json\n"
        << "  eidos extract rules.json page_new.html --pretty\n"
        << "  curl -s https://example.com/list | eidos extract rules.json\n"
        << "  eidos template rules.json --dialect jinja2\n\n"
        << "Run 'eidos help <command>' or 'eidos <command> --help' for command options, defaults, and exit codes.\n";
}

inline void print_help_fit(bool show_all = false) {
    const TermStyle s = help_style();
    std::cout
        << s.bold("Usage:\n")
        << "  eidos fit <html1> [html2 ...] [options]\n\n"
        << s.bold("Description:\n")
        << "  Induces a deterministic extraction schema from one or more HTML documents.\n"
        << "  When a single document contains repeating items (e.g. product cards, table rows,\n"
        << "  search results), eidos discovers the repeating container and aligns its records.\n"
        << "  When multiple detail pages are provided without repeating records, eidos aligns\n"
        << "  the documents at the root level to extract page-level fields.\n\n"
        << s.bold("Arguments:\n")
        << "  <html1> [html2 ...]        Input HTML file(s) or '-' for stdin (auto-reads piped stdin)\n\n"
        << s.bold("Core Options:\n")
        << "  -o, --output <rules.json>  Write induced model JSON to file (default: stdout)\n"
        << "  --preset <name>            Apply a built-in preset (explicit flags always override)\n"
        << "  --seed <str>               Wanted seed string to guide discovery (repeatable)\n"
        << "  --labeled-seed <k=v>       Labeled seed (slot_name=example_value) to guide & name slots\n"
        << "  --mode <mode>              Induction mode: auto|list|page|hybrid (default: auto)\n"
        << "  --top-k <n>                Emit up to N repeating regions in the model (default: 1)\n"
        << "  --all-regions              Emit all high-confidence repeating regions (top-k = 16)\n"
        << "  --iterative-full-page      Gated iterative region + <head>/<meta> full-page induction\n"
        << "  --pretty / --compact       Pretty-print or compact JSON output (default: auto on TTY)\n"
        << "  -q, --quiet                Suppress stderr summary messages\n"
        << "  -v, --verbose              Print induction summary stats to stderr\n\n"
        << s.bold("Tuning Options:\n")
        << "  --similarity <float>       Minimum structural similarity threshold in [0.0, 1.0] (default: 0.65)\n"
        << "  --simhash-hamming <n>      Maximum SimHash Hamming distance in bits [0, 64] (default: 12)\n"
        << "  --min-entropy <float>      Minimum normalized Shannon entropy in [0.0, 1.0] (default: 0.05)\n"
        << "  --keep-hashed-classes      Retain CSS-in-JS / utility hash classes (default: filtered out)\n"
        << "  --keep-all-attrs           Retain analytics/plumbing attributes as slots\n\n"
        << s.bold("RuntimeContext & CSS Options:\n")
        << "  --context <file>           Merge a RuntimeContext JSON overlay (repeatable)\n"
        << "  --context-replace <file>   Replace RuntimeContext from a JSON file (repeatable)\n"
        << "  --context-set <k=v>        Override a RuntimeContext key (JSON value or scalar)\n"
        << "  --context-add <k=item>     Append an item to a RuntimeContext list key\n"
        << "  --css-canonicalize         Enable CSS property-signature canonicalization\n"
        << "  --css <file>               External .css file (repeatable; implies --css-canonicalize)\n"
        << "  --css-store <file>         Reference CSS signatures JSON store\n"
        << "  --css-base-dir <dir>       Base directory for local <link rel=\"stylesheet\">\n"
        << "  --css-resolve-links        Resolve local relative <link rel=\"stylesheet\">\n"
        << "  --css-min-jaccard <float>  CSS property Jaccard threshold (default: 0.75)\n"
        << "  --css-max-hamming <n>      CSS HTML SimHash Hamming threshold (default: 14)\n"
        << "  --css-no-inline            Ignore inline style=\"...\" attributes\n"
        << "  --css-no-minified          Disable minified short-class detection\n\n";
    if (show_all) {
        std::cout
            << s.bold("Advanced / Ablation Options:\n")
            << "  --no-wrapper-contraction   Disable pass-through wrapper contraction\n"
            << "  --no-dbscan                Disable SimHash Hamming DBSCAN clustering\n"
            << "  --no-token-lcs             Disable intra-node micro-slot token LCS\n"
            << "  --no-pta                   Disable Partial Tree Alignment (PTA) growing seed tree\n"
            << "  --no-minhash-lsh           Disable MinHash/LSH subtree shingling\n"
            << "  --no-weighted-stm          Disable tag/attr-weighted STM alignment costs\n"
            << "  --no-landmark-anchoring    Disable bottom-up landmark + Aho-Corasick anchoring\n"
            << "  --no-context-propagation   Disable sibling semantic context boost\n"
            << "  --no-dedup-mirror-attrs    Keep attributes 100% identical to node text\n\n";
    } else {
        std::cout << "  (Pass --help-all to show advanced/ablation --no-* flags)\n\n";
    }
    std::cout
        << "  -h, --help                 Show this help message and exit\n"
        << "  --help-all                 Show all options including advanced ablation flags\n\n"
        << s.bold("Exit Codes:\n")
        << "  0  Schema induced and serialized successfully\n"
        << "  1  Invalid arguments, unreadable input, or schema induction failure\n\n"
        << s.bold("Examples:\n")
        << "  eidos fit train.html -o rules.json\n"
        << "  eidos fit detail1.html detail2.html --seed \"In Stock\" --min-entropy 0.0 -o detail.json\n"
        << "  eidos fit cards.html --similarity=0.70 --simhash-hamming=8 -o cards.json\n";
}

inline void print_help_extract() {
    const TermStyle s = help_style();
    std::cout
        << s.bold("Usage:\n")
        << "  eidos extract [options] [--model] <rules.json> [html_file ...|-]\n\n"
        << s.bold("Description:\n")
        << "  Applies a previously induced model (rules.json) to one or more HTML documents\n"
        << "  and prints extracted records to stdout (or -o file). Reads piped stdin automatically\n"
        << "  when no HTML file argument is provided.\n\n"
        << s.bold("Arguments:\n")
        << "  <rules.json>               Induced rules JSON file (positional shorthand for --model)\n"
        << "  [html_file ...|-]          Input HTML file(s), or '-' for stdin\n\n"
        << s.bold("Core Options:\n")
        << "  -m, --model <rules.json>   Path to the induced rules JSON file\n"
        << "  -o, --output <file>        Write output to file (default: stdout)\n"
        << "  --format <fmt>             Output format: json|jsonl|csv|table (default: json)\n"
        << "  --pretty / --compact       Pretty-print or compact JSON output (default: auto on TTY)\n"
        << "  --normalize                Normalize extracted values into typed JSON\n"
        << "  --base-url <url>           Base URL for resolving relative links with --normalize\n"
        << "  -q, --quiet                Suppress stderr summary messages\n"
        << "  -v, --verbose              Print extracted record count to stderr\n\n"
        << s.bold("Diagnostics & Exam Gate Options:\n")
        << "  --diagnostics              Include drift/health telemetry and enforce Exam Gates\n"
        << "  --strict                   Enforce Exam Gates (exit 2 on failure) with normal output\n"
        << "  --min-fill-rate <float>    Exam Gate minimum required slot fill rate (default: 0.90)\n"
        << "  --min-type-conformance <f> Exam Gate minimum slot type conformance (default: 0.80)\n"
        << "  --max-simhash-hamming <n>  Exam Gate max SimHash Hamming distance (0 = model default)\n"
        << "  --min-records <n>          Exam Gate minimum extracted record count (default: 1)\n"
        << "  --max-cardinality-drop <f> Exam Gate max cardinality drop ratio (0.0 = disabled)\n\n"
        << s.bold("CSS Options:\n")
        << "  --css-canonicalize         Enable CSS property-signature canonicalization\n"
        << "  --css <file>               External .css file (repeatable; implies --css-canonicalize)\n"
        << "  --css-store <file>         Reference CSS signatures JSON store\n"
        << "  --css-base-dir <dir>       Base directory for local <link rel=\"stylesheet\">\n"
        << "  --css-resolve-links        Resolve local relative <link rel=\"stylesheet\">\n"
        << "  --css-min-jaccard <float>  CSS property Jaccard threshold (default: 0.75)\n"
        << "  --css-max-hamming <n>      CSS HTML SimHash Hamming threshold (default: 14)\n"
        << "  --css-no-inline            Ignore inline style=\"...\" attributes\n"
        << "  --css-no-minified          Disable minified short-class detection\n\n"
        << "  -h, --help                 Show this help message and exit\n\n"
        << s.bold("Exit Codes:\n")
        << "  0  Extraction succeeded (and Exam Gates passed when --diagnostics/--strict is set)\n"
        << "  1  Invalid arguments, unreadable model/HTML, or extraction failure\n"
        << "  2  Exam Gate failure (drift, missing container, or required slot / type violation)\n\n"
        << s.bold("Examples:\n")
        << "  eidos extract rules.json test.html\n"
        << "  eidos extract --model rules.json --format table test.html\n"
        << "  eidos extract rules.json page1.html page2.html --format csv -o items.csv\n"
        << "  cat test.html | eidos extract rules.json\n";
}

inline void print_help_run(bool show_all = false) {
    const TermStyle s = help_style();
    std::cout
        << s.bold("Usage:\n")
        << "  eidos run <train1.html> [train2.html ...] [options]\n\n"
        << s.bold("Description:\n")
        << "  One-shot workflow: induces a schema from training HTML document(s) and\n"
        << "  immediately extracts structured records (from --on target file(s), or from\n"
        << "  the training document(s) themselves if --on is omitted).\n\n"
        << s.bold("Arguments:\n")
        << "  <train1.html> [...]        Training HTML file(s) or '-' for stdin\n\n"
        << s.bold("Core Options:\n")
        << "  --on <target.html>         Target HTML file to extract from (repeatable; default: train inputs)\n"
        << "  --save-model <rules.json>  Optionally save the induced model JSON to disk\n"
        << "  --save-selectors <file>    Optionally save recommended selectors JSON to disk\n"
        << "  --xpath                    Include XPath selectors for all targets (with --save-selectors or --format selectors)\n"
        << "  -o, --output <file>        Write extracted output to file (default: stdout)\n"
        << "  --format <fmt>             Output format: json|jsonl|csv|table|selectors (default: json)\n"
        << "  --pretty / --compact       Pretty-print or compact JSON output (default: auto on TTY)\n"
        << "  --normalize                Normalize extracted values into typed JSON\n"
        << "  --base-url <url>           Base URL for resolving relative links with --normalize\n"
        << "  --seed <str>               Wanted seed string (repeatable)\n"
        << "  --labeled-seed <k=v>       Labeled seed (slot_name=example_value, repeatable)\n"
        << "  --mode <mode>              Induction mode: auto|list|page|hybrid (default: auto)\n"
        << "  -q, --quiet                Suppress stderr summary messages\n"
        << "  -v, --verbose              Print summary stats to stderr\n"
        << "  -h, --help                 Show this help message and exit\n"
        << "  --help-all                 Show all tuning, context, and CSS options\n\n";
    if (show_all) {
        std::cout
            << "  Supports all tuning, --context*, --css*, and --no-* flags from 'eidos fit'.\n\n";
    }
    std::cout
        << s.bold("Examples:\n")
        << "  eidos run cards.html --format table\n"
        << "  eidos run train.html --on test.html --save-model rules.json --pretty\n"
        << "  curl -s https://example.com/list | eidos run --format jsonl\n";
}

inline void print_help_distill() {
    const TermStyle s = help_style();
    std::cout
        << s.bold("Usage:\n")
        << "  eidos distill [html_file|-] [options]\n\n"
        << s.bold("Description:\n")
        << "  Produces a token-minimized structural HTML or JSON digest of an HTML document.\n\n"
        << s.bold("Arguments:\n")
        << "  <html_file|->              Input HTML file path, or '-' for stdin (auto-reads piped stdin)\n\n"
        << s.bold("Options:\n")
        << "  -o, --output <file>        Write output to file (default: stdout)\n"
        << "  --format <html|json|overlay-html>  Output format (default: html)\n"
        << "  --top-k <n>                Maximum candidate containers to keep (default: 3)\n"
        << "  --max-instances <n>        Sample instances per repeating container (default: 2)\n"
        << "  --max-text <n>             Max characters per text node (default: 120)\n"
        << "  --max-bytes <n>            Maximum output size in bytes (default: 16384)\n"
        << "  --keep-hashed-classes      Retain CSS-in-JS / utility hash classes (default: filtered out)\n"
        << "  --context <file>           Merge a RuntimeContext JSON overlay (repeatable)\n"
        << "  --context-replace <file>   Replace RuntimeContext from a JSON file (repeatable)\n"
        << "  --context-set <k=v>        Override a RuntimeContext key (JSON value or scalar)\n"
        << "  --context-add <k=item>     Append an item to a RuntimeContext list key\n"
        << "  --css-canonicalize         Enable CSS property-signature canonicalization\n"
        << "  --css <file>               External .css file (repeatable; implies --css-canonicalize)\n"
        << "  --css-store <file>         Reference CSS signatures JSON store\n"
        << "  --css-base-dir <dir>       Base directory for local <link rel=\"stylesheet\">\n"
        << "  --css-resolve-links        Resolve local relative <link rel=\"stylesheet\">\n"
        << "  --css-min-jaccard <float>  CSS property Jaccard threshold (default: 0.75)\n"
        << "  --css-max-hamming <n>      CSS HTML SimHash Hamming threshold (default: 14)\n"
        << "  --css-no-inline            Ignore inline style=\"...\" attributes\n"
        << "  --css-no-minified          Disable minified short-class detection\n"
        << "  -h, --help                 Show this help message and exit\n\n"
        << s.bold("Exit Codes:\n")
        << "  0  Distilled digest emitted to stdout\n"
        << "  1  Invalid arguments, unreadable HTML, or distillation failure\n\n"
        << s.bold("Examples:\n")
        << "  eidos distill page.html\n"
        << "  eidos distill page.html --format json --top-k 5\n"
        << "  cat page.html | eidos distill --max-bytes 8192\n";
}

inline void print_help_bind() {
    const TermStyle s = help_style();
    std::cout
        << s.bold("Usage:\n")
        << "  eidos bind [--model] <rules.json> --map <file|json> [-o <out.json>]\n\n"
        << s.bold("Description:\n")
        << "  Applies semantic slot renames and required/optional flags to a rules.json model.\n\n"
        << s.bold("Options:\n")
        << "  -m, --model <rules.json>   Input rules JSON file (or first positional argument)\n"
        << "  --map <file|json>          Mapping JSON string or path to JSON file (required)\n"
        << "  -o, --output <out.json>    Write updated rules JSON to file (default: stdout)\n"
        << "  --pretty / --compact       Pretty-print or compact JSON output (default: auto on TTY)\n"
        << "  -h, --help                 Show this help message and exit\n\n"
        << s.bold("Exit Codes:\n")
        << "  0  Bound model serialized successfully\n"
        << "  1  Invalid arguments, unreadable model/mapping, or invalid mapping JSON\n\n"
        << s.bold("Examples:\n")
        << "  eidos bind rules.json --map '{\"rename\":{\"col_0\":\"title\"},\"required\":[\"title\"]}' -o bound.json\n"
        << "  eidos bind -m rules.json --map mapping.json -o bound.json\n";
}

inline void print_help_template() {
    const TermStyle s = help_style();
    std::cout
        << s.bold("Usage:\n")
        << "  eidos template [--model] <rules.json> [--dialect jinja2|mustache] [-o <file>]\n\n"
        << s.bold("Description:\n")
        << "  Emits a reduced HTML template representing the induced schema, with static\n"
        << "  boilerplate collapsed and dynamic slots bound to template variables.\n\n"
        << s.bold("Options:\n")
        << "  -m, --model <rules.json>   Path to the induced rules JSON file (or positional arg)\n"
        << "  --dialect <name>           Template syntax: 'jinja2' or 'mustache' (default: jinja2)\n"
        << "  -o, --output <file>        Write template to file (default: stdout)\n"
        << "  -h, --help                 Show this help message and exit\n\n"
        << s.bold("Exit Codes:\n")
        << "  0  Template emitted to stdout\n"
        << "  1  Invalid arguments, unreadable model, or template emission failure\n\n"
        << s.bold("Examples:\n")
        << "  eidos template rules.json\n"
        << "  eidos template -m rules.json --dialect mustache -o template.mustache\n";
}

inline void print_help_export_xsel2() {
    const TermStyle s = help_style();
    std::cout
        << s.bold("Usage:\n")
        << "  eidos export-xsel2 [--model] <rules.json> [-o <file>]\n\n"
        << s.bold("Description:\n")
        << "  Exports the induced model as a runnable xsel2 DSL pipeline.\n\n"
        << s.bold("Options:\n")
        << "  -m, --model <rules.json>   Path to the induced rules JSON file (or positional arg)\n"
        << "  -o, --output <file>        Write xsel2 pipeline to file (default: stdout)\n"
        << "  -h, --help                 Show this help message and exit\n\n"
        << s.bold("Exit Codes:\n")
        << "  0  xsel2 pipeline exported\n"
        << "  1  Invalid arguments, unreadable model, or export failure\n\n"
        << s.bold("Example:\n")
        << "  eidos export-xsel2 rules.json -o scraper.xsel2\n";
}

inline void print_help_export_schema() {
    const TermStyle s = help_style();
    std::cout
        << s.bold("Usage:\n")
        << "  eidos export-schema [--model] <rules.json> [--format json-schema|pydantic|typescript] [-o <file>]\n\n"
        << s.bold("Description:\n")
        << "  Compiles the induced model schema into JSON Schema (Draft 2020-12), a Pydantic v2\n"
        << "  BaseModel, or a TypeScript interface.\n\n"
        << s.bold("Options:\n")
        << "  -m, --model <rules.json>   Path to the induced rules JSON file (or positional arg)\n"
        << "  --format <name>            json-schema | pydantic | typescript (default: json-schema)\n"
        << "  -o, --output <file>        Write schema to file (default: stdout)\n"
        << "  -h, --help                 Show this help message and exit\n";
}

inline void print_help_export_selectors() {
    const TermStyle s = help_style();
    std::cout
        << s.bold("Usage:\n")
        << "  eidos export-selectors [--model] <rules.json> [--format json|text] [--xpath] [-o <file>]\n"
        << "  eidos export-selectors <html1> [html2 ...] [--format json|text] [--xpath] [-o <file>]\n\n"
        << s.bold("Description:\n")
        << "  Exports stable CSS classes, canonical CSS group IDs, and recommended CSS/XPath\n"
        << "  selectors for the container, record, and every slot across all model regions.\n\n"
        << s.bold("Options:\n")
        << "  -m, --model <rules.json>   Path to an induced rules JSON file\n"
        << "  --preset <name>            Apply a built-in preset when fitting from HTML (see 'eidos presets')\n"
        << "  --format <fmt>             Output format: json | text (default: json)\n"
        << "  --xpath                    Include XPath selectors on all targets (default: auto for landmarks)\n"
        << "  --pretty / --compact       Pretty-print or compact JSON output (default: auto on TTY)\n"
        << "  -o, --output <file>        Write selector output to file (default: stdout)\n"
        << "  -h, --help                 Show this help message and exit\n\n"
        << "  When fitting directly from HTML, all tuning, --context*, and --css* flags from 'eidos fit' apply.\n";
}

inline void print_help_inspect() {
    const TermStyle s = help_style();
    std::cout
        << s.bold("Usage:\n")
        << "  eidos inspect [--model] <rules.json> [html_file|-] [options]\n\n"
        << s.bold("Description:\n")
        << "  Renders a visual HTML debug overlay highlighting the located container,\n"
        << "  record boundaries, SimHash outliers, and extracted slots.\n\n"
        << s.bold("Arguments:\n")
        << "  <rules.json>               Induced rules JSON file (positional shorthand for --model)\n"
        << "  [html_file|-]              Input HTML file path, or '-' for stdin (auto-reads piped stdin)\n\n"
        << s.bold("Options:\n")
        << "  -m, --model <rules.json>   Path to the induced rules JSON file\n"
        << "  -o, --output <file>        Write overlay HTML to file (default: stdout)\n"
        << "  --css-canonicalize         Enable CSS property-signature canonicalization\n"
        << "  --css <file>               External .css file (repeatable; implies --css-canonicalize)\n"
        << "  --css-store <file>         Reference CSS signatures JSON store\n"
        << "  --css-base-dir <dir>       Base directory for local <link rel=\"stylesheet\">\n"
        << "  --css-resolve-links        Resolve local relative <link rel=\"stylesheet\">\n"
        << "  --css-min-jaccard <float>  CSS property Jaccard threshold (default: 0.75)\n"
        << "  --css-max-hamming <n>      CSS HTML SimHash Hamming threshold (default: 14)\n"
        << "  --css-no-inline            Ignore inline style=\"...\" attributes\n"
        << "  --css-no-minified          Disable minified short-class detection\n"
        << "  -h, --help                 Show this help message and exit\n";
}

inline void print_help_context() {
    const TermStyle s = help_style();
    std::cout
        << s.bold("Usage:\n")
        << "  eidos context defaults [-o <file>] [--pretty|--compact]\n"
        << "  eidos context merge [options] [-o <file>] [--pretty|--compact]\n\n"
        << s.bold("Description:\n")
        << "  Inspects default RuntimeContext heuristics or merges JSON overlays and\n"
        << "  key/value overrides into a validated RuntimeContext JSON document.\n\n"
        << s.bold("Options (for 'merge'):\n")
        << "  --context <file>           Merge a RuntimeContext JSON overlay (repeatable)\n"
        << "  --context-replace <file>   Replace RuntimeContext from a JSON file (repeatable)\n"
        << "  --context-set <k=v>        Override a RuntimeContext key (JSON value or scalar)\n"
        << "  --context-add <k=item>     Append an item to a RuntimeContext list key\n"
        << "  -o, --output <file>        Write resulting JSON to <file> (default: stdout)\n"
        << "  --pretty / --compact       Pretty-print or compact JSON output (default: auto on TTY)\n"
        << "  -h, --help                 Show this help message and exit\n\n"
        << s.bold("Examples:\n")
        << "  eidos context defaults -o context.default.json\n"
        << "  eidos context merge --context pt-br.json --context-add currency_prefixes=CHF -o ctx.json\n";
}

inline void print_help_completions() {
    const TermStyle s = help_style();
    std::cout
        << s.bold("Usage:\n")
        << "  eidos completions <bash|zsh|fish>\n\n"
        << s.bold("Description:\n")
        << "  Prints a shell tab-completion script for all eidos subcommands and flags.\n\n"
        << s.bold("Examples:\n")
        << "  eval \"$(eidos completions bash)\"\n"
        << "  eval \"$(eidos completions zsh)\"\n"
        << "  eidos completions fish | source\n";
}

inline void print_help_presets() {
    const TermStyle s = help_style();
    std::cout
        << s.bold("Usage:\n")
        << "  eidos presets [list]\n"
        << "  eidos presets show <name> [--format text|json]\n\n"
        << s.bold("Description:\n")
        << "  Lists built-in option presets and shows their equivalent CLI flags across\n"
        << "  fit, run, extract, distill, export-selectors, and inspect. Presets are always applied as the\n"
        << "  base; explicit CLI flags override preset values regardless of argument order.\n\n"
        << s.bold("Options:\n")
        << "  --format <text|json>       Output format for 'show' (default: text)\n"
        << "  -h, --help                 Show this help message and exit\n";
}

#ifdef EIDOS_HAS_CSS_SIGNATURES
inline void print_help_css() {
    const TermStyle s = help_style();
    std::cout
        << s.bold("Usage:\n")
        << "  eidos css analyze [options] [html1 ...]\n"
        << "  eidos css match --signatures <sigs.json> [options] [html1 ...]\n\n"
        << s.bold("Description:\n")
        << "  Parses external .css files, embedded <style> blocks, and inline style=\"...\" attributes\n"
        << "  via Lexbor, detects random/minified classes by property signature, groups them by HTML\n"
        << "  usage similarity, and exports/imports signature JSON.\n\n"
        << s.bold("Options:\n")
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
}
#endif

} // namespace eidos_cli
