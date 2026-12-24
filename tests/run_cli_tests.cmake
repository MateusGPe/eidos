if(NOT DEFINED EIDOS_BIN OR NOT DEFINED FIXTURES_DIR OR NOT DEFINED WORK_DIR)
  message(FATAL_ERROR "EIDOS_BIN, FIXTURES_DIR, and WORK_DIR must be defined")
endif()

set(RULES_FILE "${WORK_DIR}/cli_test_rules.json")
file(REMOVE "${RULES_FILE}")

# 1. --help, --version, and per-subcommand help
execute_process(
  COMMAND "${EIDOS_BIN}" --help
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "eidos --help failed with ${rc}: ${err}")
endif()
if(NOT out MATCHES "Usage:" OR NOT out MATCHES "Commands:" OR NOT out MATCHES "bind" OR NOT out MATCHES "distill")
  message(FATAL_ERROR "Expected Usage:, Commands:, bind, and distill in --help output, got: ${out}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" --version
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "^eidos [0-9]+\\.[0-9]+\\.[0-9]+")
  message(FATAL_ERROR "eidos --version failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" help fit
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "--simhash-hamming" OR NOT out MATCHES "--labeled-seed" OR NOT out MATCHES "Exit Codes:")
  message(FATAL_ERROR "eidos help fit failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" help bind
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "--map" OR NOT out MATCHES "Exit Codes:" OR NOT out MATCHES "Examples:")
  message(FATAL_ERROR "eidos help bind failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" distill --help
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "Arguments:" OR NOT out MATCHES "--top-k" OR NOT out MATCHES "--max-bytes" OR NOT out MATCHES "Exit Codes:" OR NOT out MATCHES "Examples:")
  message(FATAL_ERROR "eidos distill --help failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" extract --help
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "--model" OR NOT out MATCHES "Exit Codes:")
  message(FATAL_ERROR "eidos extract --help failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" help unknown-topic
  RESULT_VARIABLE rc
  OUTPUT_QUIET
  ERROR_QUIET
)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit code for unknown help topic")
endif()

