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

file(REMOVE "${RULES_FILE}" "${LABELED_RULES}" "${BOUND_RULES}" "${MAP_FILE}" "${DRIFT_HTML}")
