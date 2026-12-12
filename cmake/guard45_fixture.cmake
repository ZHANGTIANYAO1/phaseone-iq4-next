# Each invocation uses a new directory under the test build tree. Keep it
# for inspection. The executables inject faults and replace fixture files.
cmake_minimum_required(VERSION 3.16)
if(NOT DEFINED TEST_PROGRAM OR NOT EXISTS "${TEST_PROGRAM}")
  message(FATAL_ERROR "Missing guard test executable")
endif()
get_filename_component(root "${CMAKE_CURRENT_BINARY_DIR}" REALPATH)
string(RANDOM LENGTH 20 token)
set(tmp "${root}/guard45-${token}")
if(EXISTS "${tmp}" OR IS_SYMLINK "${tmp}")
  message(FATAL_ERROR "Fixture directory already exists")
endif()
file(MAKE_DIRECTORY "${tmp}/ncm" "${tmp}/settings")
execute_process(COMMAND "${TEST_PROGRAM}"
  "${tmp}/ncm/mode" "${tmp}/settings/state.v1" "${tmp}/settings/high-iso-nr.v1"
  WORKING_DIRECTORY "${tmp}" RESULT_VARIABLE status)
if(NOT "${status}" STREQUAL "0")
  message(FATAL_ERROR "Guard test failed in guard45-${token} (${status})")
endif()
