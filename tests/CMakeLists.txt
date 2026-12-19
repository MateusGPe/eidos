add_executable(eidos_c_abi_test test_c_abi.c)
eidos_configure_c_target(eidos_c_abi_test)
target_link_libraries(eidos_c_abi_test PRIVATE eidos)
if(TARGET eidos_css)
  target_link_libraries(eidos_c_abi_test PRIVATE eidos_css)
endif()
add_test(NAME eidos_c_abi COMMAND eidos_c_abi_test)

file(GLOB EIDOS_CPP_TEST_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/test_*.cpp")

add_executable(eidos_tests ${EIDOS_CPP_TEST_SOURCES})
eidos_configure_target(eidos_tests)
target_link_libraries(eidos_tests PRIVATE eidos Catch2::Catch2WithMain jsoncons)
if(TARGET eidos_css)
  target_link_libraries(eidos_tests PRIVATE eidos_css)
endif()
target_compile_definitions(eidos_tests PRIVATE
  EIDOS_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")

catch_discover_tests(eidos_tests)

if(TARGET eidos_cli)
  set(_CLI_CSS_ARG "-DHAS_CSS_SIGNATURES=0")
  if(TARGET eidos_css)
    set(_CLI_CSS_ARG "-DHAS_CSS_SIGNATURES=1")
  endif()
  add_test(
    NAME eidos_cli_integration
    COMMAND ${CMAKE_COMMAND}
      -DEIDOS_BIN=$<TARGET_FILE:eidos_cli>
      -DFIXTURES_DIR=${CMAKE_CURRENT_SOURCE_DIR}/fixtures
      -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}
      ${_CLI_CSS_ARG}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/run_cli_tests.cmake)
endif()

if(EIDOS_BUILD_FUZZERS)
  add_subdirectory(fuzz)
endif()

if(TARGET _eidos_py AND DEFINED Python_EXECUTABLE)
  execute_process(
    COMMAND "${Python_EXECUTABLE}" -c "import pytest"
    RESULT_VARIABLE _EIDOS_PYTEST_RC
    OUTPUT_QUIET
    ERROR_QUIET)
  if(_EIDOS_PYTEST_RC EQUAL 0)
    add_test(
      NAME eidos_python_tests
      COMMAND "${Python_EXECUTABLE}" -m pytest -v "${CMAKE_SOURCE_DIR}/bindings/python/tests/test_eidos_py.py")
    set_tests_properties(eidos_python_tests PROPERTIES
      ENVIRONMENT "PYTHONPATH=${CMAKE_BINARY_DIR}/python")
  endif()
endif()
