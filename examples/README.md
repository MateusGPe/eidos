# Eidos Python Examples

## `scrape_books.py`

Scrapes paginated book listings from [`books.toscrape.com`](https://books.toscrape.com/) using Python's standard library (`urllib.request`) and uses Eidos to:

1. Induce a structured list template across training pages (`--train-pages`, default `1 2`) with `labeled_seeds`.
2. Optionally analyze linked stylesheets via `eidos.css_analyze()` (`--use-css`).
3. Persist the induced model to `rules.json` and emit a Jinja2 template (`template.j2`).
4. Reload `rules.json` via `eidos.load_rules()` and extract structured records with diagnostics from unseen pages (`--extract-pages`, default `3`).

### Running Locally

If `eidos` is installed in your Python environment:

```bash
python examples/scrape_books.py
```

Or using the local CMake Python build (`build-py/python`):

```powershell
$env:PYTHONPATH = "build-py/python"
python examples/scrape_books.py --out-dir examples/output --use-css
```

## `scrape_books_full_page.py`

Same target (`books.toscrape.com`), but fits Eidos with `enable_iterative_full_page=True` to export a full-page HTML template (`full_page_template.j2` or `.mustache`) preserving `<head>` metadata alongside spliced repeating regions (`{% for item in regions.<name> %}`), and extracts both page-level `records` and per-region items into `records.json`.

```powershell
$env:PYTHONPATH = "build-py/python"
python examples/scrape_books_full_page.py --out-dir examples/output_full_page --use-css
```

## `context_and_tuning.py`

Self-contained offline example (no network required) showing how to override Eidos's default runtime configuration and fine-tuning knobs:

1. **Isolated `eidos.Context`**: programmatic `set_list`, `add_list_item`, `set_map_entry`, `set_float`, `set_uint`, and `load_json(..., merge=True)` / `save_json()`.
2. **i18n & domain cues**: Portuguese (`pt-BR`: `R$`, `"Comprar agora"`, `"sem juros"`) and Japanese (`ja-JP`: `¥`/`円`, `"カートに入れる"`, `"ポイント"`) currencies, purchase cues (Aho-Corasick + RE2), and non-price number exclusions.
3. **Custom class, attribute, & value regexes**: generic/utility/non-semantic/transient/hashed CSS classes, analytics/plumbing attributes, `type_pattern_regexes`, slot naming maps, and CSS classifier heuristics.
4. **Pipeline tuning**: `FitConfig`, `DiagConfig`, and `DistillConfig` with a before-vs-after extraction comparison.

```powershell
$env:PYTHONPATH = "build-py/python"
python examples/context_and_tuning.py --out-dir examples/output_config
```

## `self_healing_pipeline.py`

Offline demonstration of `eidos.self_healing.SelfHealingPipeline` handling structural site drift (`V1_HTML` -> `V2_DRIFTED_HTML`) using deterministic fallback and a stubbed `LLMToolCaller` (`eidos_distill`, `eidos_fit`, `eidos_bind_slots`, `eidos_extract`).

```bash
python examples/self_healing_pipeline.py
```
