# CLI Reference

The `eidos` command-line tool exposes schema induction, extraction, template emission, and `xsel2` export over HTML files and standard input/output.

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
eidos help <fit|extract|template|export-xsel2>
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

> Also supported on `fit`: `--labeled-seed <slot_name=value>` (repeatable) to guide discovery and bind semantic slot names.
> Additional subcommands: `eidos bind --model <rules.json> --map <file|json> [-o out.json]` and `eidos distill <html_file|-> [--format html|json]`.

#### Examples

```bash
eidos extract --model rules.json page.html
curl -s https://example.com/catalog | eidos extract -m rules.json -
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
| `0` | Command succeeded (or `--help` / `--version` printed) |
| `1` | Invalid/missing arguments, unknown command/option, unreadable file, invalid JSON, or induction/extraction failure |
