---
title: RuntimeContext & Heuristics
description: context.json schema, currency/purchase/transient-class configuration, custom SlotType regexes, and domain presets.
---

`RuntimeContext` (`eidos_context_t` in C, `eidos.Context` in Python) centralizes all runtime-configurable heuristics, i18n cues, regex filters, slot-naming maps, and CSS obfuscation classifier thresholds used by `fit` and `distill`.

When no explicit context is passed, Eidos uses the process-wide `eidos_global_context()` initialized with built-in defaults.

---

## Inspecting & Composing Contexts via CLI

Use `eidos context defaults` to inspect the full built-in JSON schema and `eidos context merge` to layer JSON overlays and inline overrides into a validated `context.json`:

```bash
# Dump built-in defaults to a file
eidos context defaults -o context.default.json

# Layer multiple JSON overlays + inline overrides left-to-right
eidos context merge \
  --context pt-br.json \
  --context-add currency_prefixes=CHF \
  --context-set type_inference_min_ratio=0.80 \
  --context-set 'tag_slot_names={"h1":"headline","h2":"subhead"}' \
  -o context.merged.json
```

All four context flags are also accepted directly by `eidos fit` and `eidos distill` and are applied in left-to-right command-line order:

| Flag | Behavior |
| --- | --- |
| `--context <file>` | Merge a JSON overlay (`merge = true`): only keys present in `<file>` replace their corresponding fields; omitted keys keep their current values. Repeatable. |
| `--context-replace <file>` | Replace the context from `<file>` (`merge = false`): omitted lists/maps are cleared while omitted scalar thresholds fall back to built-in defaults. Repeatable. |
| `--context-set <key=value>` | Override a single key. Lists, maps, and `type_pattern_regexes` take a JSON value; `default_slot_name` takes a raw or JSON string; numeric keys take a float or unsigned integer. |
| `--context-add <list_key=item>` | Append a single string `<item>` to any list key. |

---

## Schema Keys Reference

### Pack Selection (`toolkits` & `languages`)

Built-in CSS toolkit heuristics and natural-language cues are modularized into packs (see the [Toolkit & Language Packs](../packs/) manual). Selecting a subset of packs replaces only the base pack layer while preserving any custom additions or overrides applied via `--context-add`, `--context-set`, or `Context` APIs.

| Key | Type | Default | Description |
| --- | --- | --- | --- |
| `toolkits` | `string[]` | `["css_frameworks", "css_in_js", "core_web"]` | Active built-in CSS toolkit pack IDs (`eidos_pack_toolkit_id()` / `eidos.available_toolkits()`). |
| `languages` | `string[]` | `["en", "pt", "currency_global"]` | Active built-in language/locale pack IDs (opt-in packs `es`, `fr`, `de`, `ja`, `zh`, `ar` are also discoverable via `eidos_pack_language_id()` / `eidos.available_languages()`). |

### Currency, Locale & Type Inference

| Key | Type | Default | Description |
| --- | --- | --- | --- |
| `currency_prefixes` | `string[]` | Union of active `languages` (`en`, `pt`, `currency_global`: `$`, `€`, `£`, `¥`, `₹`, `R$`, `USD`, `EUR`, `GBP`, `BRL`, `JPY`, `CAD`, plus 60+ global glyphs & ISO 4217 codes) | Currency symbols/codes recognized during `CURRENCY` slot type inference and normalization. |
| `type_inference_min_ratio` | `float` | `0.70` | Minimum fraction of non-empty slot values in `[0.0, 1.0]` that must match a non-text `SlotType` (`NUMBER`, `CURRENCY`, `URL`, `ISO_DATE`, `CLASS_LIST`, `PHONE`, `EMAIL`, `QUANTITY`, `DURATION`, `BOOLEAN`, `PERCENTAGE`, `IP_ADDRESS`, `UUID`, `GEO_COORDS`) to infer that type. |
| `locale` | `string` | `"auto"` | Locale preset (`"auto"`, `"en-US"`, `"en-GB"`, `"pt-BR"`, `"de-DE"`, `"es-ES"`, `"it-IT"`, `"fr-FR"`, `"ja-JP"`) setting default numeric separators and `default_phone_country`. |
| `decimal_separator` | `string` | `"auto"` | Explicit decimal separator override (`"auto"`, `"."`, or `","`) for locale-aware numeric, currency, quantity, duration, and percentage parsing/normalization. |
| `thousands_separator` | `string` | `"auto"` | Explicit thousands separator override (`"auto"`, `","`, `"."`, or `" "` / `"space"`). |
| `default_phone_country` | `string` | `"US"` | Default ISO 3166-1 alpha-2 country code (e.g. `"US"`, `"BR"`, `"GB"`, `"DE"`, `"JP"`) used for national-format `PHONE` detection and E.164 normalization (auto-derived from `locale` unless explicitly overridden). |

