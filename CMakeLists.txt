cmake_minimum_required(VERSION 3.24)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
  message(FATAL_ERROR "Do not build in-source. Use a separate build directory.")
endif()

# C++20 and nanobind aligned deallocation require macOS >= 10.13 (10.15 for full libc++ support).
if(CMAKE_OSX_DEPLOYMENT_TARGET AND CMAKE_OSX_DEPLOYMENT_TARGET VERSION_LESS "10.15")
  set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Minimum macOS deployment version" FORCE)
elseif(CMAKE_HOST_APPLE AND NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET AND NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Minimum macOS deployment version")
endif()

project(
  eidos
  VERSION 0.1.1
  DESCRIPTION "Deterministic HTML Template Induction & Structured Extraction Engine"
  LANGUAGES C CXX)

set(EIDOS_FULL_VERSION "${PROJECT_VERSION}-rc.1")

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
  src/api/fit_full_page.cpp
  src/api/fit_orchestrator.cpp
  src/common/cetd_scorer.cpp
  src/common/dom_text.cpp
  src/common/filter_matcher.cpp
  src/common/utf8_text.cpp
  src/packs/pack_registry.cpp
  src/context/runtime_context.cpp
  src/context/runtime_context_json.cpp
  src/css/class_classifier.cpp
  src/flat_dom.cpp
  src/fingerprint.cpp
  src/induction/aligner_stm.cpp
  src/induction/apted_aligner.cpp
  src/induction/classifier.cpp
  src/induction/disjunctive_aligner.cpp
  src/induction/exalg_trinity.cpp
  src/induction/hungarian_matcher.cpp
  src/induction/hdbscan_cluster.cpp
  src/induction/mdr_cluster.cpp
  src/induction/mdr_sibling_cluster.cpp
  src/induction/pattern_detectors.cpp
  src/induction/sais.cpp
  src/induction/schema_ops.cpp
  src/induction/slot_naming.cpp
  src/induction/slot_type_inference.cpp
  src/induction/suffix_array.cpp
  src/eval/anchor_locator.cpp
  src/eval/robust_locator.cpp
  src/eval/diagnostics.cpp
  src/eval/inspector.cpp
  src/eval/record_extractor.cpp
  src/eval/value_normalizer.cpp
  src/distiller.cpp
  src/rules/rule_json.cpp
  src/rules/schema_exporter.cpp
  src/rules/slot_binder.cpp
  src/rules/template_emitter.cpp
  src/rules/xsel2_exporter.cpp
)

if(EIDOS_ENABLE_CSS_SIGNATURES)
  list(APPEND EIDOS_CORE_SOURCES
    src/css/css_c_api.cpp
    src/css/css_clustering.cpp
    src/css/css_json.cpp
    src/css/css_parser.cpp
    src/css/css_rule_walker.cpp
    src/css/css_usage.cpp
    src/css/css_value_norm.cpp
  )
endif()

add_library(eidos STATIC ${EIDOS_CORE_SOURCES})
add_library(eidos::eidos ALIAS eidos)

if(EIDOS_ENABLE_CSS_SIGNATURES)
  target_compile_definitions(eidos PUBLIC EIDOS_HAS_CSS_SIGNATURES=1)
endif()
target_compile_definitions(eidos PUBLIC
  EIDOS_HAS_VALUE_NORMALIZATION=$<BOOL:${EIDOS_ENABLE_VALUE_NORMALIZATION}>
  EIDOS_HAS_SCHEMA_EXPORT=$<BOOL:${EIDOS_ENABLE_SCHEMA_EXPORT}>
  EIDOS_HAS_INSPECT_OVERLAY=$<BOOL:${EIDOS_ENABLE_INSPECT_OVERLAY}>
  EIDOS_PACK_CSS_FRAMEWORKS=$<BOOL:${EIDOS_ENABLE_PACK_CSS_FRAMEWORKS}>
  EIDOS_PACK_CSS_IN_JS=$<BOOL:${EIDOS_ENABLE_PACK_CSS_IN_JS}>
  EIDOS_PACK_CORE_WEB=$<BOOL:${EIDOS_ENABLE_PACK_CORE_WEB}>
  EIDOS_PACK_LANG_EN=$<BOOL:${EIDOS_ENABLE_PACK_LANG_EN}>
  EIDOS_PACK_LANG_PT=$<BOOL:${EIDOS_ENABLE_PACK_LANG_PT}>
  EIDOS_PACK_CURRENCY_GLOBAL=$<BOOL:${EIDOS_ENABLE_PACK_CURRENCY_GLOBAL}>
  EIDOS_PACK_LANG_ES=$<BOOL:${EIDOS_ENABLE_PACK_LANG_ES}>
  EIDOS_PACK_LANG_FR=$<BOOL:${EIDOS_ENABLE_PACK_LANG_FR}>
  EIDOS_PACK_LANG_DE=$<BOOL:${EIDOS_ENABLE_PACK_LANG_DE}>
  EIDOS_PACK_LANG_JA=$<BOOL:${EIDOS_ENABLE_PACK_LANG_JA}>
  EIDOS_PACK_LANG_ZH=$<BOOL:${EIDOS_ENABLE_PACK_LANG_ZH}>
  EIDOS_PACK_LANG_AR=$<BOOL:${EIDOS_ENABLE_PACK_LANG_AR}>
)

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
  add_library(eidos_css INTERFACE)
  add_library(eidos::css ALIAS eidos_css)
  target_link_libraries(eidos_css INTERFACE eidos)
