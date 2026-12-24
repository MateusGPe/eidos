---
title: Architecture & Algorithms
description: Modular src/ layout, FlatDOM arena, Merkle/SimHash fingerprinting, MDR clustering, and STM alignment.
---

Eidos induces deterministic extraction schemas without LLMs or external runtime heuristics. The pipeline transforms raw HTML into a cache-friendly flat DOM arena, discovers repeating or cross-page structures, aligns their trees, classifies dynamic slots, and compiles portable extraction rules.

---

## Pipeline Overview

```mermaid
flowchart TD
    IN["HTML / lq_document_t"] --> S1["1. FlatDOM Ingestion (src/flat_dom.cpp)"]
    CSS["CSS / &lt;style&gt; / style=&quot;...&quot;"] --> CSSM["CSS Signatures &amp; Canonicalizer (src/css/)"]
    CSSM -.-> S1
    CTX["RuntimeContext (src/context/)"] -.-> S2
    CTX -.-> S5
    S1 --> S2["2. Structural Fingerprinting (src/fingerprint.cpp)"]
    S2 --> S2a["Bottom-up 64-bit Merkle hashes"]
    S2 --> S2b["64-bit SimHash structural shingles"]
    S2 --> S3["3. MDR Container Discovery (src/induction/mdr_cluster.cpp, suffix_array.cpp)"]
    S3 --> S3a["Suffix Array + Kasai's LCP array"]
    S3 --> S3b["Wrapper contraction, MinHash/LSH &amp; DBSCAN clustering"]
    S3 --> S3c["Seed/labeled-seed scoring + fit_mode (list/page/hybrid/auto)"]
    S3 --> S4["4. Simple Tree Matching (src/induction/aligner_stm.cpp)"]
    S4 --> S4a["Centroid selection, PTA &amp; weighted STM alignment"]
    S4 --> S5["5. Slot Classification (src/induction/classifier.cpp, slot_naming.cpp, slot_type_inference.cpp)"]
    S5 --> S5a["Normalized Shannon entropy pruning &amp; token-level LCS"]
    S5 --> S5b["Semantic type inference (15 SlotTypes: TEXT, NUMBER, CURRENCY, PHONE, EMAIL, ...)"]
    S5 --> S5c["Context propagation &amp; labeled-seed / unique slot naming"]
    S5 --> S6["6. Compilation, Evaluation &amp; Distillation"]
    S6 --> B1["Native Evaluator (src/eval/) -&gt; JSON records + Exam Gate diagnostics"]
    S6 --> B2["Template Emitter (src/rules/template_emitter.cpp) -&gt; Jinja2 / Mustache"]
    S6 --> B3["Rule Compiler (src/rules/rule_json.cpp, slot_binder.cpp, xsel2_exporter.cpp)"]
    S1 --> B4["DOM Distiller (src/distiller.cpp) -&gt; compact HTML / JSON digest"]
```

---

## Module Layout

| Directory | Responsibility |
| --- | --- |
| `include/` | Public C ABI (`eidos.h`, `eidos_css.h`) and C++20 headers (`eidos_css.hpp`, `eidos_lxq.hpp`) |
| `src/common/` | Low-level string/hex/JSON escaping, UTF-8 normalization (`utf8_text.cpp`), Aho-Corasick + RE2 `FilterMatcher`, phone country metadata (`phone_metadata.hpp`), DOM text primitives |
| `src/context/` | Thread-safe `RuntimeContext` and `CompiledContext` arena + JSON serialization |
| `src/induction/` | Suffix array, MDR clustering, STM alignment, slot classification, pattern detectors, slot naming & type inference, schema ops |
| `src/eval/` | Anchor locator, record extractor, value normalizer, Exam Gate diagnostics, visual HTML inspector |
| `src/rules/` | Versioned `rules.json` serialization, immutable slot binder, Jinja2/Mustache template emitter, JSON Schema/Pydantic/TypeScript exporter, `xsel2` exporter |
| `src/css/` | Lexbor CSS parser, class obfuscation classifier, property-signature clustering, HTML usage profiler, CSS C ABI |
| `src/api/` | C ABI boundary wrappers (`eidos_doc_api.cpp`, `eidos_model_api.cpp`, `eidos_distill_api.cpp`) |

