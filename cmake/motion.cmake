set(_motion_root "${CMAKE_CURRENT_LIST_DIR}/..")
set(_motion_src "${_motion_root}/src")
add_library(iq4_motion STATIC
  "${_motion_src}/iq4-next-af/burst/fuse.c"
  "${_motion_src}/iq4-next-af/preview_eis/bridge.c"
  "${_motion_src}/iq4-imagewarp/warp.c"
  "${_motion_src}/iq4-liveview-eis/adapter.c"
  "${_motion_src}/iq4-eis-motion/motion.c"
  "${_motion_src}/iq4-fft-dec12/tile.c")
target_include_directories(iq4_motion PUBLIC "${_motion_src}")
target_compile_features(iq4_motion PUBLIC c_std_11)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(iq4_motion PRIVATE -fno-fast-math -ffp-contract=off)
endif()
if(UNIX)
  target_link_libraries(iq4_motion PUBLIC m)
endif()
if(BUILD_TESTING)
  add_executable(check_motion "${_motion_root}/tests/check_motion.c")
  target_link_libraries(check_motion PRIVATE iq4_motion)
  foreach(_case preview burst fft)
    add_test(NAME "motion_${_case}" COMMAND check_motion "${_case}")
  endforeach()
  unset(_case)
endif()
unset(_motion_src)
unset(_motion_root)