endif()

if(EIDOS_BUILD_CLI AND NOT EMSCRIPTEN AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cli/main.cpp")
  add_executable(eidos_cli cli/main.cpp)
  set_target_properties(eidos_cli PROPERTIES OUTPUT_NAME "eidos")
  eidos_configure_target(eidos_cli)
  target_link_libraries(eidos_cli PRIVATE eidos)
  if(TARGET eidos_css)
    target_link_libraries(eidos_cli PRIVATE eidos_css)
  endif()
  target_compile_definitions(eidos_cli PRIVATE EIDOS_VERSION="${EIDOS_FULL_VERSION}")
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
  nanobind_add_module(_eidos_py bindings/python/eidos_py.cpp)
  eidos_configure_target(_eidos_py)
  target_link_libraries(_eidos_py PRIVATE eidos)
  set(_EIDOS_PY_PKG_DIR "${CMAKE_CURRENT_BINARY_DIR}/python/eidos")
  set_target_properties(_eidos_py PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY "${_EIDOS_PY_PKG_DIR}"
    RUNTIME_OUTPUT_DIRECTORY "${_EIDOS_PY_PKG_DIR}")
  if(MSVC)
    foreach(_cfg IN ITEMS Debug Release RelWithDebInfo MinSizeRel)
      string(TOUPPER "${_cfg}" _cfg_upper)
      set_target_properties(_eidos_py PROPERTIES
        "LIBRARY_OUTPUT_DIRECTORY_${_cfg_upper}" "${_EIDOS_PY_PKG_DIR}"
        "RUNTIME_OUTPUT_DIRECTORY_${_cfg_upper}" "${_EIDOS_PY_PKG_DIR}")
    endforeach()
  endif()
  add_custom_command(
    OUTPUT "${_EIDOS_PY_PKG_DIR}/__init__.py" "${_EIDOS_PY_PKG_DIR}/py.typed"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${_EIDOS_PY_PKG_DIR}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${CMAKE_CURRENT_SOURCE_DIR}/bindings/python/eidos/__init__.py"
      "${_EIDOS_PY_PKG_DIR}/__init__.py"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${CMAKE_CURRENT_SOURCE_DIR}/bindings/python/eidos/py.typed"
      "${_EIDOS_PY_PKG_DIR}/py.typed"
    DEPENDS
      "${CMAKE_CURRENT_SOURCE_DIR}/bindings/python/eidos/__init__.py"
      "${CMAKE_CURRENT_SOURCE_DIR}/bindings/python/eidos/py.typed")
  add_custom_target(_eidos_py_pkg ALL
    DEPENDS "${_EIDOS_PY_PKG_DIR}/__init__.py" "${_EIDOS_PY_PKG_DIR}/py.typed")
  set(_eidos_can_run_stubgen TRUE)
  if(CMAKE_CROSSCOMPILING)
    set(_eidos_can_run_stubgen FALSE)
  elseif(APPLE AND CMAKE_OSX_ARCHITECTURES)
    # macOS cross-arch builds (e.g. x86_64 on arm64) keep CMAKE_CROSSCOMPILING=FALSE,
    # but the host Python cannot dlopen a foreign-arch extension module for stubgen.
    list(FIND CMAKE_OSX_ARCHITECTURES "${CMAKE_HOST_SYSTEM_PROCESSOR}" _eidos_host_arch_idx)
    if(_eidos_host_arch_idx EQUAL -1)
      set(_eidos_can_run_stubgen FALSE)
    endif()
  endif()
  if(_eidos_can_run_stubgen)
    nanobind_add_stub(
      _eidos_py_stub
      MODULE _eidos_py
      OUTPUT "${_EIDOS_PY_PKG_DIR}/_eidos_py.pyi"
      PYTHON_PATH "${_EIDOS_PY_PKG_DIR}"
      DEPENDS _eidos_py)
    install(FILES "${_EIDOS_PY_PKG_DIR}/_eidos_py.pyi" DESTINATION eidos)
  endif()
  install(TARGETS _eidos_py LIBRARY DESTINATION eidos)
endif()

if(EIDOS_BUILD_TESTS AND NOT EMSCRIPTEN)
  enable_testing()
  add_subdirectory(tests)
endif()

if(EIDOS_SUPPRESS_THIRD_PARTY_WARNINGS)
  eidos_suppress_third_party_warnings()
endif()
