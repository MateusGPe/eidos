# Architecture & Algorithms

Eidos induces deterministic extraction schemas without LLMs or external runtime heuristics. The pipeline transforms raw HTML into a cache-friendly flat DOM arena, discovers repeating or cross-page structures, aligns their trees, classifies dynamic slots, and compiles portable extraction rules.

---

## Pipeline Overview

```mermaid
flowchart TD
    IN["HTML / lq_document_t"] --> S1["1. FlatDOM Ingestion (src/flat_dom.cpp)"]
    S1 --> S2["2. Structural Fingerprinting (src/fingerprint.cpp)"]
    S2 --> S2a["Bottom-up 64-bit Merkle hashes"]
    S2 --> S2b["64-bit SimHash structural shingles"]
    S2 --> S3["3. MDR Container Discovery (src/mdr_cluster.cpp)"]
    S3 --> S3a["Suffix Array + Kasai's LCP array"]
    S3 --> S3b["Wrapper contraction, MinHash/LSH & DBSCAN clustering"]
    S3 --> S3c["Seed/labeled-seed scoring (+ root fallback)"]
    S3 --> S4["4. Simple Tree Matching (src/aligner_stm.cpp)"]
    S4 --> S4a["Centroid selection, PTA & weighted STM alignment"]
    S4 --> S5["5. Slot Classification (src/classifier.cpp)"]
    S5 --> S5a["Normalized Shannon entropy pruning & token-level LCS"]
    S5 --> S5b["Semantic type inference (TEXT, NUMBER, CURRENCY, URL, ISO_DATE, CLASS_LIST)"]
    S5 --> S5c["Context propagation & labeled-seed / unique slot naming"]
    S5 --> S6["6. Compilation, Evaluation & Distillation"]
    S6 --> B1["Native Evaluator (src/evaluator.cpp) -> JSON records + Exam Gate diagnostics"]
    S6 --> B2["Template Emitter (src/template_emitter.cpp) -> Jinja2 / Mustache"]
    S6 --> B3["Rule Compiler (src/rule_compiler.cpp) -> versioned rules.json / xsel2 DSL"]
    S1 --> B4["DOM Distiller (src/distiller.cpp) -> compact HTML / JSON digest"]
```

---

## Stage Details

### 1. FlatDOM Arena (`src/flat_dom.hpp`, `src/flat_dom.cpp`)
`ingest_document` performs a single-pass iterative pre-order traversal over an `lxml2-query` `Document` into contiguous vectors (`nodes`, `class_token_ids`, `attrs`) and a single `text_arena` string buffer, using `StringInterner` for tag and attribute names. This avoids pointer chasing during clustering and alignment.

### 2. Fingerprinting (`src/fingerprint.hpp`, `src/fingerprint.cpp`)
- **`compute_merkle_hashes`**: Computes bottom-up 64-bit structural hashes in $O(N)$ for exact subtree equality.
- **`compute_simhashes`**: Computes 64-bit SimHash signatures over structural shingles so near-duplicate nodes (e.g., cards with optional badges) remain within a small Hamming distance.
- **`is_hashed_class`**: Detects generated CSS-in-JS, CSS Module, and Tailwind arbitrary tokens so volatile class names do not break structural matching unless `ignore_hashed_classes` is `false`.

### 3. MDR Container Discovery (`src/mdr_cluster.hpp`, `src/mdr_cluster.cpp`)
`discover_records` builds a Suffix Array ($O(M \log M)$) and Kasai's LCP array ($O(M)$) over node sequences to locate contiguous repeating patterns (with support for multi-node strides), with optional wrapper contraction (`enable_wrapper_contraction`), MinHash/LSH subtree shingling (`enable_minhash_lsh`), and SimHash Hamming DBSCAN clustering (`enable_dbscan_clustering`).
- If `wanted_seeds` or `labeled_seeds` are provided, candidate containers containing seed strings are prioritized.
- If no repeating container is found and multiple documents are provided, Eidos falls back to `is_doc_root_fallback = true` to align pages at the document root (ideal for detail pages).

### 4. Simple Tree Matching Alignment (`src/aligner_stm.hpp`, `src/aligner_stm.cpp`)
`align_records` selects a centroid record and aligns all matched instances into a unified `SchemaNode` AST using allocation-free dynamic programming (`StmWorkspace`, `stm_match_score`), supporting Partial Tree Alignment (`enable_partial_tree_alignment`) and tag/attribute-weighted DP costs (`enable_weighted_stm`). It marks optional (`is_optional`) and repeating (`is_repeating`) subtrees and records observed texts, attributes, and class sets per node.

### 5. Slot Classification (`src/classifier.hpp`, `src/classifier.cpp`)
`classify_schema` evaluates each `SchemaNode`:
- Computes normalized Shannon entropy in `[0.0, 1.0]` (`compute_normalized_entropy`) and prunes slots below `min_slot_entropy` as static boilerplate.
- Optionally splits mixed static/dynamic text nodes into intra-node micro-slots via token-level LCS (`enable_token_lcs`).
- Infers a semantic `SlotType` (`TEXT`, `NUMBER`, `CURRENCY`, `URL`, `ISO_DATE`, `CLASS_LIST`) via $\ge 70\%$ majority vote (`infer_slot_type`), with optional sibling semantic context propagation (`enable_context_propagation`).
- Assigns unique, human-readable slot names, honoring `labeled_seeds` when provided.

### 6. Native Evaluation, Persistence, Export & Distillation
- **Native Evaluator (`src/evaluator.cpp`, `src/ahocorasick.hpp`)**: Locates the container via `ContainerSpec` (tag, static classes/attrs, `AnchorStep` chain, and optional bottom-up landmark anchoring with Aho-Corasick) and walks the `SchemaNode` tree to emit `{"records": [...]}`. `eidos_extract_*_with_diag` also computes container health, SimHash drift, per-slot fill rate/type conformance, cardinality delta, and deterministic Exam Gate verdicts (`healthy`, `failed_gates`).
- **Rule Compiler (`src/rule_compiler.cpp`)**: Serializes/deserializes `CompiledModel` to versioned `rules.json` (`version_hash`, `parent_version`), supports immutable slot rebinding (`eidos_bind_slots`), and exports runnable `xsel2` DSL pipelines.
- **Template Emitter (`src/template_emitter.cpp`)**: Renders the `SchemaNode` AST as a reduced Jinja2 or Mustache HTML template.
- **DOM Distiller (`src/distiller.hpp`, `src/distiller.cpp`)**: Strips `<script>`, `<style>`, `<svg>`, comments, and hashed classes, collapsing repeating containers into a compact HTML or JSON candidate digest (`eidos_distill_html` / `eidos_distill_tree`).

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
| `enable_*` flags | `true` | Feature gates on `eidos_config_t` (`enable_wrapper_contraction`, `enable_dbscan_clustering`, `enable_token_lcs`, `enable_partial_tree_alignment`, `enable_minhash_lsh`, `enable_weighted_stm`, `enable_landmark_anchoring`, `enable_context_propagation`) can be set to `false` to disable individual pipeline stages. |