### Language & Domain Semantic Cues

These lists and RE2 regexes guide semantic slot classification (`price`, `rating`, etc.) using compiled Aho-Corasick + RE2 matchers (`FilterMatcher`).

| Key | Type | Default | Description |
| --- | --- | --- | --- |
| `purchase_cues` | `string[]` | `["buy", "cart", "comprar", "checkout", "add to bag", "price", "shop"]` | Case-insensitive literal/substring cues indicating a purchase/price context. |
| `purchase_cue_regexes` | `string[]` | `[]` | Additional RE2 regex patterns for purchase/price cues. |
| `non_price_number_exclusions` | `string[]` | `["rating", "stars", "review", "count", "qty"]` | Case-insensitive literal/substring cues that prevent numeric values from being misclassified as prices. |
| `non_price_number_exclusion_regexes` | `string[]` | `[]` | Additional RE2 regex patterns for non-price number exclusions. |

### Slot Naming & Defaults

| Key | Type | Default | Description |
| --- | --- | --- | --- |
| `generic_classes` | `string[]` | `["card", "item", "row", "col", "wrapper", "container", "box", "inner", "flex", "grid", "block", "inline", "list", "entry", "post", "product", "rounded", "shadow", "border", "relative", "absolute", "hidden"]` | Generic structural/layout CSS classes skipped when deriving semantic slot names. |
| `utility_class_prefixes` | `string[]` | `["p-", "px-", "py-", "pt-", "pb-", "pl-", "pr-", "m-", "mx-", "my-", "mt-", "mb-", "ml-", "mr-", "w-", "h-", "gap-", "bg-"]` | Utility CSS class prefixes skipped during slot naming. |
| `non_semantic_class_prefixes` | `string[]` | `["gtm", "ga-", "ga_", "track", "js-", "tooltiptrig", "trigger", "dropdown", "is-", "has-", "clearfix"]` | Non-semantic class prefixes ignored by slot naming and structural fingerprinting. |
| `non_semantic_exact_classes` | `string[]` | `["logged-out", "logged-in", "notpremium", "displaynone"]` | Exact non-semantic class names ignored by slot naming and structural fingerprinting. |
| `non_semantic_class_regexes` | `string[]` | `[]` | Additional RE2 regexes for non-semantic classes. |
| `tag_slot_names` | `map<string, string>` | `{"a": "link", "dd": "detail", "dt": "term", "h1".."h6": "heading", "img": "image", "li": "item", "p": "description", "td": "cell", "th": "cell", "time": "date"}` | Fallback slot name mapping by HTML tag when no semantic class/seed name is available. |
| `type_slot_names` | `map<string, string>` | `{"CURRENCY": "price", "ISO_DATE": "date", "NUMBER": "number", "URL": "url"}` | Fallback slot name mapping by inferred `SlotType` (`TEXT`, `NUMBER`, `CURRENCY`, `URL`, `ISO_DATE`, `CLASS_LIST`, `PHONE`, `EMAIL`, `QUANTITY`, `DURATION`, `BOOLEAN`, `PERCENTAGE`, `IP_ADDRESS`, `UUID`, `GEO_COORDS`). |
| `default_slot_name` | `string` | `"slot"` | Base fallback slot name when neither tag nor type yields a name (disambiguated as `<name>_<idx>`). |

### Analytics & Plumbing Attributes

Filtered out during schema induction unless `--keep-all-attrs` (`keep_all_attrs = true`) is set.

