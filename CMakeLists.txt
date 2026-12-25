# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Madder IDE. The whole Vermilion Editor stands in editor/, as its own repository has it, and is
# built from there; everything outside that folder is Madder's: the project library, the guard of
# encrypted projects, the agent, the model monitor and the program itself.
cmake_minimum_required(VERSION 3.28)
project(madder VERSION 0.1.0 LANGUAGES CXX)
# The mark after the version: ~dev until the first release candidate, then ~rc1, and empty for a
# release. A plain variable, not a cache entry, so that every build folder takes the value here.
set(MADDER_VERSION_SUFFIX "~dev")
set(MADDER_VERSION "${PROJECT_VERSION}${MADDER_VERSION_SUFFIX}")
# C only for the code that wayland-scanner makes from a Wayland protocol file (the guard).
enable_language(C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# The editor finds the libraries of its own (GTK 4, GtkSourceView 5, Enchant 2) in its folder; the
# ones that Madder's code names too are found here, so that both see them.
find_package(PkgConfig REQUIRED)
pkg_check_modules(GLIB2 REQUIRED IMPORTED_TARGET glib-2.0)
pkg_check_modules(GIO2 REQUIRED IMPORTED_TARGET gio-2.0)
pkg_check_modules(JSONGLIB REQUIRED IMPORTED_TARGET json-glib-1.0)
pkg_check_modules(EXPAT REQUIRED IMPORTED_TARGET expat)
# The guard's idle sources: XInput2's raw events on X11 (XSetIOErrorExitHandler came with libX11
# 1.7) and the input-only notice of ext-idle-notify-v1 on Wayland, whose protocol file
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

# The libFuzzer targets: clang only. Every file of such a build folder is compiled with the
# fuzzer's coverage and the address and undefined-behaviour sanitizers, so only its fuzz targets
# are built there (CI's fuzz job: tests/project/CMakeLists.txt).
option(MADDER_FUZZ "Build the libFuzzer targets (clang only)" OFF)
if(MADDER_FUZZ)
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        message(FATAL_ERROR "MADDER_FUZZ needs clang: -DCMAKE_CXX_COMPILER=clang++-18")
    endif()
    # The C files (wayland-scanner's) take the options only when C is clang too: gcc refuses
    # fuzzer-no-link, and a C compiler is not named by CI's fuzz job.
    set(MADDER_FUZZ_OPTIONS -fsanitize=fuzzer-no-link,address,undefined
        -fno-sanitize-recover=undefined -g -O1)
    add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:${MADDER_FUZZ_OPTIONS}>")
    if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
        add_compile_options("$<$<COMPILE_LANGUAGE:C>:${MADDER_FUZZ_OPTIONS}>")
    endif()
    add_link_options(-fsanitize=address,undefined)
endif()

# The editor first: its libraries, its warning options (vermilion_warnings, vermilion_noexc) and the
# folder of its rendered icons are used below.
# Nothing is installed from here yet: the editor's own rules would install Vermilion Editor.
set(CMAKE_SKIP_INSTALL_RULES ON)
add_subdirectory(editor)
get_directory_property(VERMILION_ICON_BUILD_DIR
    DIRECTORY editor DEFINITION VERMILION_ICON_BUILD_DIR)

add_subdirectory(src/agent)
add_subdirectory(src/ctxmon/core)
add_subdirectory(src/project)
add_subdirectory(src/apps/madder)
add_subdirectory(src/apps/madder-guard)
add_subdirectory(tests)
