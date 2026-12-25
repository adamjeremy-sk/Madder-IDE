# Vermilion Editor. It builds alone, or inside another project that builds on it: such a project adds
# this folder with add_subdirectory(), links vermilion_editor and names itself when it starts
# (src/core/editor_program.h). Every path below is this project's own (PROJECT_SOURCE_DIR).
cmake_minimum_required(VERSION 3.28)
project(vermilion VERSION 0.1.8 LANGUAGES CXX)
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
pkg_check_modules(GLIB2 REQUIRED IMPORTED_TARGET glib-2.0)
pkg_check_modules(GIO2 REQUIRED IMPORTED_TARGET gio-2.0)
pkg_check_modules(GIOUNIX2 REQUIRED IMPORTED_TARGET gio-unix-2.0)
# Spell checking (LB-34): Enchant 2, linked by the editor base.
pkg_check_modules(ENCHANT REQUIRED IMPORTED_TARGET enchant-2)

find_package(GTest REQUIRED)
enable_testing()

add_subdirectory(po)
add_subdirectory(src/core)
add_subdirectory(src/ui)
add_subdirectory(src/apps/vermilion)
add_subdirectory(tests)
