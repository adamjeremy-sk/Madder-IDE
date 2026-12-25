# Vermilion Editor. It builds alone, or inside another project that builds on it: such a project adds
# this folder with add_subdirectory(), links vermilion_editor and names itself when it starts
# (src/core/editor_program.h). Every path below is this project's own (PROJECT_SOURCE_DIR).
cmake_minimum_required(VERSION 3.28)
project(vermilion VERSION 0.1.8 LANGUAGES CXX)
# C only for the code that wayland-scanner makes from a Wayland protocol file (the guard, M3.2c). It
# is asked for here, since tools/release_version.sh reads and writes the project() line as it is.
enable_language(C)
# A pre-release mark after the version, such as "~rc1"; empty for a release. A plain variable, not
# a cache entry, so that every build folder takes the value written here.
set(VERMILION_VERSION_SUFFIX "")
set(VERMILION_VERSION "${PROJECT_VERSION}${VERMILION_VERSION_SUFFIX}")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
include(GNUInstallDirs)

# Warnings are errors here and in CI; a package build turns that off, since another compiler may
# warn where ours does not.
option(VERMILION_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
add_library(vermilion_warnings INTERFACE)
target_compile_options(vermilion_warnings INTERFACE
    -Wall -Wextra $<$<BOOL:${VERMILION_WARNINGS_AS_ERRORS}>:-Werror> -Wno-cast-function-type)

add_library(vermilion_noexc INTERFACE)
target_compile_options(vermilion_noexc INTERFACE -fno-exceptions)

find_package(PkgConfig REQUIRED)
pkg_check_modules(GTK4 REQUIRED IMPORTED_TARGET gtk4)
pkg_check_modules(GTKSOURCEVIEW5 REQUIRED IMPORTED_TARGET gtksourceview-5)
pkg_check_modules(JSONGLIB REQUIRED IMPORTED_TARGET json-glib-1.0)
pkg_check_modules(GLIB2 REQUIRED IMPORTED_TARGET glib-2.0)
pkg_check_modules(GIO2 REQUIRED IMPORTED_TARGET gio-2.0)
pkg_check_modules(GIOUNIX2 REQUIRED IMPORTED_TARGET gio-unix-2.0)
pkg_check_modules(LIBSOUP3 REQUIRED IMPORTED_TARGET libsoup-3.0)
pkg_check_modules(VTE REQUIRED IMPORTED_TARGET vte-2.91-gtk4)
pkg_check_modules(EXPAT REQUIRED IMPORTED_TARGET expat)
# Spell checking (LB-34): Enchant 2, which both programs link (the editor base).
pkg_check_modules(ENCHANT REQUIRED IMPORTED_TARGET enchant-2)
# The guard's idle sources (M3.2c): XInput2's raw events on X11 (XSetIOErrorExitHandler came with
# libX11 1.7) and the input-only notice of ext-idle-notify-v1 on Wayland, whose protocol file
# wayland-scanner makes into C code (version 2 of the protocol came with wayland-protocols 1.40);
# XTest makes the input of the guard's tests, and wayland-server (in the same package as
# wayland-client) their stand-in compositor.
pkg_check_modules(X11 REQUIRED IMPORTED_TARGET x11>=1.7)
pkg_check_modules(XI REQUIRED IMPORTED_TARGET xi)
pkg_check_modules(XTST REQUIRED IMPORTED_TARGET xtst)
pkg_check_modules(WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)
pkg_check_modules(WAYLAND_SERVER REQUIRED IMPORTED_TARGET wayland-server)
pkg_check_modules(WAYLAND_PROTOCOLS REQUIRED wayland-protocols>=1.40)
pkg_check_modules(WAYLAND_SCANNER REQUIRED wayland-scanner)
pkg_get_variable(WAYLAND_PROTOCOLS_DIR wayland-protocols pkgdatadir)
pkg_get_variable(WAYLAND_SCANNER_PROGRAM wayland-scanner wayland_scanner)

find_package(GTest REQUIRED)
enable_testing()

# The libFuzzer targets (M3.1): clang only. Every file of such a build folder is compiled with the
# fuzzer's coverage and the address and undefined-behaviour sanitizers, so only its fuzz targets
# are built there (CI's fuzz job: tests/project/CMakeLists.txt).
option(VERMILION_FUZZ "Build the libFuzzer targets (clang only)" OFF)
if(VERMILION_FUZZ)
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        message(FATAL_ERROR "VERMILION_FUZZ needs clang: -DCMAKE_CXX_COMPILER=clang++-18")
    endif()
    # The C files (wayland-scanner's) take the options only when C is clang too: gcc refuses
    # fuzzer-no-link, and a C compiler is not named by CI's fuzz job.
    set(VERMILION_FUZZ_OPTIONS -fsanitize=fuzzer-no-link,address,undefined
        -fno-sanitize-recover=undefined -g -O1)
    add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:${VERMILION_FUZZ_OPTIONS}>")
    if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
        add_compile_options("$<$<COMPILE_LANGUAGE:C>:${VERMILION_FUZZ_OPTIONS}>")
    endif()
    add_link_options(-fsanitize=address,undefined)
endif()

add_subdirectory(po)
add_subdirectory(src/core)
add_subdirectory(src/agent)
add_subdirectory(src/ctxmon/core)
add_subdirectory(src/project)
add_subdirectory(src/ui)
add_subdirectory(src/apps/vermilion)
add_subdirectory(src/apps/vermilion-ide)
add_subdirectory(src/apps/vermilion-guard)
add_subdirectory(tests)
