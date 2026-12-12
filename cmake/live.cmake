# Optional RGB frame reviewer. No download step. Pass a local model to opt in.
set(IQ4_YUNET_MODEL "" CACHE FILEPATH "User-provided face_detection_yunet_2023mar.onnx")
if(NOT IQ4_YUNET_MODEL)
  return()
endif()
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
  message(FATAL_ERROR "Use an out-of-source build for generated weights")
endif()
include(CheckCSourceCompiles)
check_c_source_compiles("
#if !defined(__aarch64__) || !defined(__ARM_NEON)
#error AArch64 NEON required
#endif
#include <arm_neon.h>
int main(void) { return vmaxvq_u16(vdupq_n_u16(0)); }
" IQ4_LIVE_NEON)
if(NOT IQ4_LIVE_NEON)
  message(FATAL_ERROR "IQ4_YUNET_MODEL requires an AArch64 NEON target")
endif()
find_package(Python3 3.8 REQUIRED COMPONENTS Interpreter)
get_filename_component(_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(_live "${_root}/src/iq4-live")
set(_generator "${_root}/tools/iq4_yunet_weights.py")
set(_generated "${CMAKE_CURRENT_BINARY_DIR}/iq4-live-data")
set(_weights "${_generated}/weights.inc")
file(SHA256 "${IQ4_YUNET_MODEL}" _model_hash)
if(NOT _model_hash STREQUAL "8f2383e4dd3cfbb4553ea8718107fc0423210dc964f9f4280604804ed2552fa4")
  message(FATAL_ERROR "Unexpected YuNet model SHA-256")
endif()
add_custom_command(OUTPUT "${_weights}"
  COMMAND "${Python3_EXECUTABLE}" -B "${_generator}" "${IQ4_YUNET_MODEL}" "${_weights}"
  DEPENDS "${_generator}" "${IQ4_YUNET_MODEL}" VERBATIM)
add_library(iq4_live STATIC "${_live}/live/live.c" "${_live}/live/network.c"
  "${_live}/eye/score.c" "${_live}/eye/sweep.c" "${_weights}")
target_include_directories(iq4_live PUBLIC "${_live}/live" PRIVATE "${_live}/detector" "${_generated}")
target_compile_features(iq4_live PUBLIC c_std_11)
target_link_libraries(iq4_live PUBLIC m)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(iq4_live PRIVATE -fno-fast-math -ffp-contract=off)
  set_source_files_properties("${_live}/live/network.c" PROPERTIES COMPILE_OPTIONS "-ffp-contract=fast;-fno-math-errno")
endif()
if(BUILD_TESTING)
  add_executable(check_live "${_root}/tests/check_live.c")
  target_link_libraries(check_live PRIVATE iq4_live)
  add_test(NAME check_live COMMAND check_live)
endif()
