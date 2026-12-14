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
eidos help <fit|extract|bind|distill|template|export-xsel2>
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
| `-h`, `--help` | — | Show `fit`-specific help and exit with `0`. |

#### Examples

```bash
# Fit on a single listing page and save model
eidos fit listing.html -o rules.json

# Fit across multiple detail pages with seed guidance and zero-entropy retention
eidos fit detail1.html detail2.html --seed "In Stock" --min-entropy 0.0 -o detail_rules.json

# Fit from stdin
cat listing.html | eidos fit - -o rules.json
```

---

### `extract`

Apply a saved `rules.json` model to an HTML document and output extracted records as JSON (`{"records": [...]}`).

```text
eidos extract --model <rules.json> <html_file|->
```

#### Arguments & Options

| Argument / Option | Default | Description |
| --- | --- | --- |
| `-m`, `--model <rules.json>` | *(required)* | Path to the induced rules JSON file. |
| `--diagnostics` | `false` | Include drift/health telemetry in JSON output and exit `2` on Exam Gate failure. |
| `--strict` | `false` | Enforce Exam Gates (exit `2` on failure) while keeping `{"records":[...]}` stdout. |
| `<html_file\|->` | *(required)* | Input HTML file path, or `-` to read HTML from `stdin`. |
| `-h`, `--help` | — | Show `extract`-specific help and exit with `0`. |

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
| `--format <html\|json>` | `html` | Output format (`html` or `json`). |
| `--top-k <n>` | `3` | Maximum candidate containers to keep. |
| `--max-instances <n>` | `2` | Sample instances per repeating container. |
| `--max-text <n>` | `120` | Maximum characters per text node. |
| `--max-bytes <n>` | `16384` | Maximum output size in bytes. |
| `--keep-hashed-classes` | `false` | Retain CSS-in-JS / utility hash classes instead of filtering them out. |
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

## Exit Codes

| Code | Meaning |
| --- | --- |
| `0` | Command succeeded (or `--help` / `--version` printed), and Exam Gates passed when `--diagnostics`/`--strict` is set |
| `1` | Invalid/missing arguments, unknown command/option, unreadable file, invalid JSON, or induction/extraction failure |
| `2` | Exam Gate failure on `extract --diagnostics` or `extract --strict` (drift, missing container, or required slot / type violation) |
