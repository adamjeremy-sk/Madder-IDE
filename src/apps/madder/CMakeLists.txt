# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# The IDE `madder`: its main() over the editor base, and its icons. Its install rules come
# with its package (M3.12); until then it runs from the build folder.

# The icons that editor/src/ui renders (VERMILION_ICON_BUILD_DIR), compiled into this program alone under
# its own application ID, where GtkApplication looks for them; the editor gains no bytes.
# Without --manual-register the resource registers itself when the program is loaded.
find_program(GLIB_COMPILE_RESOURCES glib-compile-resources REQUIRED)
set(ide_resource_xml ${CMAKE_CURRENT_SOURCE_DIR}/madder.gresource.xml)
set(ide_resource_cpp ${CMAKE_CURRENT_BINARY_DIR}/madder_resources.cpp)
set(light_png io.github.adamjeremy_sk.Vermilion.png)
set(ide_pngs)
foreach(size 16 24 32 48 64 128 256)
    list(APPEND ide_pngs ${VERMILION_ICON_BUILD_DIR}/icons/${size}x${size}/apps/${light_png})
endforeach()
add_custom_command(
    OUTPUT ${ide_resource_cpp}
    COMMAND ${GLIB_COMPILE_RESOURCES} --sourcedir=${VERMILION_ICON_BUILD_DIR}
            --c-name=madder --generate-source --target=${ide_resource_cpp}
            ${ide_resource_xml}
    DEPENDS ${ide_resource_xml} ${ide_pngs}
    VERBATIM)
add_executable(madder main.cpp ${ide_resource_cpp})
target_link_libraries(madder PRIVATE madder_project vermilion_editor vermilion_warnings vermilion_noexc)
# The icons are made by a rule of editor/src/ui, in another folder: that target is built first.
add_dependencies(madder vermilion_resources)

# The name map beside the program (M3.2c): its functions' offsets and names, made from the program
# as linked, before any stripping, with its build ID, so the guard names the functions of a crash
# note and refuses a map of another build (tools/name_map.sh). The build ID is asked for here,
# whatever the toolchain's default.
target_link_options(madder PRIVATE -Wl,--build-id)
find_program(MADDER_NM nm)
find_program(MADDER_READELF readelf)
if(MADDER_NM AND MADDER_READELF)
    add_custom_command(TARGET madder POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E env NM=${MADDER_NM} READELF=${MADDER_READELF}
                ${PROJECT_SOURCE_DIR}/tools/name_map.sh $<TARGET_FILE:madder>
                $<TARGET_FILE_DIR:madder>/madder.names
        VERBATIM)
else()
    message(STATUS "nm or readelf not found: madder is built without its name map, and "
                   "its crash notes will name no functions")
endif()
