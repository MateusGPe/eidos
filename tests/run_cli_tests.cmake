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
if(NOT out MATCHES "Usage:" OR NOT out MATCHES "Commands:")
  message(FATAL_ERROR "Expected Usage: and Commands: in --help output, got: ${out}")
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
if(NOT rc EQUAL 0 OR NOT out MATCHES "--simhash-hamming" OR NOT out MATCHES "Exit Codes:")
  message(FATAL_ERROR "eidos help fit failed (${rc}): ${out} ${err}")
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

file(REMOVE "${RULES_FILE}")