# 2. fit -> rules.json
execute_process(
  COMMAND "${EIDOS_BIN}" fit "${FIXTURES_DIR}/01_ecommerce_cards_train.html" -o "${RULES_FILE}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT EXISTS "${RULES_FILE}")
  message(FATAL_ERROR "eidos fit failed (${rc}): ${err}")
endif()

# 3. extract -> JSON
execute_process(
  COMMAND "${EIDOS_BIN}" extract --model "${RULES_FILE}" "${FIXTURES_DIR}/01_ecommerce_cards_test.html"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "eidos extract failed (${rc}): ${err}")
endif()
if(NOT out MATCHES "Desktop DAC" OR NOT out MATCHES "\\$199\\.00")
  message(FATAL_ERROR "Unexpected extract JSON output: ${out}")
endif()

# 4. template jinja2 and mustache
execute_process(
  COMMAND "${EIDOS_BIN}" template --model "${RULES_FILE}" --dialect jinja2
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "\\{% for item in records %\\}")
  message(FATAL_ERROR "eidos template jinja2 failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" template --model "${RULES_FILE}" --dialect mustache
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "\\{\\{#records\\}\\}")
  message(FATAL_ERROR "eidos template mustache failed (${rc}): ${out} ${err}")
endif()

# 5. export-xsel2
execute_process(
  COMMAND "${EIDOS_BIN}" export-xsel2 --model "${RULES_FILE}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "Scraper\\(\\)")
  message(FATAL_ERROR "eidos export-xsel2 failed (${rc}): ${out} ${err}")
endif()

# 6. Error handling (non-zero exit codes)
execute_process(
  COMMAND "${EIDOS_BIN}" unknown-cmd
  RESULT_VARIABLE rc
  OUTPUT_QUIET
  ERROR_QUIET
)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit code for unknown subcommand")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" extract --model "${WORK_DIR}/nonexistent_model.json" "${FIXTURES_DIR}/01_ecommerce_cards_test.html"
  RESULT_VARIABLE rc
  OUTPUT_QUIET
  ERROR_QUIET
)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit code for missing model file")
endif()

# 7. New primitives: --labeled-seed, bind, extract --diagnostics / --strict (exit 2), distill
set(LABELED_RULES "${WORK_DIR}/cli_labeled_rules.json")
set(BOUND_RULES "${WORK_DIR}/cli_bound_rules.json")
set(MAP_FILE "${WORK_DIR}/cli_bind_map.json")
set(DRIFT_HTML "${WORK_DIR}/cli_drift.html")
file(WRITE "${MAP_FILE}" "{\"required\":[\"product_name\",\"cost\"]}")
file(WRITE "${DRIFT_HTML}" "<html><body><h1>404 Not Found</h1></body></html>")

execute_process(
  COMMAND "${EIDOS_BIN}" fit "${FIXTURES_DIR}/01_ecommerce_cards_train.html"
          --labeled-seed "product_name=Mechanical Keyboard"
          --labeled-seed "cost=\$129.00"
          -o "${LABELED_RULES}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT EXISTS "${LABELED_RULES}")
  message(FATAL_ERROR "eidos fit --labeled-seed failed (${rc}): ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" bind --model "${LABELED_RULES}" --map "${MAP_FILE}" -o "${BOUND_RULES}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT EXISTS "${BOUND_RULES}")
  message(FATAL_ERROR "eidos bind failed (${rc}): ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" extract --model "${BOUND_RULES}" --diagnostics "${FIXTURES_DIR}/01_ecommerce_cards_test.html"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "\"healthy\":true" OR NOT out MATCHES "\"product_name\"")
  message(FATAL_ERROR "eidos extract --diagnostics (healthy) failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" bind -m "${LABELED_RULES}" --map "{\"rename\":{\"product_name\":\"item_name\"}}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "\"item_name\"")
  message(FATAL_ERROR "eidos bind inline --map to stdout failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" extract --model "${BOUND_RULES}" --strict "${FIXTURES_DIR}/01_ecommerce_cards_test.html"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "^\\{\"records\":\\[")
  message(FATAL_ERROR "eidos extract --strict (healthy) failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" extract --model "${BOUND_RULES}" --diagnostics "${DRIFT_HTML}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 2 OR NOT out MATCHES "\"healthy\":false")
  message(FATAL_ERROR "eidos extract --diagnostics (drift) expected exit 2, got ${rc}: ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" extract --model "${BOUND_RULES}" --strict "${DRIFT_HTML}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 2 OR NOT out MATCHES "^\\{\"records\":\\[\\]\\}")
  message(FATAL_ERROR "eidos extract --strict (drift) expected exit 2 and records JSON, got ${rc}: ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" distill "${FIXTURES_DIR}/01_ecommerce_cards_train.html" --format json
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "\"mode\":\"candidates\"")
  message(FATAL_ERROR "eidos distill --format json failed (${rc}): ${out} ${err}")
endif()

set(CTX_JSON "${WORK_DIR}/cli_custom_ctx.json")
set(CTX_HTML "${WORK_DIR}/cli_custom_ctx.html")
file(WRITE "${CTX_JSON}" "{\"currency_prefixes\":[\"CHF\"],\"tag_slot_names\":{\"h1\":\"titel\"}}")
file(WRITE "${CTX_HTML}" "<ul><li><h1>Item A</h1><span class='p'>CHF 10.00</span></li><li><h1>Item B</h1><span class='p'>CHF 20.00</span></li></ul>")
execute_process(
  COMMAND "${EIDOS_BIN}" fit --context "${CTX_JSON}" "${CTX_HTML}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "\"titel\"" OR NOT out MATCHES "\"inferred_type\":2")
  message(FATAL_ERROR "eidos fit --context failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" distill "${FIXTURES_DIR}/01_ecommerce_cards_train.html"
          --format html --top-k 2 --max-instances 1 --max-text 60 --max-bytes 4096 --keep-hashed-classes
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "<")
  message(FATAL_ERROR "eidos distill --format html with options failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" distill - --format json
  INPUT_FILE "${FIXTURES_DIR}/01_ecommerce_cards_train.html"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "\"mode\":\"candidates\"")
  message(FATAL_ERROR "eidos distill stdin failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" distill "${FIXTURES_DIR}/01_ecommerce_cards_train.html" --format invalid
  RESULT_VARIABLE rc
  OUTPUT_QUIET
  ERROR_QUIET
)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit code for invalid --format")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" fit "${FIXTURES_DIR}/01_ecommerce_cards_train.html" --labeled-seed invalid_no_equals
  RESULT_VARIABLE rc
  OUTPUT_QUIET
  ERROR_QUIET
)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit code for malformed --labeled-seed")
endif()

if(HAS_CSS_SIGNATURES)
  set(CSS_FILE "${WORK_DIR}/cli_test.css")
  set(SIGS_FILE "${WORK_DIR}/cli_test_sigs.json")
  file(WRITE "${CSS_FILE}" ".sc-abc123 { display: flex; padding: 8px; }\n")

  execute_process(
    COMMAND "${EIDOS_BIN}" css analyze --css "${CSS_FILE}" --export "${SIGS_FILE}" "${FIXTURES_DIR}/03_css_in_js_hashes_train.html"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
  )
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "eidos css analyze failed (${rc}): ${err}")
  endif()

  execute_process(
    COMMAND "${EIDOS_BIN}" css match --signatures "${SIGS_FILE}" --css "${CSS_FILE}" "${FIXTURES_DIR}/03_css_in_js_hashes_test.html"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
  )
  if(NOT rc EQUAL 0 OR NOT out MATCHES "sc-abc123")
    message(FATAL_ERROR "eidos css match failed (${rc}): ${out} ${err}")
  endif()

  file(REMOVE "${CSS_FILE}" "${SIGS_FILE}")
endif()

# 8. RuntimeContext CLI: `eidos context defaults|merge`, repeatable --context, --context-replace, --context-set, --context-add
execute_process(
  COMMAND "${EIDOS_BIN}" help context
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "defaults" OR NOT out MATCHES "merge")
  message(FATAL_ERROR "eidos help context failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" context defaults
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "\"currency_prefixes\"" OR NOT out MATCHES "\"default_slot_name\":\"slot\"")
  message(FATAL_ERROR "eidos context defaults failed (${rc}): ${out} ${err}")
endif()

set(CTX_OVERLAY1 "${WORK_DIR}/cli_ctx_ov1.json")
set(CTX_OVERLAY2 "${WORK_DIR}/cli_ctx_ov2.json")
set(CTX_MERGED "${WORK_DIR}/cli_ctx_merged.json")
file(WRITE "${CTX_OVERLAY1}" "{\"currency_prefixes\":[\"CHF\"],\"tag_slot_names\":{\"h1\":\"titel\"}}")
file(WRITE "${CTX_OVERLAY2}" "{\"default_slot_name\":\"feld\"}")

execute_process(
  COMMAND "${EIDOS_BIN}" context merge
          --context "${CTX_OVERLAY1}"
          --context "${CTX_OVERLAY2}"
          --context-set "type_inference_min_ratio=0.85"
          --context-add "currency_prefixes=SEK"
          -o "${CTX_MERGED}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT EXISTS "${CTX_MERGED}")
  message(FATAL_ERROR "eidos context merge failed (${rc}): ${err}")
endif()
file(READ "${CTX_MERGED}" merged_json)
if(NOT merged_json MATCHES "\"CHF\"" OR NOT merged_json MATCHES "\"SEK\"" OR NOT merged_json MATCHES "\"titel\"" OR NOT merged_json MATCHES "\"feld\"")
  message(FATAL_ERROR "Unexpected merged context JSON: ${merged_json}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" context merge --context-replace "${CTX_OVERLAY2}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR out MATCHES "\"CHF\"" OR NOT out MATCHES "\"feld\"")
  message(FATAL_ERROR "eidos context merge --context-replace failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" context merge --context-set "unknown_key=123"
  RESULT_VARIABLE rc
  OUTPUT_QUIET
  ERROR_QUIET
)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit code for unknown --context-set key")
endif()

# 9. `fit` pipeline --no-* flags and --context-set / --context-add
execute_process(
  COMMAND "${EIDOS_BIN}" fit "${CTX_HTML}"
          --context "${CTX_OVERLAY1}"
          --context-set "default_slot_name=custom_slot"
          --context-add "currency_prefixes=NOK"
          --no-wrapper-contraction
          --no-dbscan
          --no-token-lcs
          --no-pta
          --no-minhash-lsh
          --no-weighted-stm
          --no-landmark-anchoring
          --no-context-propagation
          --no-dedup-mirror-attrs
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "\"titel\"")
  message(FATAL_ERROR "eidos fit with --no-* and --context-set failed (${rc}): ${out} ${err}")
endif()

# 10. `extract` eidos_diag_config_t flags
execute_process(
  COMMAND "${EIDOS_BIN}" extract --model "${BOUND_RULES}" --diagnostics
          --min-fill-rate 0.50 --min-type-conformance 0.50 --max-simhash-hamming 64 --min-records 100 --max-cardinality-drop 0.90
          "${FIXTURES_DIR}/01_ecommerce_cards_test.html"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 2 OR NOT out MATCHES "min_record_count")
  message(FATAL_ERROR "eidos extract --min-records 100 expected exit 2 with min_record_count, got ${rc}: ${out} ${err}")
endif()

# 11. `css_config` flags on fit / extract / distill / inspect
if(HAS_CSS_SIGNATURES)
  set(CSS_FILE2 "${WORK_DIR}/cli_test2.css")
  file(WRITE "${CSS_FILE2}" ".sc-abc123 { display: flex; padding: 8px; }\n")
  execute_process(
    COMMAND "${EIDOS_BIN}" inspect --model "${RULES_FILE}"
            --css-canonicalize --css "${CSS_FILE2}" --css-min-jaccard 0.70 --css-max-hamming 16 --css-no-inline --css-no-minified
            "${FIXTURES_DIR}/01_ecommerce_cards_test.html"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
  )
  if(NOT rc EQUAL 0 OR NOT out MATCHES "<html")
    message(FATAL_ERROR "eidos inspect with CSS options failed (${rc}): ${err}")
  endif()
  file(REMOVE "${CSS_FILE2}")
endif()

# 12. UX improvements: --flag=value, positional model, -o/--output, multi-file extract, formats, run, completions, typo hints
execute_process(
  COMMAND "${EIDOS_BIN}" extract "--model=${RULES_FILE}" --pretty "${FIXTURES_DIR}/01_ecommerce_cards_test.html"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "\"records\"" OR NOT out MATCHES "\n  ")
  message(FATAL_ERROR "eidos extract --model=... --pretty failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" extract "${RULES_FILE}" "${FIXTURES_DIR}/01_ecommerce_cards_test.html"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "Desktop DAC")
  message(FATAL_ERROR "eidos extract positional model failed (${rc}): ${out} ${err}")
endif()

set(OUT_EXTRACT "${WORK_DIR}/cli_extract_out.json")
execute_process(
  COMMAND "${EIDOS_BIN}" extract "${RULES_FILE}" "${FIXTURES_DIR}/01_ecommerce_cards_test.html" -o "${OUT_EXTRACT}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT EXISTS "${OUT_EXTRACT}")
  message(FATAL_ERROR "eidos extract -o failed (${rc}): ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" extract "${RULES_FILE}" "${FIXTURES_DIR}/01_ecommerce_cards_train.html" "${FIXTURES_DIR}/01_ecommerce_cards_test.html"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "\"file\"" OR NOT out MATCHES "01_ecommerce_cards_train.html" OR NOT out MATCHES "01_ecommerce_cards_test.html")
  message(FATAL_ERROR "eidos extract multi-file failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" extract "${RULES_FILE}" "${FIXTURES_DIR}/01_ecommerce_cards_test.html" --format=csv
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "Desktop DAC")
  message(FATAL_ERROR "eidos extract --format=csv failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" extract "${RULES_FILE}" "${FIXTURES_DIR}/01_ecommerce_cards_test.html" --format jsonl
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "Desktop DAC")
  message(FATAL_ERROR "eidos extract --format jsonl failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" extract "${RULES_FILE}" "${FIXTURES_DIR}/01_ecommerce_cards_test.html" --format table
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "Desktop DAC" OR NOT out MATCHES "\\|")
  message(FATAL_ERROR "eidos extract --format table failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" template "${RULES_FILE}" --dialect=mustache
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "\\{\\{#records\\}\\}")
  message(FATAL_ERROR "eidos template positional model failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" export-schema "${RULES_FILE}" --format=typescript
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "interface ")
  message(FATAL_ERROR "eidos export-schema positional model failed (${rc}): ${out} ${err}")
endif()

set(RUN_MODEL "${WORK_DIR}/cli_run_rules.json")
execute_process(
  COMMAND "${EIDOS_BIN}" run "${FIXTURES_DIR}/01_ecommerce_cards_train.html" --on "${FIXTURES_DIR}/01_ecommerce_cards_test.html" --save-model "${RUN_MODEL}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT EXISTS "${RUN_MODEL}" OR NOT out MATCHES "Desktop DAC")
  message(FATAL_ERROR "eidos run failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" fit --help-all
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "--no-wrapper-contraction")
  message(FATAL_ERROR "eidos fit --help-all failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" extrct
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(rc EQUAL 0 OR NOT err MATCHES "Did you mean 'extract'")
  message(FATAL_ERROR "Expected typo suggestion for 'extrct', got rc=${rc} err=${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" fit --similarity=abc "${FIXTURES_DIR}/01_ecommerce_cards_train.html"
  RESULT_VARIABLE rc
  OUTPUT_QUIET
  ERROR_QUIET
)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit code for invalid --similarity=abc")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" completions bash
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "_eidos_completions")
  message(FATAL_ERROR "eidos completions bash failed (${rc}): ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" completions zsh
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "#compdef eidos")
  message(FATAL_ERROR "eidos completions zsh failed (${rc}): ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" completions fish
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "complete -c eidos")
  message(FATAL_ERROR "eidos completions fish failed (${rc}): ${err}")
endif()

# Error / edge-case exit codes
execute_process(COMMAND "${EIDOS_BIN}" extract --format=bogus "${RULES_FILE}" "${FIXTURES_DIR}/01_ecommerce_cards_test.html" RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for extract --format=bogus")
endif()

execute_process(COMMAND "${EIDOS_BIN}" extract "${WORK_DIR}/nonexistent_rules.json" "${FIXTURES_DIR}/01_ecommerce_cards_test.html" RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for missing rules file")
endif()

execute_process(COMMAND "${EIDOS_BIN}" bind "${RULES_FILE}" --map "{bad" RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for invalid bind --map JSON")
endif()

execute_process(COMMAND "${EIDOS_BIN}" help bogus_topic RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for unknown help topic")
endif()

# Zero args, version flag, and far-unknown subcommand (no suggestion)
execute_process(COMMAND "${EIDOS_BIN}" RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for zero args")
endif()

execute_process(COMMAND "${EIDOS_BIN}" --version RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0 OR out STREQUAL "")
  message(FATAL_ERROR "eidos --version failed (${rc}): ${err}")
endif()

execute_process(COMMAND "${EIDOS_BIN}" zzzzzzzzzz RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(rc EQUAL 0 OR err MATCHES "Did you mean")
  message(FATAL_ERROR "Expected no suggestion for 'zzzzzzzzzz', got rc=${rc} err=${err}")
endif()

# Help topics across all subcommands
foreach(topic run fit extract bind distill template export-xsel2 export-schema inspect context css completions)
  execute_process(COMMAND "${EIDOS_BIN}" help "${topic}" RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
  if(NOT rc EQUAL 0 OR out STREQUAL "")
    message(FATAL_ERROR "eidos help ${topic} failed (${rc}): ${err}")
  endif()
endforeach()

# Completions invalid shell
execute_process(COMMAND "${EIDOS_BIN}" completions powershell RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for unsupported completions shell")
endif()

# Extract alternate formats: csv, ndjson
execute_process(
  COMMAND "${EIDOS_BIN}" extract "${RULES_FILE}" "${FIXTURES_DIR}/01_ecommerce_cards_test.html" --format csv
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "Desktop DAC")
  message(FATAL_ERROR "eidos extract --format csv failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" extract "${RULES_FILE}" "${FIXTURES_DIR}/01_ecommerce_cards_test.html" --format jsonl
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "Desktop DAC")
  message(FATAL_ERROR "eidos extract --format jsonl failed (${rc}): ${out} ${err}")
endif()

# Distill overlay-html format
execute_process(
  COMMAND "${EIDOS_BIN}" distill "${FIXTURES_DIR}/01_ecommerce_cards_test.html" --format overlay-html
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "Eidos MDR Distill Overlay")
  message(FATAL_ERROR "eidos distill --format overlay-html failed (${rc}): ${out} ${err}")
endif()

# Extra CLI branch coverage: css error/format flags
execute_process(COMMAND "${EIDOS_BIN}" css --help RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0 OR out STREQUAL "")
  message(FATAL_ERROR "eidos css --help failed (${rc})")
endif()
execute_process(COMMAND "${EIDOS_BIN}" css RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for bare 'eidos css'")
endif()
execute_process(COMMAND "${EIDOS_BIN}" css bogus RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for unknown 'eidos css' action")
endif()
execute_process(COMMAND "${EIDOS_BIN}" css analyze --min-jaccard bad RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for invalid --min-jaccard")
endif()
execute_process(COMMAND "${EIDOS_BIN}" css analyze --max-hamming 99 RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for invalid --max-hamming")
endif()
execute_process(COMMAND "${EIDOS_BIN}" css analyze --bogus-flag RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for unknown css flag")
endif()
execute_process(COMMAND "${EIDOS_BIN}" css analyze --css "${WORK_DIR}/missing.css" RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for missing CSS file")
endif()
execute_process(COMMAND "${EIDOS_BIN}" css analyze "${WORK_DIR}/missing.html" RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for missing HTML file in css analyze")
endif()
execute_process(COMMAND "${EIDOS_BIN}" css match RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for css match without --signatures")
endif()
execute_process(COMMAND "${EIDOS_BIN}" css match --signatures "${WORK_DIR}/missing_sigs.json" RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for missing signatures file")
endif()

if(HAS_CSS_SIGNATURES)
  set(CSS_COV_FILE "${WORK_DIR}/cli_cov.css")
  set(SIGS_BAD_FILE "${WORK_DIR}/cli_bad_sigs.json")
  file(WRITE "${CSS_COV_FILE}" ".a { color: red; padding: 4px; } .b { color: red; padding: 4px; }\n")
  file(WRITE "${SIGS_BAD_FILE}" "{not json")
  execute_process(COMMAND "${EIDOS_BIN}" css match --signatures "${SIGS_BAD_FILE}" "${FIXTURES_DIR}/01_ecommerce_cards_test.html" RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
  if(rc EQUAL 0)
    message(FATAL_ERROR "Expected non-zero exit for invalid signatures JSON")
  endif()
  execute_process(
    COMMAND "${EIDOS_BIN}" css analyze --base-dir "${WORK_DIR}" --resolve-links --min-jaccard 0.5 --max-hamming 8 --no-inline --no-minified --format text --css "${CSS_COV_FILE}" "${FIXTURES_DIR}/01_ecommerce_cards_test.html"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
  )
  if(NOT rc EQUAL 0 OR NOT out MATCHES "Signatures:")
    message(FATAL_ERROR "eidos css analyze --format text failed (${rc}): ${out} ${err}")
  endif()
  execute_process(
    COMMAND "${EIDOS_BIN}" css analyze --format json --css "${CSS_COV_FILE}" "${FIXTURES_DIR}/01_ecommerce_cards_test.html"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
  )
  if(NOT rc EQUAL 0 OR out STREQUAL "")
    message(FATAL_ERROR "eidos css analyze --format json stdout failed (${rc}): ${err}")
  endif()
  file(REMOVE "${CSS_COV_FILE}" "${SIGS_BAD_FILE}")
endif()

# Extra CLI branch coverage: extract flags (--compact, --normalize, --base-url, --quiet, --verbose, --)
execute_process(
  COMMAND "${EIDOS_BIN}" extract "${RULES_FILE}" --compact --normalize --base-url "https://example.com" --verbose --quiet -- "${FIXTURES_DIR}/01_ecommerce_cards_test.html"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "Desktop DAC")
  message(FATAL_ERROR "eidos extract extra flags failed (${rc}): ${out} ${err}")
endif()
execute_process(
  COMMAND "${EIDOS_BIN}" extract "${RULES_FILE}" --verbose "${FIXTURES_DIR}/01_ecommerce_cards_test.html"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT err MATCHES "Extracted")
  message(FATAL_ERROR "eidos extract --verbose failed (${rc}): ${err}")
endif()

# Extra CLI branch coverage: template/export-schema/export-xsel2/inspect/context/run errors & variants
execute_process(COMMAND "${EIDOS_BIN}" template "${RULES_FILE}" --dialect bogus RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for invalid template dialect")
endif()
execute_process(COMMAND "${EIDOS_BIN}" export-schema "${RULES_FILE}" --format pydantic RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0 OR NOT out MATCHES "BaseModel")
  message(FATAL_ERROR "eidos export-schema --format pydantic failed (${rc}): ${out} ${err}")
endif()
execute_process(COMMAND "${EIDOS_BIN}" export-schema "${RULES_FILE}" --format json-schema RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0 OR NOT out MATCHES "\\$schema")
  message(FATAL_ERROR "eidos export-schema --format json-schema failed (${rc}): ${out} ${err}")
endif()
execute_process(COMMAND "${EIDOS_BIN}" export-schema "${RULES_FILE}" --format bogus RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for invalid export-schema format")
endif()
execute_process(COMMAND "${EIDOS_BIN}" context bogus RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for unknown context subcommand")
endif()
execute_process(COMMAND "${EIDOS_BIN}" run "${FIXTURES_DIR}/01_ecommerce_cards_train.html" --on "${FIXTURES_DIR}/01_ecommerce_cards_test.html" --format csv RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0 OR NOT out MATCHES "Desktop DAC")
  message(FATAL_ERROR "eidos run --format csv failed (${rc}): ${out} ${err}")
endif()
execute_process(COMMAND "${EIDOS_BIN}" inspect "${RULES_FILE}" "${FIXTURES_DIR}/01_ecommerce_cards_test.html" --bogus-flag RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for unknown flag in eidos inspect")
endif()

# Presets command and --preset integration across pipeline commands
execute_process(
  COMMAND "${EIDOS_BIN}" presets
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "eidos presets failed (${rc}): ${err}")
endif()
foreach(pname default catalog article full-page resilient strict minimal research)
  if(NOT out MATCHES "${pname}")
    message(FATAL_ERROR "eidos presets output missing '${pname}': ${out}")
  endif()
endforeach()

execute_process(
  COMMAND "${EIDOS_BIN}" presets show catalog
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "catalog" OR NOT out MATCHES "--mode list")
  message(FATAL_ERROR "eidos presets show catalog failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" presets show resilient --format json
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "\"name\"[ ]*:[ ]*\"resilient\"" OR NOT out MATCHES "\"robust_locators\"[ ]*:[ ]*true")
  message(FATAL_ERROR "eidos presets show resilient --format json failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" presets show --format=json strict
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "\"name\"[ ]*:[ ]*\"strict\"" OR NOT out MATCHES "\"strict\"[ ]*:[ ]*true")
  message(FATAL_ERROR "eidos presets show --format=json strict failed (${rc}): ${out} ${err}")
endif()

execute_process(COMMAND "${EIDOS_BIN}" presets show bogus RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for unknown preset name in presets show")
endif()
execute_process(COMMAND "${EIDOS_BIN}" presets show RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for bare 'eidos presets show'")
endif()
execute_process(COMMAND "${EIDOS_BIN}" presets bogus RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for unknown 'eidos presets' action")
endif()
execute_process(COMMAND "${EIDOS_BIN}" help presets RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0 OR NOT out MATCHES "presets")
  message(FATAL_ERROR "eidos help presets failed (${rc}): ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" completions bash
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "presets")
  message(FATAL_ERROR "eidos completions bash missing presets")
endif()
execute_process(
  COMMAND "${EIDOS_BIN}" completions zsh
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "presets")
  message(FATAL_ERROR "eidos completions zsh missing presets")
endif()
execute_process(
  COMMAND "${EIDOS_BIN}" completions fish
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "presets")
  message(FATAL_ERROR "eidos completions fish missing presets")
endif()

# --preset on fit, run, extract, distill, inspect + override precedence
set(PRESET_RULES "${WORK_DIR}/preset_rules.json")
execute_process(
  COMMAND "${EIDOS_BIN}" fit --preset catalog "${FIXTURES_DIR}/01_ecommerce_cards_train.html" -o "${PRESET_RULES}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "eidos fit --preset catalog failed (${rc}): ${err}")
endif()

# Unknown preset fails cleanly on pipeline commands
foreach(cmd fit run distill)
  execute_process(
    COMMAND "${EIDOS_BIN}" "${cmd}" --preset bogus "${FIXTURES_DIR}/01_ecommerce_cards_train.html"
    RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET
  )
  if(rc EQUAL 0)
    message(FATAL_ERROR "Expected non-zero exit for ${cmd} --preset bogus")
  endif()
endforeach()
execute_process(
  COMMAND "${EIDOS_BIN}" extract --preset bogus "${RULES_FILE}" "${FIXTURES_DIR}/01_ecommerce_cards_test.html"
  RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET
)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for extract --preset bogus")
endif()
execute_process(
  COMMAND "${EIDOS_BIN}" inspect --preset bogus "${RULES_FILE}" "${FIXTURES_DIR}/01_ecommerce_cards_test.html"
  RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET
)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for inspect --preset bogus")
endif()

# Explicit CLI flags override preset regardless of argument order (pre-preset and post-preset)
execute_process(
  COMMAND "${EIDOS_BIN}" run --mode list --preset article "${FIXTURES_DIR}/01_ecommerce_cards_train.html" --on "${FIXTURES_DIR}/01_ecommerce_cards_test.html"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out_pre
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out_pre MATCHES "Desktop DAC")
  message(FATAL_ERROR "eidos run --mode list --preset article failed (${rc}): ${out_pre} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" run --preset article --mode list "${FIXTURES_DIR}/01_ecommerce_cards_train.html" --on "${FIXTURES_DIR}/01_ecommerce_cards_test.html"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out_post
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out_post STREQUAL "${out_pre}")
  message(FATAL_ERROR "eidos run preset override order mismatch: pre='${out_pre}' post='${out_post}'")
endif()

# extract, distill, inspect with presets (including resilient which enables CSS canonicalization when available)
execute_process(
  COMMAND "${EIDOS_BIN}" extract --preset strict "${PRESET_RULES}" "${FIXTURES_DIR}/01_ecommerce_cards_test.html"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 2 OR NOT out MATCHES "Desktop DAC")
  message(FATAL_ERROR "Expected eidos extract --preset strict to flag cardinality drop (rc=2), got rc=${rc}: ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" extract --preset strict --max-cardinality-drop 0.5 "${PRESET_RULES}" "${FIXTURES_DIR}/01_ecommerce_cards_test.html"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "Desktop DAC")
  message(FATAL_ERROR "eidos extract --preset strict --max-cardinality-drop 0.5 failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" extract --preset strict "${PRESET_RULES}" "${FIXTURES_DIR}/01_ecommerce_cards_train.html"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "eidos extract --preset strict on train fixture failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" extract --preset resilient "${PRESET_RULES}" "${FIXTURES_DIR}/01_ecommerce_cards_test.html"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "Desktop DAC")
  message(FATAL_ERROR "eidos extract --preset resilient failed (${rc}): ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" distill --preset minimal "${FIXTURES_DIR}/01_ecommerce_cards_test.html"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR out STREQUAL "")
  message(FATAL_ERROR "eidos distill --preset minimal failed (${rc}): ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" inspect --preset resilient "${PRESET_RULES}" "${FIXTURES_DIR}/01_ecommerce_cards_test.html"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR out STREQUAL "")
  message(FATAL_ERROR "eidos inspect --preset resilient failed (${rc}): ${err}")
endif()

# export-selectors with --preset, unknown preset, override precedence, and help text
execute_process(
  COMMAND "${EIDOS_BIN}" export-selectors --help
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out MATCHES "--preset")
  message(FATAL_ERROR "eidos export-selectors --help missing --preset: ${out} ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" export-selectors --preset bogus "${FIXTURES_DIR}/01_ecommerce_cards_train.html"
  RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET
)
if(rc EQUAL 0)
  message(FATAL_ERROR "Expected non-zero exit for export-selectors --preset bogus")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" export-selectors --preset catalog "${FIXTURES_DIR}/01_ecommerce_cards_train.html"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR out STREQUAL "")
  message(FATAL_ERROR "eidos export-selectors --preset catalog failed (${rc}): ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" export-selectors --mode list --preset article "${FIXTURES_DIR}/01_ecommerce_cards_train.html"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out_pre
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR out_pre STREQUAL "")
  message(FATAL_ERROR "eidos export-selectors --mode list --preset article failed (${rc}): ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" export-selectors --preset article --mode list "${FIXTURES_DIR}/01_ecommerce_cards_train.html"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out_post
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR NOT out_post STREQUAL "${out_pre}")
  message(FATAL_ERROR "eidos export-selectors preset override order mismatch: pre='${out_pre}' post='${out_post}'")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" export-selectors --preset resilient "${FIXTURES_DIR}/01_ecommerce_cards_train.html"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR out STREQUAL "")
  message(FATAL_ERROR "eidos export-selectors --preset resilient failed (${rc}): ${err}")
endif()

execute_process(
  COMMAND "${EIDOS_BIN}" export-selectors --preset catalog --model "${PRESET_RULES}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)
if(NOT rc EQUAL 0 OR out STREQUAL "")
  message(FATAL_ERROR "eidos export-selectors --preset catalog --model failed (${rc}): ${err}")
endif()

file(REMOVE "${RULES_FILE}" "${PRESET_RULES}" "${LABELED_RULES}" "${BOUND_RULES}" "${MAP_FILE}" "${DRIFT_HTML}" "${CTX_OVERLAY1}" "${CTX_OVERLAY2}" "${CTX_MERGED}" "${OUT_EXTRACT}" "${RUN_MODEL}")
