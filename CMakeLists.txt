cmake_minimum_required(VERSION 3.16)
project(iq4_next LANGUAGES C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
include(CTest)
include(cmake/core.cmake)
include(cmake/menu.cmake)
include(cmake/motion.cmake)
include(cmake/live.cmake)
include(cmake/upstream.cmake)
if(NOT BUILD_TESTING)
  return()
endif()

set(AF src/iq4-next-af)
set(NOISE src/iq4-unified/noise)
function(iq4_check name)
  add_executable(${name} tests/${name}.c ${ARGN})
  target_include_directories(${name} PRIVATE ${AF} ${NOISE})
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${name} PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
  endif()
  add_test(NAME ${name} COMMAND ${name})
endfunction()

iq4_check(check_eye ${AF}/eye_pick.c)

set(MENU_INPUT ${AF}/menu_release_order)

include(CheckCSourceCompiles)
check_c_source_compiles("
  int probe(void) { return 0; }
  int main(void) { __typeof__(&probe) p = probe; return p(); }
" IQ4_HAS_TYPEOF)
if(CMAKE_SIZEOF_VOID_P EQUAL 8 AND IQ4_HAS_TYPEOF)
  iq4_check(check_menu_ui45)
  target_include_directories(check_menu_ui45 PRIVATE
    ${AF}/menu44_locale ${AF}/menu_owner_refresh)
  if(MSVC)
    target_compile_options(check_menu_ui45 PRIVATE /UNDEBUG)
  else()
    target_compile_options(check_menu_ui45 PRIVATE -UNDEBUG)
  endif()
else()
  message(STATUS "Skipping check_menu_ui45 (requires 64-bit pointers and __typeof__)")
endif()

if(UNIX AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND IQ4_HAS_TYPEOF)
  foreach(test IN ITEMS check_guard45 check_guard45_reopen check_row46)
    add_executable(${test}
      ${AF}/menu45_settings/nr45.c ${AF}/menu45_settings/tile45.c
      src/iq4-menu-dec12/nr_store.c)
    target_include_directories(${test} PRIVATE ${AF}/menu45_settings)
    target_compile_definitions(${test} PRIVATE FP_FILE_TESTING)
    target_compile_options(${test} PRIVATE -UNDEBUG)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
      target_compile_options(${test} PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
    endif()
    add_test(NAME ${test} COMMAND "${CMAKE_COMMAND}"
      "-DTEST_PROGRAM=$<TARGET_FILE:${test}>"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/guard45_fixture.cmake")
  endforeach()
  # check.c includes the kernel directly to simulate a mid-tile revocation.
  target_sources(check_guard45 PRIVATE ${AF}/guard45_test/check.c)
  target_sources(check_guard45_reopen PRIVATE ${AF}/guard45_test/reopen.c ${NOISE}/detail.c)
  target_sources(check_row46 PRIVATE
    ${AF}/row46_store/row46.c ${AF}/row46_store/test.c ${NOISE}/detail.c)
  target_include_directories(check_row46 PRIVATE ${AF}/guard45)
else()
  message(STATUS "Skipping guard45 and row46 tests (requires POSIX, 64-bit pointers and __typeof__)")
endif()

foreach(test IN ITEMS check_menu_stream check_menu_stream_guard)
  iq4_check(${test}
    ${AF}/menu44_stream/stream.c ${AF}/menu43_ingress/ingress.c
    ${AF}/menu43_queue/queue.c ${AF}/menu42_input/input.c
    ${AF}/menu41_owner/owner.c ${MENU_INPUT}/key_turn.c)
  if(MSVC)
    target_compile_options(${test} PRIVATE /UNDEBUG)
  else()
    target_compile_options(${test} PRIVATE -UNDEBUG)
  endif()
endforeach()

iq4_check(check_menu_ingress
  ${AF}/menu43_ingress/ingress.c ${AF}/menu43_queue/queue.c
  ${AF}/menu42_input/input.c ${AF}/menu41_owner/owner.c ${MENU_INPUT}/key_turn.c)
target_include_directories(check_menu_ingress PRIVATE ${AF}/menu43_ingress)
if(MSVC)
  target_compile_options(check_menu_ingress PRIVATE /UNDEBUG)
else()
  target_compile_options(check_menu_ingress PRIVATE -UNDEBUG)
endif()

iq4_check(check_menu_queue ${AF}/menu43_queue/queue.c)
target_include_directories(check_menu_queue PRIVATE ${AF}/menu43_queue)
if(MSVC)
  target_compile_options(check_menu_queue PRIVATE /UNDEBUG)
else()
  target_compile_options(check_menu_queue PRIVATE -UNDEBUG)
endif()

foreach(test IN ITEMS check_menu_session check_menu_session_identity)
  iq4_check(${test} ${MENU_INPUT}/key_turn.c ${AF}/menu41_owner/owner.c ${AF}/menu42_input/input.c)
  if(MSVC)
    target_compile_options(${test} PRIVATE /UNDEBUG)
  else()
    target_compile_options(${test} PRIVATE -UNDEBUG)
  endif()
endforeach()

# Each host fixture links its own UI client with the shared key interpreter.
set(MENU_TURN ${AF}/menu40_idle)
iq4_check(check_menu_turn ${MENU_INPUT}/key_turn.c ${MENU_TURN}/client.c)
target_include_directories(check_menu_turn PRIVATE ${MENU_TURN})
if(MSVC)
  target_compile_options(check_menu_turn PRIVATE /UNDEBUG)
else()
  target_compile_options(check_menu_turn PRIVATE -UNDEBUG)
endif()

iq4_check(check_menu_input ${MENU_INPUT}/key_turn.c ${MENU_INPUT}/ui_owner.c ${MENU_INPUT}/idle.c)
target_include_directories(check_menu_input PRIVATE ${MENU_INPUT})
if(MSVC)
  target_compile_options(check_menu_input PRIVATE /UNDEBUG)
else()
  target_compile_options(check_menu_input PRIVATE -UNDEBUG)
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${NOISE}/detail.c" AND
   EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${NOISE}/detail.h")
  iq4_check(check_noise ${NOISE}/detail.c)
endif()

option(IQ4_ENABLE_NEON "Test RAW metering when the target supports AArch64 NEON" ON)
if(IQ4_ENABLE_NEON)
  include(CheckCSourceCompiles)
  check_c_source_compiles("
    #if !defined(__aarch64__) || !defined(__ARM_NEON)
    #error AArch64 NEON required
    #endif
    #include <arm_neon.h>
    int main(void) { return vmaxvq_u16(vdupq_n_u16(0)); }
  " IQ4_HAS_AARCH64_NEON)
endif()
if(IQ4_ENABLE_NEON AND IQ4_HAS_AARCH64_NEON)
  iq4_check(check_meter)
else()
  message(STATUS "Skipping RAW meter: AArch64 NEON disabled or unavailable")
endif()

if(CMAKE_SIZEOF_VOID_P EQUAL 8 AND IQ4_HAS_TYPEOF)
  foreach(test IN ITEMS check_owner47)
    iq4_check(${test} ${AF}/menu47/owner47.c)
    target_include_directories(${test} PRIVATE ${AF}/menu47 ${AF}/menu_owner_refresh)
  endforeach()
else()
  message(STATUS "Skipping owner47 tests (requires 64-bit pointers and __typeof__)")
endif()

if(CMAKE_SIZEOF_VOID_P EQUAL 8 AND IQ4_HAS_TYPEOF)
  iq4_check(check_route48 ${AF}/menu48/route48.c ${AF}/menu48_touch/touch48.c)
  target_include_directories(check_route48 PRIVATE ${AF}/menu48 ${AF}/menu_owner_refresh)
else()
  message(STATUS "Skipping check_route48 (requires 64-bit pointers and __typeof__)")
endif()

if(CMAKE_SIZEOF_VOID_P EQUAL 8 AND IQ4_HAS_TYPEOF)
  iq4_check(check_input49
    ${AF}/menu49/input49.c ${AF}/menu48/route48.c ${AF}/menu48_touch/touch48.c)
  target_include_directories(check_input49 PRIVATE
    ${AF}/menu49 ${AF}/menu48 ${AF}/menu_owner_refresh)
else()
  message(STATUS "Skipping check_input49 (requires 64-bit pointers and __typeof__)")
endif()

iq4_check(check_fit50 ${AF}/menu50_fit/fit.c)
target_include_directories(check_fit50 PRIVATE
  ${AF}/menu50_fit ${CMAKE_CURRENT_SOURCE_DIR}/tests/synthetic50)

iq4_check(check_filter51)
add_executable(check_filter51_scalar tests/check_filter51.c)
target_include_directories(check_filter51_scalar PRIVATE ${AF})
target_compile_definitions(check_filter51_scalar PRIVATE IQ4AF_FORCE_SCALAR51=1)
add_test(NAME check_filter51_scalar COMMAND check_filter51_scalar)

# Standalone simulations. No device libraries, raw photographs or recorded
# motion samples are required. These checks use assert even for Release.
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang" AND CMAKE_SIZEOF_VOID_P EQUAL 8)
  set(timing src/exposure-timing)
  foreach(part IN ITEMS motion clock batch)
    iq4_check(check_exposure_${part} ${timing}/motion.c ${timing}/clock.c ${timing}/batch.c)
    target_include_directories(check_exposure_${part} PRIVATE ${timing})
    target_compile_options(check_exposure_${part} PRIVATE -UNDEBUG)
    if(UNIX)
      target_link_libraries(check_exposure_${part} PRIVATE m)
    endif()
  endforeach()
  iq4_check(check_fat_range src/storage/fat_range.c)
  target_include_directories(check_fat_range PRIVATE src/storage)
  target_compile_options(check_fat_range PRIVATE -UNDEBUG)
endif()
