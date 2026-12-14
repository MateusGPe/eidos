cmake_minimum_required(VERSION 3.24)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
  message(FATAL_ERROR "Do not build in-source. Use a separate build directory.")
endif()

project(
  eidos
  VERSION 0.1.0
  DESCRIPTION "Deterministic HTML Template Induction & Structured Extraction Engine"
  LANGUAGES C CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
  set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
  set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
endif()

include(CTest)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(Options)
include(CompilerFlags)
include(Dependencies)

set(EIDOS_CORE_SOURCES
  src/api/eidos_distill_api.cpp
  src/api/eidos_doc_api.cpp
  src/api/eidos_model_api.cpp
  src/common/dom_text.cpp
  src/common/filter_matcher.cpp
  src/common/utf8_text.cpp
  src/context/runtime_context.cpp
  src/context/runtime_context_json.cpp
  src/css/class_classifier.cpp
  src/flat_dom.cpp
  src/fingerprint.cpp
  src/induction/aligner_stm.cpp
  src/induction/classifier.cpp
  src/induction/mdr_cluster.cpp
  src/induction/pattern_detectors.cpp
  src/induction/schema_ops.cpp
  src/induction/slot_naming.cpp
  src/induction/slot_type_inference.cpp
  src/induction/suffix_array.cpp
  src/eval/anchor_locator.cpp
  src/eval/diagnostics.cpp
  src/eval/record_extractor.cpp
  src/distiller.cpp
  src/rules/rule_json.cpp
  src/rules/slot_binder.cpp
  src/rules/template_emitter.cpp
  src/rules/xsel2_exporter.cpp
)

add_library(eidos STATIC ${EIDOS_CORE_SOURCES})
add_library(eidos::eidos ALIAS eidos)

eidos_configure_target(eidos SCOPE PUBLIC)
target_include_directories(eidos
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
)

if(TARGET lxml2-query)
  target_link_libraries(eidos PUBLIC lxml2-query)
elseif(TARGET lxml2-query::core)
  target_link_libraries(eidos PUBLIC lxml2-query::core)
endif()

if(TARGET jsoncons)
  target_link_libraries(eidos PRIVATE jsoncons)
endif()

if(EIDOS_ENABLE_UTF8PROC AND TARGET utf8proc)
  target_link_libraries(eidos PRIVATE utf8proc)
  target_compile_definitions(eidos PUBLIC EIDOS_HAS_UTF8PROC=1)
else()
  target_compile_definitions(eidos PUBLIC EIDOS_HAS_UTF8PROC=0)
endif()

if(EIDOS_ENABLE_RE2 AND TARGET re2::re2)
  target_link_libraries(eidos PRIVATE re2::re2)
  target_compile_definitions(eidos PUBLIC EIDOS_HAS_RE2=1)
elseif(EIDOS_ENABLE_RE2 AND TARGET re2)
  target_link_libraries(eidos PRIVATE re2)
  target_compile_definitions(eidos PUBLIC EIDOS_HAS_RE2=1)
else()
  target_compile_definitions(eidos PUBLIC EIDOS_HAS_RE2=0)
endif()

if(EIDOS_ENABLE_CSS_SIGNATURES)
  set(EIDOS_CSS_SOURCES
    src/css/css_c_api.cpp
    src/css/css_clustering.cpp
    src/css/css_json.cpp
    src/css/css_parser.cpp
    src/css/css_usage.cpp
  )
  add_library(eidos_css STATIC ${EIDOS_CSS_SOURCES})
  add_library(eidos::css ALIAS eidos_css)
  eidos_configure_target(eidos_css SCOPE PUBLIC)
  target_link_libraries(eidos_css PUBLIC eidos)
  if(TARGET jsoncons)
    target_link_libraries(eidos_css PRIVATE jsoncons)
  endif()
  target_compile_definitions(eidos_css PUBLIC EIDOS_HAS_CSS_SIGNATURES=1)
endif()

if(EIDOS_BUILD_CLI AND NOT EMSCRIPTEN AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cli/main.cpp")
  add_executable(eidos_cli cli/main.cpp)
  set_target_properties(eidos_cli PROPERTIES OUTPUT_NAME "eidos")
  eidos_configure_target(eidos_cli)
  target_link_libraries(eidos_cli PRIVATE eidos)
  if(TARGET eidos_css)
    target_link_libraries(eidos_cli PRIVATE eidos_css)
  endif()
  target_compile_definitions(eidos_cli PRIVATE EIDOS_VERSION="${PROJECT_VERSION}")
endif()

if(EIDOS_BUILD_BENCHMARKS AND NOT EMSCRIPTEN AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/benchmarks/bench_eidos.cpp")
  add_executable(eidos_bench benchmarks/bench_eidos.cpp)
  eidos_configure_target(eidos_bench)
  target_link_libraries(eidos_bench PRIVATE eidos)
  if(WIN32)
    target_link_libraries(eidos_bench PRIVATE psapi)
  endif()
endif()

if(EIDOS_BUILD_WASM AND EMSCRIPTEN AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/bindings/wasm/eidos_wasm.cpp")
  add_executable(eidos_wasm bindings/wasm/eidos_wasm.cpp)
  eidos_configure_target(eidos_wasm)
  target_link_libraries(eidos_wasm PRIVATE eidos)
  target_link_options(eidos_wasm PRIVATE "--bind" "-sMODULARIZE=1" "-sEXPORT_NAME=createEidosModule")
endif()

if(EIDOS_BUILD_PYTHON AND NOT EMSCRIPTEN AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/bindings/python/eidos_py.cpp")
  nanobind_add_module(eidos_py bindings/python/eidos_py.cpp)
  eidos_configure_target(eidos_py)
  target_link_libraries(eidos_py PRIVATE eidos)
endif()

if(EIDOS_BUILD_TESTS AND NOT EMSCRIPTEN)
  enable_testing()
  add_subdirectory(tests)
endif()

if(EIDOS_SUPPRESS_THIRD_PARTY_WARNINGS)
  eidos_suppress_third_party_warnings()
endif()
