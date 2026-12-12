# Standalone host library. Nothing in this target opens a device.
set(IQ4_CORE src/iq4-unified)
add_library(iq4_core STATIC
  src/iq4-next-af/eye_pick.c
  src/iq4-photo-codec8-01/encode.c
  ${IQ4_CORE}/eye/score.c
  ${IQ4_CORE}/eye/sweep.c
  ${IQ4_CORE}/meter/meter.c
  ${IQ4_CORE}/noise/detail.c)
target_include_directories(iq4_core PUBLIC src/iq4-next-af src/iq4-photo-codec8-01
  ${IQ4_CORE}/eye ${IQ4_CORE}/meter ${IQ4_CORE}/noise)
target_link_libraries(iq4_core PUBLIC m)
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(iq4_core PRIVATE -ffp-contract=off -fno-fast-math)
endif()
option(IQ4_USE_ASM "AArch64 accelerated threshold meter" OFF)
if(IQ4_USE_ASM)
  if(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64|ARM64)$")
    message(FATAL_ERROR "IQ4_USE_ASM requires AArch64")
  endif()
  enable_language(ASM)
  target_sources(iq4_core PRIVATE ${IQ4_CORE}/meter/scan.S)
  target_compile_definitions(iq4_core PRIVATE IQ4U_ASM)
endif()
if(BUILD_TESTING)
  foreach(name score sweep)
    add_executable(verify_${name} ${IQ4_CORE}/eye/test_${name}.c)
    target_compile_options(verify_${name} PRIVATE -UNDEBUG)
    target_link_libraries(verify_${name} PRIVATE iq4_core)
    add_test(NAME verify_${name} COMMAND verify_${name})
  endforeach()
  add_executable(verify_scan tests/check_scan.c)
  target_link_libraries(verify_scan PRIVATE iq4_core)
  add_test(NAME verify_scan COMMAND verify_scan)
endif()
add_library(iq4_ncm16 STATIC src/ffs-ncm/ncm16.c)
target_include_directories(iq4_ncm16 PUBLIC src/ffs-ncm)
if(BUILD_TESTING)
  add_executable(check_ncm16 src/ffs-ncm/test_ncm16.c)
  target_compile_options(check_ncm16 PRIVATE -UNDEBUG)
  target_link_libraries(check_ncm16 PRIVATE iq4_ncm16)
  add_test(NAME check_ncm16 COMMAND check_ncm16)
endif()
