include(${CMAKE_CURRENT_LIST_DIR}/CPM.cmake)

# ── Core Dependencies ────────────────────────────────────────────────────────
if(NOT TARGET lxml2-query AND NOT TARGET lxml2-query::core)
  CPMAddPackage(
    NAME lxml2_query
    GITHUB_REPOSITORY MateusGPe/lxml2-query
    GIT_TAG 3ea24cbcd7623ca0ad9795ab8600508cbb865af8
    GIT_SHALLOW TRUE
    SYSTEM ON
    OPTIONS
      "LXML2_QUERY_BACKEND ${LXML2_QUERY_BACKEND}"
      "LXML2_QUERY_XPATH3 OFF"
      "LXML2_QUERY_TESTS OFF")

  if(TARGET lxml2-query)
    # GCC 15+ no longer transitively provides <cstdint> in TagSelector.cpp.
    target_compile_options(lxml2-query PRIVATE
      $<$<CXX_COMPILER_ID:GNU,Clang>:-include cstdint>)
  endif()
endif()

if(NOT TARGET jsoncons)
  CPMAddPackage(
    NAME jsoncons
    GITHUB_REPOSITORY danielaparker/jsoncons
    GIT_TAG v1.0.0
    GIT_SHALLOW TRUE
    SYSTEM ON
    OPTIONS
      "JSONCONS_BUILD_TESTS OFF")
endif()

if(EIDOS_ENABLE_UTF8PROC AND NOT TARGET utf8proc)
  CPMAddPackage(
    NAME utf8proc
    GITHUB_REPOSITORY JuliaStrings/utf8proc
    GIT_TAG v2.10.0
    GIT_SHALLOW TRUE
    SYSTEM ON
    OPTIONS
      "UTF8PROC_ENABLE_TESTING OFF"
      "BUILD_SHARED_LIBS OFF")
endif()

if(EIDOS_ENABLE_RE2 AND NOT TARGET re2::re2 AND NOT TARGET re2)
  CPMAddPackage(
    NAME re2
    GITHUB_REPOSITORY google/re2
    GIT_TAG 2023-03-01
    GIT_SHALLOW TRUE
    SYSTEM ON
    OPTIONS
      "RE2_BUILD_TESTING OFF"
      "BUILD_SHARED_LIBS OFF")
endif()

if(EIDOS_BUILD_TESTS AND NOT EMSCRIPTEN)
  if(NOT TARGET Catch2::Catch2WithMain)
    CPMAddPackage(
      NAME Catch2
      GITHUB_REPOSITORY catchorg/Catch2
      GIT_TAG v3.16.1
      GIT_SHALLOW TRUE
      SYSTEM ON)
    list(APPEND CMAKE_MODULE_PATH ${Catch2_SOURCE_DIR}/extras)
  endif()
  include(Catch)
endif()

if(EIDOS_BUILD_PYTHON AND NOT EMSCRIPTEN)
  find_package(Python COMPONENTS Interpreter Development.Module REQUIRED)
  if(NOT TARGET nanobind)
    CPMAddPackage(
      NAME nanobind
      GITHUB_REPOSITORY wjakob/nanobind
      GIT_TAG v2.5.0
      GIT_SHALLOW TRUE
      SYSTEM ON)
  endif()
endif()