---

## Stage Details

### 1. FlatDOM Arena (`src/flat_dom.hpp`, `src/flat_dom.cpp`)
`ingest_document` performs a single-pass iterative pre-order traversal over an `lxml2-query` `Document` into contiguous vectors (`nodes`, `class_token_ids`, `attrs`) and a single `text_arena` string buffer, using `StringInterner` for tag and attribute names. This avoids pointer chasing during clustering and alignment.

### 2. Fingerprinting (`src/fingerprint.hpp`, `src/fingerprint.cpp`)
- **`compute_merkle_hashes`**: Computes bottom-up 64-bit structural hashes in $O(N)$ for exact subtree equality.
- **`compute_simhashes`**: Computes 64-bit SimHash signatures over structural shingles so near-duplicate nodes (e.g., cards with optional badges) remain within a small Hamming distance.
- **`is_hashed_class`**: Detects generated CSS-in-JS, CSS Module, and Tailwind arbitrary tokens so volatile class names do not break structural matching unless `ignore_hashed_classes` is `false`.

### 3. MDR Container Discovery (`src/mdr_cluster.hpp`, `src/induction/mdr_cluster.cpp`, `src/induction/suffix_array.cpp`, `src/induction/sais.cpp`, `src/induction/hdbscan_cluster.cpp`, `src/induction/exalg_trinity.cpp`)
`discover_records` builds a Suffix Array ($O(M \log M)$ by default, or linear $O(M)$ SA-IS via `enable_sais_suffix_array`) and Kasai's LCP array ($O(M)$) over node sequences to locate contiguous repeating patterns (with support for multi-node strides), with optional wrapper contraction (`enable_wrapper_contraction`), MinHash/LSH subtree shingling (`enable_minhash_lsh`), and SimHash Hamming DBSCAN (`enable_dbscan_clustering`) or HDBSCAN (`enable_hdbscan_clustering`) clustering.
- `fit_mode` controls discovery strategy: `AUTO` (detects repeating lists, falling back to document-root alignment when multiple detail pages are given), `LIST` (strictly repeating containers), `PAGE` (document-root alignment, with optional EXALG/Trinity multi-page chrome pruning via `enable_multipage_exalg_trinity`), or `HYBRID` (emits repeating regions up to `top_k_regions`).
- When `enable_iterative_full_page` is `true`, Eidos runs a mask-and-rehash iterative loop to discover repeating regions (allowing nav/chrome containers), preserves `<head>` (`<title>`, `<meta>`) and page chrome, performs `<html>`-rooted `PAGE` alignment, and binds `SchemaNode::region_ref` placeholders for full-page template composition.
- If `wanted_seeds` or `labeled_seeds` are provided, candidate containers containing seed strings are prioritized.

### 4. Tree Alignment (`src/aligner_stm.hpp`, `src/induction/aligner_stm.cpp`, `src/induction/apted_aligner.cpp`, `src/induction/disjunctive_aligner.cpp`, `src/induction/hungarian_matcher.cpp`)
`align_records` selects a centroid record and aligns all matched instances into a unified `SchemaNode` AST using allocation-free dynamic programming (`StmWorkspace`, `stm_match_score`), supporting Partial Tree Alignment (`enable_partial_tree_alignment`) and tag/attribute-weighted DP costs (`enable_weighted_stm`). Opt-in extensions handle harder structural variance: bounded AP-TED cross-depth alignment (`enable_apted_alignment`, `apted_max_nodes`), Hungarian unordered sibling matching (`enable_unordered_sibling_alignment`), and FiVaTech-style disjunctive `OR`/variant schemas (`enable_disjunctive_schemas`). It marks optional (`is_optional`) and repeating (`is_repeating`) subtrees and records observed texts, attributes, and class sets per node.

