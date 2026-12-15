# CLI Reference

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

Running `eidos` with no arguments prints the usage overview and exits with code `1`.

---

## Commands

### `help`

Display general help or detailed help for a specific subcommand.

```bash
eidos help
eidos help <fit|extract|bind|distill|template|export-xsel2|export-schema|inspect|css>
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
| `<html1> [html2 ...]` | *(required)* | One or more HTML file paths. Pass `-` to read HTML from `stdin`. |
| `-o`, `--output <file>` | `stdout` | Write the serialized `rules.json` model to `<file>` instead of `stdout`. |
| `--seed <str>` | *(none)* | AutoScraper-style wanted seed string to guide container/slot discovery. May be passed multiple times. |
| `--labeled-seed <k=v>` | *(none)* | Labeled seed (`slot_name=example_value`) to guide discovery and bind semantic slot names. May be passed multiple times. |
| `--similarity <float>` | `0.65` | Minimum structural similarity threshold in `[0.0, 1.0]` for clustering. |
| `--simhash-hamming <n>` | `12` | Maximum SimHash Hamming distance (in bits) for fuzzy structural matching. |
| `--min-entropy <float>` | `0.05` | Minimum normalized Shannon entropy in `[0.0, 1.0]` required to retain a dynamic slot; drops static boilerplate. |
| `--keep-hashed-classes` | `false` | Retain CSS-in-JS, CSS Module, and Tailwind arbitrary hash classes instead of filtering them out. |
| `--mode <mode>` | `auto` | Induction mode: `auto`, `list`, `page`, or `hybrid`. |
| `--top-k <n>` | `1` | Emit up to `N` repeating regions in the model. |
| `--all-regions` | `false` | Emit all high-confidence repeating regions (`top-k = 16`). |
| `--iterative-full-page`, `--full-page-refine` | `false` | Iteratively discover repeating regions while preserving `<head>` (`<title>`, `<meta>`) and page chrome, emitting a composed full-page template. |
| `--keep-all-attrs` | `false` | Retain analytics/plumbing attributes as candidate slots. |
| `--context <file>` | *(none)* | Load a `RuntimeContext` JSON override file for heuristics, cues, and filters. |
| `--css-canonicalize` | `false` | Enable CSS property-signature canonicalization (Lexbor builds only). |
| `--css <file>` | *(none)* | External `.css` file for canonicalization (repeatable; implies `--css-canonicalize`). |
| `--css-store <file>` | *(none)* | Pre-analyzed CSS signatures JSON store (implies `--css-canonicalize`). |
| `--css-base-dir <dir>` | *(none)* | Base directory for local `<link rel="stylesheet">` resolution (implies `--css-canonicalize`). |
| `--css-resolve-links` | `false` | Resolve local relative `<link rel="stylesheet">` under `--css-base-dir` (implies `--css-canonicalize`). |
| `-h`, `--help` | — | Show `fit`-specific help and exit with `0`. |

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
eidos extract --model <rules.json> <html_file|->
```

#### Arguments & Options

| Argument / Option | Default | Description |
| --- | --- | --- |
| `-m`, `--model <rules.json>` | *(required)* | Path to the induced rules JSON file. |
| `--diagnostics` | `false` | Include drift/health telemetry in JSON output and exit `2` on Exam Gate failure. |
| `--strict` | `false` | Enforce Exam Gates (exit `2` on failure) while keeping `{"records":[...]}` stdout. |
| `--normalize` | `false` | Normalize extracted values into typed JSON (numbers, currency objects, ISO dates, resolved URLs). |
| `--base-url <url>` | *(none)* | Base URL used to resolve relative links when `--normalize` is enabled. |
| `--css-canonicalize` | `false` | Enable CSS property-signature canonicalization during extraction (Lexbor builds only). |
| `--css <file>` | *(none)* | External `.css` file for canonicalization (repeatable; implies `--css-canonicalize`). |
| `--css-store <file>` | *(none)* | Reference CSS signatures JSON store (implies `--css-canonicalize`). |
| `--css-base-dir <dir>` | *(none)* | Base directory for local `<link rel="stylesheet">` resolution (implies `--css-canonicalize`). |
| `--css-resolve-links` | `false` | Resolve local relative `<link rel="stylesheet">` under `--css-base-dir` (implies `--css-canonicalize`). |
| `<html_file\|->` | *(required)* | Input HTML file path, or `-` to read HTML from `stdin`. |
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
eidos bind --model <rules.json> --map <file|json> [-o <out.json>]
```

#### Options

| Option | Default | Description |
| --- | --- | --- |
| `-m`, `--model <rules.json>` | *(required)* | Input rules JSON file. |
| `--map <file\|json>` | *(required)* | Mapping JSON string or path to a mapping JSON file. |
| `-o`, `--output <out.json>` | `stdout` | Write updated rules JSON to `<out.json>` instead of `stdout`. |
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
eidos distill <html_file|-> [options]
```

