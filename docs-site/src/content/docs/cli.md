---
title: CLI Reference
description: Subcommands, flags, defaults, JSON payloads, and exit codes for the eidos CLI.
---

The `eidos` command-line tool exposes schema induction, extraction, slot binding, structural DOM distillation, template emission, and `xsel2` export over HTML files and standard input/output.

## Synopsis

```text
eidos <command> [options] [args]
eidos [global-options]
```

## Global Options

| Flag | Description |
| --- | --- |
| `-h`, `--help` | Print general usage overview and exit with code `0` |
| `-V`, `--version` | Print `eidos <version>` and exit with code `0` |

Running `eidos` with no arguments prints the usage overview and exits with code `1`. Options accepting a value support both `--flag value` and `--flag=value` syntax.

---

## Commands

### `help`

Display general help or detailed help for a specific subcommand.

```bash
eidos help
eidos help <run|fit|extract|bind|distill|template|export-xsel2|export-schema|export-selectors|inspect|context|presets|css|completions>
```

---

### `run`

One-shot workflow: induce a schema from training HTML document(s) and immediately extract structured records (from `--on` target file(s), or from the training document(s) themselves if `--on` is omitted).

```text
eidos run <train1.html> [train2.html ...] [options]
```

#### Core Options

| Argument / Option | Default | Description |
| --- | --- | --- |
| `<train1.html> [...]` | *(stdin if piped)* | Training HTML file(s), or `-` for stdin (auto-reads piped stdin when omitted). |
| `--on <target.html>` | *(train inputs)* | Target HTML file to extract from (repeatable). |
| `--save-model <rules.json>` | *(none)* | Optionally save the induced model JSON to disk. |
| `--save-selectors <file>` | *(none)* | Export stable CSS/XPath selector report JSON to `<file>` while still running extraction. |
| `--xpath` | `false` | Include XPath selectors on all targets when exporting selectors (default: auto-emit for landmarks). |
| `-o`, `--output <file>` | `stdout` | Write extracted output to `<file>` instead of `stdout`. |
| `--format <fmt>` | `json` | Output format: `json`, `jsonl`, `csv`, `table`, or `selectors`. |
| `--pretty` / `--compact` | *(auto on TTY)* | Pretty-print or compact JSON output. |
| `--normalize` | `false` | Normalize extracted values into typed JSON. |
| `--base-url <url>` | *(none)* | Base URL for resolving relative links when `--normalize` is enabled. |
| `--seed <str>` | *(none)* | Wanted seed string (repeatable). |
| `--labeled-seed <k=v>` | *(none)* | Labeled seed (`slot_name=example_value`, repeatable). |
| `--preset <name>` | *(none)* | Apply a built-in option preset as base (explicit flags always override regardless of order). |
| `--mode <mode>` | `auto` | Induction mode: `auto`, `list`, `page`, or `hybrid`. |
| `-q`, `--quiet` | `false` | Suppress stderr summary messages. |
| `-v`, `--verbose` | `false` | Print summary stats to stderr. |
| `-h`, `--help` | — | Show `run`-specific help and exit with `0`. |
| `--help-all` | — | Show all tuning, context, and CSS options. |

`run` also accepts all tuning, `--context*`, `--css*`, and `--no-*` ablation flags from `eidos fit`.

#### Examples

```bash
eidos run cards.html --format table
eidos run train.html --on test.html --save-model rules.json --pretty
curl -s https://example.com/list | eidos run --format jsonl
```

---

### `fit`

Induce a deterministic extraction schema from one or more HTML documents.

```text
eidos fit <html1> [html2 ...] [options]
```

- **Single-page repeating records**: When given an HTML document with repeating items (e.g. product cards, forum threads, table rows), `eidos` discovers the repeating container and aligns its record instances.
- **Multi-page detail records**: When given multiple detail pages without repeating items, `eidos` falls back to root-level alignment across documents to extract page-level fields.

#### Arguments & Options