### 5. Slot Classification (`src/classifier.hpp`, `src/induction/classifier.cpp`, `src/induction/slot_naming.cpp`, `src/induction/slot_type_inference.cpp`)
`classify_schema` evaluates each `SchemaNode` using heuristics from `CompiledContext` (`RuntimeContext`):
- Computes normalized Shannon entropy in `[0.0, 1.0]` (`compute_normalized_entropy`) and prunes slots below `min_slot_entropy` as static boilerplate.
- Optionally splits mixed static/dynamic text nodes into intra-node micro-slots via token-level LCS (`enable_token_lcs`).
- Infers a semantic `SlotType` (`TEXT`, `NUMBER`, `CURRENCY`, `URL`, `ISO_DATE`, `CLASS_LIST`, `PHONE`, `EMAIL`, `QUANTITY`, `DURATION`, `BOOLEAN`, `PERCENTAGE`, `IP_ADDRESS`, `UUID`, `GEO_COORDS`) via configurable majority vote (`type_inference_min_ratio`, default `0.70`) and extensible `type_pattern_regexes`, with optional sibling semantic context propagation (`enable_context_propagation`).
- Assigns unique, human-readable slot names, honoring `labeled_seeds` and `RuntimeContext` naming maps/filters.

### 6. Native Evaluation, Persistence, Export & Distillation
- **Native Evaluator (`src/eval/anchor_locator.cpp`, `src/eval/robust_locator.cpp`, `src/eval/record_extractor.cpp`, `src/eval/value_normalizer.cpp`, `src/eval/diagnostics.cpp`, `src/eval/inspector.cpp`, `src/ahocorasick.hpp`)**: Locates the container via `ContainerSpec` (tag, static classes/attrs, `AnchorStep` chain, optional bottom-up landmark anchoring with Aho-Corasick, and optional Robula+/Montoto robust locators via `enable_robust_locators`) and walks the `SchemaNode` tree (with optional Hungarian bipartite slot matching via `enable_bipartite_slot_matching`) to emit `{"records": [...]}` (with optional locale-aware typed value and URL normalization via `value_normalizer.cpp`, including E.164 phone numbers, `{value, unit}` quantities, durations in seconds, booleans, percentages, `{lat, lon}` geo coordinates, emails, and UUIDs). `eidos_extract_*_with_diag` computes container health, SimHash drift, per-slot fill rate/type conformance, cardinality delta, and deterministic Exam Gate verdicts (`healthy`, `failed_gates`), while `eidos_inspect_*` renders a visual HTML debug overlay.
- **Rule Compiler (`src/rules/rule_json.cpp`, `src/rules/slot_binder.cpp`, `src/rules/schema_exporter.cpp`, `src/rules/selector_exporter.cpp`, `src/rules/xsel2_exporter.cpp`)**: Serializes/deserializes `CompiledModel` to versioned `rules.json` (`version_hash`, `parent_version`), supports immutable slot rebinding (`eidos_bind_slots`), compiles schemas to JSON Schema / Pydantic / TypeScript (`eidos_export_schema`), exports stable CSS/XPath selectors (`eidos_export_selectors`), and exports runnable `xsel2` DSL pipelines.
- **Template Emitter (`src/rules/template_emitter.cpp`)**: Renders the `SchemaNode` AST as a reduced Jinja2 or Mustache HTML template (splicing `regions.<name>` loops in-place for `region_ref` nodes when `enable_iterative_full_page` is enabled).
- **DOM Distiller (`src/distiller.hpp`, `src/distiller.cpp`, `src/common/cetd_scorer.cpp`)**: Strips `<script>`, `<style>`, `<svg>`, comments, and hashed classes, collapsing repeating containers into a compact HTML or JSON candidate digest (`eidos_distill_html` / `eidos_distill_tree`), with optional Composite Text Density (CETD) visual-block boilerplate pruning (`enable_cetd_boilerplate_removal`).
- **CSS Canonicalization (`src/css/`)**: Optional Lexbor-backed pipeline that groups obfuscated/minified classes by CSS property signature + HTML usage and maps them to stable `eidos-css:<group_id>` tokens prior to fingerprinting (see [CSS Signatures & Canonicalization](/eidos/css/)).

