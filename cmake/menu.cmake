# Include after project(... LANGUAGES C). This component needs POSIX and LP64.
include_guard(GLOBAL)
find_package(Threads REQUIRED)
get_filename_component(_iq4n_src "${CMAKE_CURRENT_LIST_DIR}/../src" ABSOLUTE)
set(_iq4n_menu "${_iq4n_src}/iq4-next-af/menu_next")
set(_iq4n_files
    "${_iq4n_menu}/menu.c"
    "${_iq4n_menu}/menu_locale.c"
    "${_iq4n_src}/iq4-shooting-menu-native-parent/bool_proxy.c"
    "${_iq4n_src}/iq4-menu-dec12/nr_store.c"
    "${_iq4n_src}/iq4-shooting-settings-01/settings.c"
    "${_iq4n_src}/iq4-shooting-controls-v4/shooting_files.c"
    "${_iq4n_src}/iq4-shooting-controls-v4/feature_policy.c")
function(_iq4n_configure target)
    target_compile_features(${target} PUBLIC c_std_11)
    set_target_properties(${target} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_link_libraries(${target} PUBLIC Threads::Threads)
    target_include_directories(${target} PUBLIC "${_iq4n_menu}"
        "${_iq4n_src}/iq4-menu-dec12"
        "${_iq4n_src}/iq4-shooting-menu-native-parent"
        "${_iq4n_src}/iq4-shooting-settings-01"
        "${_iq4n_src}/iq4-shooting-controls-v4")
    if(APPLE)
        target_compile_definitions(${target} PRIVATE _DARWIN_C_SOURCE=1)
    endif()
endfunction()
add_library(iq4_next_menu STATIC ${_iq4n_files})
add_library(iq4::next_menu ALIAS iq4_next_menu)
_iq4n_configure(iq4_next_menu)
option(IQ4_NEXT_MENU_TESTS "Build the host-only menu fixture with fault injection" OFF)
if(IQ4_NEXT_MENU_TESTS)
    find_package(Python3 3.8 REQUIRED COMPONENTS Interpreter)
    # Keep fault injection out of the production library, including in test builds.
    add_executable(iq4_next_menu_test "${_iq4n_menu}/test.c" ${_iq4n_files})
    _iq4n_configure(iq4_next_menu_test)
    target_compile_definitions(iq4_next_menu_test PRIVATE FP_FILE_TESTING IQ4_SETTINGS_TESTING)
    target_compile_options(iq4_next_menu_test PRIVATE -UNDEBUG)
    add_test(NAME iq4_next_menu_89 COMMAND "${Python3_EXECUTABLE}" -B
        "${_iq4n_menu}/verify.py" "$<TARGET_FILE:iq4_next_menu_test>")
endif()
unset(_iq4n_src)
unset(_iq4n_menu)
unset(_iq4n_files)