| Argument / Option | Default | Description |
| --- | --- | --- |
| `<html1> [html2 ...]` | *(stdin if piped)* | One or more HTML file paths, or `-` for `stdin` (auto-reads piped stdin when omitted). |
| `-o`, `--output <file>` | `stdout` | Write the serialized `rules.json` model to `<file>` instead of `stdout`. |
| `--pretty` / `--compact` | *(auto on TTY)* | Pretty-print or compact JSON output. |
| `-q`, `--quiet` | `false` | Suppress stderr summary messages. |
| `-v`, `--verbose` | `false` | Print induction summary stats to stderr. |
| `--seed <str>` | *(none)* | AutoScraper-style wanted seed string to guide container/slot discovery. May be passed multiple times. |
| `--labeled-seed <k=v>` | *(none)* | Labeled seed (`slot_name=example_value`) to guide discovery and bind semantic slot names. May be passed multiple times. |
| `--preset <name>` | *(none)* | Apply a built-in option preset as base (explicit flags always override regardless of order). |
| `--similarity <float>` | `0.65` | Minimum structural similarity threshold in `[0.0, 1.0]` for clustering. |
| `--simhash-hamming <n>` | `12` | Maximum SimHash Hamming distance (in bits) for fuzzy structural matching. |
| `--min-entropy <float>` | `0.05` | Minimum normalized Shannon entropy in `[0.0, 1.0]` required to retain a dynamic slot; drops static boilerplate. |
| `--keep-hashed-classes` | `false` | Retain CSS-in-JS, CSS Module, and Tailwind arbitrary hash classes instead of filtering them out. |
| `--mode <mode>` | `auto` | Induction mode: `auto`, `list`, `page`, or `hybrid`. |
| `--top-k <n>` | `1` | Emit up to `N` repeating regions in the model. |
| `--all-regions` | `false` | Emit all high-confidence repeating regions (`top-k = 16`). |
| `--iterative-full-page`, `--full-page-refine` | `false` | Iteratively discover repeating regions while preserving `<head>` (`<title>`, `<meta>`) and page chrome, emitting a composed full-page template. |
| `--keep-all-attrs` | `false` | Retain analytics/plumbing attributes as candidate slots. |
| `--no-wrapper-contraction` | `false` | Disable pass-through wrapper contraction during fingerprinting. |
| `--no-dbscan` | `false` | Disable SimHash Hamming DBSCAN clustering. |
| `--no-token-lcs` | `false` | Disable intra-node micro-slot token LCS. |
| `--no-pta` | `false` | Disable Partial Tree Alignment (PTA) growing seed tree. |
| `--no-minhash-lsh` | `false` | Disable MinHash/LSH subtree shingling. |
| `--no-weighted-stm` | `false` | Disable tag/attribute-weighted STM alignment costs. |
| `--no-landmark-anchoring` | `false` | Disable bottom-up landmark + Aho-Corasick anchoring. |
| `--no-context-propagation` | `false` | Disable sibling semantic context boost. |
| `--no-dedup-mirror-attrs` | `false` | Keep attributes that are 100% identical to node text. |
| `--apted` | `false` | Enable bounded AP-TED cross-depth alignment (`apted_max_nodes=512`). |
| `--apted-max-nodes <n>` | `512` | Maximum subtree node budget for bounded AP-TED cross-depth alignment. |
| `--disjunctive` | `false` | Enable FiVaTech-style disjunctive (`OR` / variant) schema induction. |
| `--unordered-siblings` | `false` | Enable Hungarian unordered sibling alignment during STM. |
| `--robust-locators` | `false` | Synthesize Robula+ / Montoto robust container locators for drift resilience. |
| `--bipartite-slot-matching` | `false` | Enable Hungarian bipartite slot matching under DOM mutations (also supported on `extract` / `run`). |
| `--sais` | `false` | Use O(N) SA-IS suffix array construction for repeating-region discovery. |
| `--hdbscan` | `false` | Use HDBSCAN SimHash clustering instead of fixed-radius DBSCAN. |
| `--exalg-trinity` | `false` | Enable EXALG / Trinity multi-page chrome pruning in `page` mode. |
| `--cetd` | `false` | Enable Composite Text Density (CETD) boilerplate removal. |
| `--context <file>` | *(none)* | Merge a [RuntimeContext](/eidos/context/) JSON overlay (`merge = true`; repeatable). |
| `--context-replace <file>` | *(none)* | Replace `RuntimeContext` from a JSON file (`merge = false`; repeatable). |
| `--context-set <k=v>` | *(none)* | Override a single `RuntimeContext` key (JSON value or scalar; repeatable). |
| `--context-add <k=item>` | *(none)* | Append an item to a `RuntimeContext` list key (repeatable). |
| `--css-canonicalize` | `false` | Enable CSS property-signature canonicalization (Lexbor builds only). |
| `--css <file>` | *(none)* | External `.css` file for canonicalization (repeatable; implies `--css-canonicalize`). |
| `--css-store <file>` | *(none)* | Pre-analyzed CSS signatures JSON store (implies `--css-canonicalize`). |
| `--css-base-dir <dir>` | *(none)* | Base directory for local `<link rel="stylesheet">` resolution (implies `--css-canonicalize`). |
| `--css-resolve-links` | `false` | Resolve local relative `<link rel="stylesheet">` under `--css-base-dir` (implies `--css-canonicalize`). |
| `--css-min-jaccard <float>` | `0.75` | CSS property Jaccard similarity threshold in `[0.0, 1.0]` (implies `--css-canonicalize`). |
| `--css-max-hamming <n>` | `14` | CSS HTML SimHash Hamming distance threshold in `[0, 64]` (implies `--css-canonicalize`). |
| `--css-no-inline` | `false` | Ignore inline `style="..."` attributes during CSS analysis (implies `--css-canonicalize`). |
| `--css-no-minified` | `false` | Disable minified short-class detection during CSS analysis (implies `--css-canonicalize`). |
| `-h`, `--help` | — | Show `fit`-specific help and exit with `0`. |
| `--help-all` | — | Show all options including advanced `--no-*` ablation flags. |