| Key | Type | Default | Description |
| --- | --- | --- | --- |
| `plumbing_exact_attrs` | `string[]` | `["id", "class", "style", "tabindex", "role", "aria-hidden", "data-poster"]` | Exact HTML attribute names excluded as candidate slots. |
| `analytics_attr_prefixes` | `string[]` | `["data-gtm", "data-ga", "data-analytics", "data-track", "data-token", "data-entity", "data-label", "data-related", "data-action", "data-event", "data-click", "data-impression", "data-log", "gtm_", "ga_"]` | Attribute name prefixes excluded as analytics/telemetry plumbing. |
| `analytics_attr_regexes` | `string[]` | `[]` | Additional RE2 regexes matching analytics/plumbing attribute names. |

### Transient State & Hashed Class Filters

| Key | Type | Default | Description |
| --- | --- | --- | --- |
| `transient_state_classes` | `string[]` | `["logged-out", "logged-in", "active", "open", "loading", "clearfix", "notPremium"]` | Exact transient UI state classes stripped during fingerprinting/rule compilation. |
| `transient_state_class_prefixes` | `string[]` | `["is-", "has-", "js-"]` | Prefixes of transient UI state classes. |
| `transient_state_class_substrings` | `string[]` | `["modal", "blurred"]` | Substrings identifying transient UI state classes. |
| `transient_state_class_regexes` | `string[]` | `[]` | Additional RE2 regexes for transient UI state classes. |
| `hashed_class_regexes` | `string[]` | `[]` | Additional RE2 regexes for CSS-in-JS / hashed classes filtered when `ignore_hashed_classes = true`. |

### Extensible `SlotType` Pattern Regexes

| Key | Type | Default | Description |
| --- | --- | --- | --- |
| `type_pattern_regexes` | `map<string, string[]>` | `{}` | Map from any `SlotType` name (`"TEXT"`, `"NUMBER"`, `"CURRENCY"`, `"URL"`, `"ISO_DATE"`, `"CLASS_LIST"`, `"PHONE"`, `"EMAIL"`, `"QUANTITY"`, `"DURATION"`, `"BOOLEAN"`, `"PERCENTAGE"`, `"IP_ADDRESS"`, `"UUID"`, `"GEO_COORDS"`) to custom RE2 regexes that classify matching values into that type. |

### CSS Class Classifier Heuristics

Used by the built-in obfuscated/hashed class detector when `ignore_hashed_classes = true`.

| Key | Type | Default | Description |
| --- | --- | --- | --- |
| `css_short_semantic_tokens` | `string[]` | `["row", "col", "btn", ...]` | Short tokens (length ≤ `css_max_utility_length`) treated as semantic rather than minified/hashed. |
| `css_semantic_prefixes` | `string[]` | `["btn", "nav", "col-", ...]` | Prefixes treated as semantic CSS class names. |
| `css_hash_prefixes` | `string[]` | `["css-", "sc-", "jsx-", "emotion-", "styled-", "svelte-", "astro-", "jss", "makeStyles-", "data-v-"]` | Known CSS-in-JS / bundler hash class prefixes. |
| `css_semantic_bigrams` | `string[]` | `["th", "he", "in", ...]` | Two-letter English/CSS bigrams used to score pronounceability of class tokens. |
| `css_obfuscation_threshold` | `float` | `0.70` | Minimum obfuscation score in `[0.0, 1.0]` to classify a class token as hashed. |
| `css_min_hash_length` | `uint32` | `5` | Minimum token length for hash-class heuristics. |
| `css_max_utility_length` | `uint32` | `4` | Maximum length for short utility/semantic tokens. |

---

## Example: Japanese (`ja-JP`) E-Commerce Overlay

```json
{
  "currency_prefixes": ["¥", "￥", "JPY", "円"],
  "purchase_cues": ["購入", "カート", "注文", "価格"],
  "non_price_number_exclusions": ["レビュー", "評価", "件", "点"],
  "type_pattern_regexes": {
    "CURRENCY": ["^\\s*[¥￥]\\s*[0-9,]+\\s*$"]
  },
  "default_slot_name": "field"
}
```

Apply it on the CLI:

```bash
eidos fit jp_listing.html --context ja_jp.json -o rules.json
```