#### Arguments & Options

| Argument / Option | Default | Description |
| --- | --- | --- |
| `<html_file\|->` | *(required)* | Input HTML file path, or `-` to read HTML from `stdin`. |
| `--format <html\|json\|overlay-html>` | `html` | Output format (`html`, `json`, or `overlay-html`). |
| `--top-k <n>` | `3` | Maximum candidate containers to keep. |
| `--max-instances <n>` | `2` | Sample instances per repeating container. |
| `--max-text <n>` | `120` | Maximum characters per text node. |
| `--max-bytes <n>` | `16384` | Maximum output size in bytes. |
| `--keep-hashed-classes` | `false` | Retain CSS-in-JS / utility hash classes instead of filtering them out. |
| `--context <file>` | *(none)* | Load a `RuntimeContext` JSON override file. |
| `--css-canonicalize` | `false` | Enable CSS property-signature canonicalization (Lexbor builds only). |
| `--css <file>` | *(none)* | External `.css` file for canonicalization (repeatable; implies `--css-canonicalize`). |
| `--css-store <file>` | *(none)* | Pre-analyzed CSS signatures JSON store (implies `--css-canonicalize`). |
| `--css-base-dir <dir>` | *(none)* | Base directory for local `<link rel="stylesheet">` resolution (implies `--css-canonicalize`). |
| `--css-resolve-links` | `false` | Resolve local relative `<link rel="stylesheet">` under `--css-base-dir` (implies `--css-canonicalize`). |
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
eidos template --model <rules.json> [--dialect jinja2|mustache]
```

#### Options

| Option | Default | Description |
| --- | --- | --- |
| `-m`, `--model <rules.json>` | *(required)* | Path to the induced rules JSON file. |
| `--dialect <name>` | `jinja2` | Template syntax: `jinja2` or `mustache`. |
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
eidos export-xsel2 --model <rules.json>
```

#### Options

| Option | Default | Description |
| --- | --- | --- |
| `-m`, `--model <rules.json>` | *(required)* | Path to the induced rules JSON file. |
| `-h`, `--help` | — | Show `export-xsel2`-specific help and exit with `0`. |

#### Example

```bash
eidos export-xsel2 --model rules.json > scraper.xsel2
```

---

### `export-schema`

Compile the induced model schema into a JSON Schema (Draft 2020-12), Pydantic v2 `BaseModel`, or TypeScript interface.

```text
eidos export-schema --model <rules.json> [--format json-schema|pydantic|typescript]
```

#### Options

| Option | Default | Description |
| --- | --- | --- |
| `-m`, `--model <rules.json>` | *(required)* | Path to the induced rules JSON file. |
| `--format <name>` | `json-schema` | Output schema format: `json-schema`, `pydantic`, or `typescript` (alias: `ts`). |
| `-h`, `--help` | — | Show `export-schema`-specific help and exit with `0`. |

#### Examples

```bash
eidos export-schema --model rules.json --format json-schema > schema.json
eidos export-schema --model rules.json --format pydantic > models.py
eidos export-schema --model rules.json --format typescript > types.ts
```

---

### `inspect`

Render a visual HTML debug overlay highlighting the located container, record boundaries, SimHash outliers, and extracted slots for an HTML document.

```text
eidos inspect --model <rules.json> <html_file|->
```

#### Arguments & Options

| Argument / Option | Default | Description |
| --- | --- | --- |
| `-m`, `--model <rules.json>` | *(required)* | Path to the induced rules JSON file. |
| `<html_file\|->` | *(required)* | Input HTML file path, or `-` to read HTML from `stdin`. |
| `-h`, `--help` | — | Show `inspect`-specific help and exit with `0`. |

#### Example

```bash
eidos inspect --model rules.json page.html > overlay.html
```

---

### `css` *(Lexbor builds only)*

Analyze external `.css` files, embedded `<style>` blocks, and inline `style="..."` attributes via Lexbor, group random/minified classes by property signature + HTML usage similarity, and match observed classes against a reference signature store. See [CSS Signatures & Canonicalization](css.md) for full details.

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

## Exit Codes

| Code | Meaning |
| --- | --- |
| `0` | Command succeeded (or `--help` / `--version` printed), and Exam Gates passed when `--diagnostics`/`--strict` is set |
| `1` | Invalid/missing arguments, unknown command/option, unreadable file, invalid JSON, or induction/extraction failure |
| `2` | Exam Gate failure on `extract --diagnostics` or `extract --strict` (drift, missing container, or required slot / type violation) |