#### Examples

```bash
# Fit on a single listing page and save model
eidos fit listing.html -o rules.json

# Fit across multiple detail pages with seed guidance and zero-entropy retention
eidos fit detail1.html detail2.html --seed "In Stock" --min-entropy 0.0 -o detail_rules.json

# Fit in iterative full-page mode (preserves <head>/<meta> + repeating regions)
eidos fit page1.html page2.html --iterative-full-page -o full_page_rules.json

# Fit from stdin
cat listing.html | eidos fit - -o rules.json
```

---

### `extract`

Apply a saved `rules.json` model to an HTML document and output extracted records as JSON (`{"records": [...]}` — plus `"regions": [...]` for multi-region or `--iterative-full-page` models).

```text
eidos extract [options] [--model] <rules.json> [html_file ...|-]
```

#### Arguments & Options

| Argument / Option | Default | Description |
| --- | --- | --- |
| `<rules.json>` / `-m`, `--model <rules.json>` | *(required)* | Path to the induced rules JSON file (first positional arg or `--model`). |
| `[html_file ...\|-]` | *(stdin if piped)* | One or more HTML files, or `-` for `stdin` (auto-reads piped stdin when omitted). |
| `-o`, `--output <file>` | `stdout` | Write output to `<file>` instead of `stdout`. |
| `--preset <name>` | *(none)* | Apply a built-in option preset as base (explicit flags always override regardless of order). |
| `--format <fmt>` | `json` | Output format: `json`, `jsonl`, `csv`, or `table`. |
| `--pretty` / `--compact` | *(auto on TTY)* | Pretty-print or compact JSON output. |
| `-q`, `--quiet` | `false` | Suppress stderr summary messages. |
| `-v`, `--verbose` | `false` | Print extracted record count to stderr. |
| `--diagnostics` | `false` | Include drift/health telemetry in JSON output and exit `2` on Exam Gate failure. |
| `--strict` | `false` | Enforce Exam Gates (exit `2` on failure) while keeping `{"records":[...]}` stdout. |
| `--normalize` | `false` | Normalize extracted values into typed JSON (numbers, currency objects, ISO dates, resolved URLs). |
| `--base-url <url>` | *(none)* | Base URL used to resolve relative links when `--normalize` is enabled. |
| `--bipartite-slot-matching` | `false` | Enable Hungarian bipartite slot matching to recover reordered/mutated slots at extraction time. |
| `--min-fill-rate <float>` | `0.90` | Exam Gate minimum required slot fill rate in `[0.0, 1.0]`. |
| `--min-type-conformance <float>` | `0.80` | Exam Gate minimum slot type conformance in `[0.0, 1.0]`. |
| `--max-simhash-hamming <n>` | `0` | Exam Gate max SimHash Hamming distance (`0` uses the model's `simhash_max_hamming`). |
| `--min-records <n>` | `1` | Exam Gate minimum extracted record count. |
| `--max-cardinality-drop <float>` | `0.0` | Exam Gate max cardinality drop ratio (`0.0` disables; e.g. `0.50` flags >50% drop). |
| `--css-canonicalize` | `false` | Enable CSS property-signature canonicalization during extraction (Lexbor builds only). |
| `--css <file>` | *(none)* | External `.css` file for canonicalization (repeatable; implies `--css-canonicalize`). |
| `--css-store <file>` | *(none)* | Reference CSS signatures JSON store (implies `--css-canonicalize`). |
| `--css-base-dir <dir>` | *(none)* | Base directory for local `<link rel="stylesheet">` resolution (implies `--css-canonicalize`). |
| `--css-resolve-links` | `false` | Resolve local relative `<link rel="stylesheet">` under `--css-base-dir` (implies `--css-canonicalize`). |
| `--css-min-jaccard <float>` | `0.75` | CSS property Jaccard similarity threshold in `[0.0, 1.0]` (implies `--css-canonicalize`). |
| `--css-max-hamming <n>` | `14` | CSS HTML SimHash Hamming distance threshold in `[0, 64]` (implies `--css-canonicalize`). |
| `--css-no-inline` | `false` | Ignore inline `style="..."` attributes during CSS analysis (implies `--css-canonicalize`). |
| `--css-no-minified` | `false` | Disable minified short-class detection during CSS analysis (implies `--css-canonicalize`). |
| `-h`, `--help` | — | Show `extract`-specific help and exit with `0`. |

#### Diagnostics Output (`--diagnostics`)

When `--diagnostics` is passed, `extract` emits `{"records":[...],"diagnostics":{...}}`:

```json
{
  "records": [{"title": "Widget", "price": "$19.99"}],
  "diagnostics": {
    "healthy": true,
    "failed_gates": [],
    "container": {
      "found": true,
      "matched_via_anchor": false,
      "broken_anchor_step": 0,
      "anchor_step_count": 3
    },
    "structural_drift": {
      "has_baseline": true,
      "avg_simhash_hamming": 1.5000,
      "max_simhash_hamming": 3,
      "threshold": 12
    },
    "cardinality": {
      "extracted_records": 24,
      "baseline_min": 20,
      "baseline_max": 24,
      "delta": 4
    },
    "slots": [
      {"name": "title", "required": true, "fill_rate": 1.0000, "type_conformance": 1.0000}
    ]
  }
}
```

Possible `failed_gates` entries include `container_not_found`, `min_record_count`, `required_slot_fill_rate:<slot>`, `slot_type_drift:<slot>`, `structural_simhash_drift`, `outlier_simhash_drift`, and `cardinality_drop`.

#### Examples

```bash
eidos extract --model rules.json page.html
eidos extract --model rules.json --diagnostics page.html
curl -s https://example.com/catalog | eidos extract -m rules.json -
```

---

### `bind`

Apply semantic slot renames and `required`/`optional` flags to an existing `rules.json` model, producing a new versioned model.

```text
eidos bind [--model] <rules.json> --map <file|json> [-o <out.json>]
```

#### Options

| Option | Default | Description |
| --- | --- | --- |
| `-m`, `--model <rules.json>` | *(required)* | Input rules JSON file (or first positional argument). |
| `--map <file\|json>` | *(required)* | Mapping JSON string or path to a mapping JSON file. |
| `-o`, `--output <out.json>` | `stdout` | Write updated rules JSON to `<out.json>` instead of `stdout`. |
| `--pretty` / `--compact` | *(auto on TTY)* | Pretty-print or compact JSON output. |
| `-h`, `--help` | — | Show `bind`-specific help and exit with `0`. |

#### Mapping JSON Schema (`--map`)

The mapping JSON accepts any combination of `rename`, `required`, and `optional`:

```json
{
  "rename": {"col_0": "title", "col_1": "price"},
  "required": ["title", "price"],
  "optional": ["badge"]
}
```

- `rename`: Object mapping existing slot names (or prior `slot_aliases`) to unique non-empty target names.
- `required` / `optional`: Arrays of slot names (referencing either original or newly renamed names) whose `required` flag is set to `true` or `false`.

#### Examples

```bash
eidos bind --model rules.json --map '{"rename":{"col_0":"title"},"required":["title"]}' -o bound.json
eidos bind -m rules.json --map mapping.json -o bound.json
```

---

### `distill`

Produce a token-minimized structural HTML or JSON digest of an HTML document, stripping `<script>`, `<style>`, `<svg>`, comments, and hashed classes while collapsing repeating containers.

```text
eidos distill [html_file|-] [options]
```

#### Arguments & Options

| Argument / Option | Default | Description |
| --- | --- | --- |
| `[html_file\|-]` | *(stdin if piped)* | Input HTML file path, or `-` for `stdin` (auto-reads piped stdin when omitted). |
| `-o`, `--output <file>` | `stdout` | Write output to `<file>` instead of `stdout`. |
| `--preset <name>` | *(none)* | Apply a built-in option preset as base (explicit flags always override regardless of order). |
| `--format <html\|json\|overlay-html>` | `html` | Output format (`html`, `json`, or `overlay-html`). |
| `--top-k <n>` | `3` | Maximum candidate containers to keep. |
| `--max-instances <n>` | `2` | Sample instances per repeating container. |
| `--max-text <n>` | `120` | Maximum characters per text node. |
| `--max-bytes <n>` | `16384` | Maximum output size in bytes. |
| `--keep-hashed-classes` | `false` | Retain CSS-in-JS / utility hash classes instead of filtering them out. |
| `--cetd` | `false` | Enable Composite Text Density (CETD) visual-block boilerplate removal to prune link-heavy nav/footer chrome. |
| `--context <file>` | *(none)* | Merge a [RuntimeContext](/eidos/context/) JSON overlay (`merge = true`; repeatable). |
| `--context-replace <file>` | *(none)* | Replace `RuntimeContext` from a JSON file (`merge = false`; repeatable). |
| `--context-set <k=v>` | *(none)* | Override a single `RuntimeContext` key (JSON value or scalar; repeatable). |
| `--context-add <k=item>` | *(none)* | Append an item to a `RuntimeContext` list key (repeatable). |
| `--css-canonicalize` | `false` | Enable CSS property-signature canonicalization (Lexbor builds only). |
| `--css <file>` | *(none)* | External `.css` file for canonicalization (repeatable; implies `--css-canonicalize`). |
| `--css-store <file>` | *(none)* | Pre-analyzed CSS signatures JSON store (implies `--css-canonicalize`). |
| `--css-base-dir <dir>` | *(none)* | Base directory for local `<link rel="stylesheet">` resolution (implies `--css-canonicalize`). |
| `--css-resolve-links` | `false` | Resolve local relative `<link rel="stylesheet">` under `--css-base-dir` (implies `--css-canonicalize`). |
| `--css-min-jaccard <float>` | `0.75` | CSS property Jaccard similarity threshold in `[0.0, 1.0]` (implies `--css-canonicalize`). |
| `--css-max-hamming <n>` | `14` | CSS HTML SimHash Hamming distance threshold in `[0, 64]` (implies `--css-canonicalize`). |
| `--css-no-inline` | `false` | Ignore inline `style="..."` attributes during CSS analysis (implies `--css-canonicalize`). |
| `--css-no-minified` | `false` | Disable minified short-class detection during CSS analysis (implies `--css-canonicalize`). |
| `-h`, `--help` | — | Show `distill`-specific help and exit with `0`. |

#### Examples

```bash
eidos distill page.html
eidos distill page.html --format json --top-k 5
cat page.html | eidos distill - --max-bytes 8192
```

---

### `template`

Emit a reduced HTML template representing the induced schema, with static boilerplate collapsed and dynamic slots bound to template variables.

```text
eidos template [--model] <rules.json> [--dialect jinja2|mustache] [-o <file>]
```

#### Options

| Option | Default | Description |
| --- | --- | --- |
| `-m`, `--model <rules.json>` | *(required)* | Path to the induced rules JSON file (or positional argument). |
| `--dialect <name>` | `jinja2` | Template syntax: `jinja2` or `mustache`. |
| `-o`, `--output <file>` | `stdout` | Write template to `<file>` instead of `stdout`. |
| `-h`, `--help` | — | Show `template`-specific help and exit with `0`. |

#### Examples

```bash
eidos template --model rules.json --dialect jinja2 > template.html.j2
eidos template -m rules.json --dialect mustache > template.mustache
```

---

### `export-xsel2`

Export the induced model as a runnable `xsel2` DSL pipeline to `stdout`.

```text
eidos export-xsel2 [--model] <rules.json> [-o <file>]
```

#### Options

| Option | Default | Description |
| --- | --- | --- |
| `-m`, `--model <rules.json>` | *(required)* | Path to the induced rules JSON file (or positional argument). |
| `-o`, `--output <file>` | `stdout` | Write `xsel2` pipeline to `<file>` instead of `stdout`. |
| `-h`, `--help` | — | Show `export-xsel2`-specific help and exit with `0`. |

#### Example

```bash
eidos export-xsel2 --model rules.json > scraper.xsel2
```

---

### `export-schema`

Compile the induced model schema into a JSON Schema (Draft 2020-12), Pydantic v2 `BaseModel`, or TypeScript interface.

```text
eidos export-schema [--model] <rules.json> [--format json-schema|pydantic|typescript] [-o <file>]
```

#### Options

| Option | Default | Description |
| --- | --- | --- |
| `-m`, `--model <rules.json>` | *(required)* | Path to the induced rules JSON file (or positional argument). |
| `--format <name>` | `json-schema` | Output schema format: `json-schema`, `pydantic`, or `typescript` (alias: `ts`). |
| `-o`, `--output <file>` | `stdout` | Write schema to `<file>` instead of `stdout`. |
| `-h`, `--help` | — | Show `export-schema`-specific help and exit with `0`. |

#### Examples

```bash
eidos export-schema --model rules.json --format json-schema > schema.json
eidos export-schema --model rules.json --format pydantic > models.py
eidos export-schema --model rules.json --format typescript > types.ts
```

---

### `export-selectors`

Export stable CSS classes, canonical CSS group IDs (`eidos-css:*`), and recommended CSS/XPath selectors for the container, record, and every slot across all model regions. Accepts either a saved `rules.json` model (via `-m`/`--model` or a single positional `.json` file) or HTML inputs to fit directly.

```text
eidos export-selectors [--model] <rules.json> [options]
eidos export-selectors <html1> [html2 ...] [options]
```

#### Options

| Option | Default | Description |
| --- | --- | --- |
| `-m`, `--model <rules.json>` | *(none)* | Path to an induced rules JSON file (a single positional `*.json` file is also treated as `--model`). |
| `--preset <name>` | *(none)* | Apply a built-in preset when fitting directly from HTML (see `eidos presets`). Explicit flags override preset values regardless of argument order. |
| `--format <fmt>` | `json` | Output format: `json` or `text`. |
| `--xpath` | `false` | Include XPath selectors on all targets (default: auto-emit XPath only when pure CSS cannot express the target). |
| `--pretty` / `--compact` | *(auto on TTY)* | Pretty-print or compact JSON output. |
| `-o`, `--output <file>` | `stdout` | Write selector output to `<file>` instead of `stdout`. |
| `-h`, `--help` | — | Show `export-selectors`-specific help and exit with `0`. |

When fitting directly from HTML, all tuning, `--context*`, and `--css*` flags from `eidos fit` apply.

#### Examples

```bash
eidos export-selectors --model rules.json --pretty
eidos export-selectors rules.json --format text
eidos export-selectors listing.html --xpath -o selectors.json
```

---

### `inspect`

Render a visual HTML debug overlay highlighting the located container, record boundaries, SimHash outliers, and extracted slots for an HTML document.

```text
eidos inspect [--model] <rules.json> [html_file|-] [options]
```

#### Arguments & Options

| Argument / Option | Default | Description |
| --- | --- | --- |
| `<rules.json>` / `-m`, `--model <rules.json>` | *(required)* | Path to the induced rules JSON file (positional or `--model`). |
| `[html_file\|-]` | *(stdin if piped)* | Input HTML file path, or `-` for `stdin` (auto-reads piped stdin when omitted). |
| `-o`, `--output <file>` | `stdout` | Write overlay HTML to `<file>` instead of `stdout`. |
| `--preset <name>` | *(none)* | Apply a built-in option preset as base (explicit flags always override regardless of order). |
| `--css-canonicalize` | `false` | Enable CSS property-signature canonicalization (Lexbor builds only). |
| `--css <file>` | *(none)* | External `.css` file for canonicalization (repeatable; implies `--css-canonicalize`). |
| `--css-store <file>` | *(none)* | Reference CSS signatures JSON store (implies `--css-canonicalize`). |
| `--css-base-dir <dir>` | *(none)* | Base directory for local `<link rel="stylesheet">` resolution (implies `--css-canonicalize`). |
| `--css-resolve-links` | `false` | Resolve local relative `<link rel="stylesheet">` under `--css-base-dir` (implies `--css-canonicalize`). |
| `--css-min-jaccard <float>` | `0.75` | CSS property Jaccard similarity threshold in `[0.0, 1.0]` (implies `--css-canonicalize`). |
| `--css-max-hamming <n>` | `14` | CSS HTML SimHash Hamming distance threshold in `[0, 64]` (implies `--css-canonicalize`). |
| `--css-no-inline` | `false` | Ignore inline `style="..."` attributes during CSS analysis (implies `--css-canonicalize`). |
| `--css-no-minified` | `false` | Disable minified short-class detection during CSS analysis (implies `--css-canonicalize`). |
| `-h`, `--help` | — | Show `inspect`-specific help and exit with `0`. |

#### Example

```bash
eidos inspect --model rules.json page.html > overlay.html
```

---

### `context`

Inspect built-in `RuntimeContext` defaults or merge JSON overlays and key/value overrides into a validated `RuntimeContext` JSON file. See the [RuntimeContext Reference](/eidos/context/) for all 30 schema keys, types, and defaults.

```text
eidos context defaults [-o <file>]
eidos context merge [options] [-o <file>]
```

#### Options

| Option | Default | Description |
| --- | --- | --- |
| `--context <file>` | *(none)* | Merge a `RuntimeContext` JSON overlay (`merge = true`; repeatable; `merge` only). |
| `--context-replace <file>` | *(none)* | Replace `RuntimeContext` from a JSON file (`merge = false`; repeatable; `merge` only). |
| `--context-set <k=v>` | *(none)* | Override a single `RuntimeContext` key (JSON value or scalar; repeatable; `merge` only). |
| `--context-add <k=item>` | *(none)* | Append an item to a `RuntimeContext` list key (repeatable; `merge` only). |
| `-o`, `--output <file>` | `stdout` | Write resulting JSON to `<file>` instead of `stdout`. |
| `--pretty` / `--compact` | *(auto on TTY)* | Pretty-print or compact JSON output. |
| `-h`, `--help` | — | Show `context`-specific help and exit with `0`. |

#### Examples

```bash
# Export built-in defaults for inspection
eidos context defaults -o context.default.json

# Compose a custom context JSON from overlays and CLI overrides
eidos context merge \
  --context pt-br.json \
  --context-add currency_prefixes=CHF \
  --context-set type_inference_min_ratio=0.80 \
  -o context.merged.json
```

---

### `presets`

List built-in option presets and inspect their exact expanded CLI flags or JSON specification. Presets can be passed via `--preset <name>` to `fit`, `run`, `extract`, `distill`, `export-selectors`, and `inspect`. A preset is always applied as the base; any explicit CLI flag overrides it regardless of argument order.

```text
eidos presets [list]
eidos presets show <name> [--format text|json]
```

| Preset | Description |
| --- | --- |
| `default` | Built-in balanced defaults across induction, extraction, and distillation. |
| `catalog` | Repeating listing/product cards with multi-region support and normalization. |
| `article` | Detail/article pages with EXALG/Trinity chrome pruning and CETD boilerplate removal. |
| `full-page` | Iterative full-page refinement preserving `<head>`/`<meta>` and repeating regions. |
| `resilient` | Drift-hardened matching with robust locators, bipartite slot matching, and CSS canonicalization (when Lexbor is enabled). |
| `strict` | High-precision CI/Exam Gate enforcement with tight fill-rate and drift thresholds. |
| `minimal` | Fast, lightweight baseline with minimal optional passes and compact distill budgets. |
| `research` | Experimental/advanced algorithm suite (SA-IS, HDBSCAN, AP-TED, disjunctive, EXALG, CETD). |

#### Examples

```bash
eidos presets
eidos presets show resilient
eidos presets show strict --format json
eidos run --preset catalog listing.html --format table
eidos extract --preset strict --min-records 5 rules.json page.html
```

---

### `css` *(Lexbor builds only)*

Analyze external `.css` files, embedded `<style>` blocks, and inline `style="..."` attributes via Lexbor, group random/minified classes by property signature + HTML usage similarity, and match observed classes against a reference signature store. See [CSS Signatures & Canonicalization](/eidos/css/) for full details.

```text
eidos css analyze [options] [html1 ...]
eidos css match --signatures <sigs.json> [options] [html1 ...]
```

#### Options

| Option | Default | Description |
| --- | --- | --- |
| `--css <file>` | *(none)* | External CSS file (repeatable). |
| `--base-dir <dir>` | *(none)* | Base directory for local relative `<link rel="stylesheet">`. |
| `--resolve-links` | `false` | Resolve local relative `<link rel="stylesheet">` under `--base-dir`. |
| `--import`, `--signatures <file>` | *(none)* | Import reference signatures JSON (required for `match`). |
| `--export`, `-o <file>` | `stdout` | Export analyzed signatures JSON to `<file>`. |
| `--min-jaccard <float>` | `0.75` | Minimum property Jaccard similarity in `[0.0, 1.0]`. |
| `--max-hamming <n>` | `14` | Maximum HTML SimHash Hamming distance. |
| `--no-inline` | `false` | Ignore inline `style="..."` attributes. |
| `--no-minified` | `false` | Disable minified short-class detection. |
| `--format <json\|text>` | `json` | Output format (`json` or `text`). |
| `-h`, `--help` | — | Show `css`-specific help and exit with `0`. |

#### Examples

```bash
# Analyze CSS + HTML and save a reference signature store
eidos css analyze --css styles.css page1.html -o sigs.json

# Match a new page with rotated CSS-in-JS classes against the reference store
eidos css match --signatures sigs.json --css styles_v2.css page2.html
```

---

### `completions`

Print a shell tab-completion script for all `eidos` subcommands and flags.

```text
eidos completions <bash|zsh|fish>
```

#### Examples

```bash
eval "$(eidos completions bash)"
eval "$(eidos completions zsh)"
eidos completions fish | source
```

---

## Exit Codes

| Code | Meaning |
| --- | --- |
| `0` | Command succeeded (or `--help` / `--version` printed), and Exam Gates passed when `--diagnostics`/`--strict` is set |
| `1` | Invalid/missing arguments, unknown command/option, unreadable file, invalid JSON, or induction/extraction failure |
| `2` | Exam Gate failure on `extract --diagnostics` or `extract --strict` (drift, missing container, or required slot / type violation) |