---

## Tuning Guide

| Parameter | Default | When to Adjust |
| --- | --- | --- |
| `similarity_threshold` | `0.65` | Lower (e.g. `0.50`) for highly heterogeneous cards with many optional fields; raise (e.g. `0.80`) to reject noisy siblings. |
| `simhash_max_hamming` | `12` | Increase (e.g. `16`) if records vary noticeably in depth/optional children; decrease (e.g. `6`–`8`) for strict structural matching. |
| `min_slot_entropy` | `0.05` | Set to `0.0` when fitting only 2 detail pages where a dynamic field might have identical values in both examples. |
| `ignore_hashed_classes` | `true` | Set to `false` (`--keep-hashed-classes`) only if class names are deterministic semantic identifiers that look like hashes. |
| `wanted_seeds` | `[]` | Supply 1–3 known text values from a target record when a page has multiple competing lists (e.g. nav menus vs. product grids). |
| `labeled_seeds` | `[]` | Supply `slot_name -> values` pairs (`--labeled-seed <k=v>`) to steer container discovery and bind semantic slot names during `fit`. |
| `fit_mode` | `AUTO` | Set `--mode page` for multi-page detail templates, `--mode list` for strict repeating lists, or `--mode hybrid` with `top_k_regions` (`--top-k` / `--all-regions`) for multi-region pages. |
| `context` | `NULL` | Pass a custom `eidos_context_t` (`--context <file>`) to override currency prefixes, purchase cues, slot naming maps, or attribute/class filters at runtime. |
| `enable_css_canonicalization` | `false` | Enable CSS property-signature canonicalization (`--css-canonicalize` / `--css` / `--css-store`) to stabilize extraction when CSS-in-JS or minified class names rotate. |
| `enable_iterative_full_page` | `false` | Enable `--iterative-full-page` mode to preserve `<head>`/`<meta>` and page chrome while splicing discovered repeating regions into a full-page template. |
| `deduplicate_text_mirror_attrs` | `true` | Skip attribute slots (e.g., `title`, `aria-label`) whose observed values are 100% identical to the element's own text content. |
| `enable_*` flags | `true` | Default-on feature gates on `eidos_config_t` (`enable_wrapper_contraction`, `enable_dbscan_clustering`, `enable_token_lcs`, `enable_partial_tree_alignment`, `enable_minhash_lsh`, `enable_weighted_stm`, `enable_landmark_anchoring`, `enable_context_propagation`) can be set to `false` to disable individual pipeline stages. |
| `enable_apted_alignment` / `apted_max_nodes` | `false` / `512` | Enable bounded AP-TED (`--apted`) when slots sit at different depths across instances (e.g. extra promo wrappers). |
| `enable_disjunctive_schemas` | `false` | Enable FiVaTech disjunctive (`OR`) schema induction (`--disjunctive`) for feeds mixing distinct card layouts. |
| `enable_unordered_sibling_alignment` | `false` | Enable Hungarian unordered sibling matching (`--unordered-siblings`) when child elements reorder across records. |
| `enable_robust_locators` | `false` | Synthesize Robula+ / Montoto robust container locators (`--robust-locators`) to survive wrapper/class/tag drift. |
| `enable_bipartite_slot_matching` | `false` | Enable Hungarian bipartite slot matching (`--bipartite-slot-matching`) at `fit` or `extract` time to recover slots under DOM mutations. |
| `enable_sais_suffix_array` / `enable_hdbscan_clustering` | `false` | Use linear $O(N)$ SA-IS suffix array (`--sais`) and HDBSCAN SimHash clustering (`--hdbscan`) for repeating-region discovery. |
| `enable_multipage_exalg_trinity` | `false` | Enable EXALG / Trinity multi-page chrome pruning (`--exalg-trinity`) in `PAGE` mode. |
| `enable_cetd_boilerplate_removal` | `false` | Enable Composite Text Density (CETD) boilerplate pruning (`--cetd`) in `distill` or `fit` to strip link-heavy nav/footer chrome. |
