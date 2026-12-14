# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# The IDE `vermilion-ide`: its main() over the editor base, and its icons. Its install rules come
# with its package (M3.12); until then it runs from the build folder.

# The icons that src/ui renders (VERMILION_ICON_BUILD_DIR), compiled into this program alone under
# its own application ID, where GtkApplication looks for them; the light editor gains no bytes.
# Without --manual-register the resource registers itself when the program is loaded.
find_program(GLIB_COMPILE_RESOURCES glib-compile-resources REQUIRED)
set(ide_resource_xml ${CMAKE_CURRENT_SOURCE_DIR}/vermilion-ide.gresource.xml)
set(ide_resource_cpp ${CMAKE_CURRENT_BINARY_DIR}/vermilion_ide_resources.cpp)
set(light_png io.github.adamjeremy_sk.Vermilion.png)
set(ide_pngs)
foreach(size 16 24 32 48 64 128 256)
    list(APPEND ide_pngs ${VERMILION_ICON_BUILD_DIR}/icons/${size}x${size}/apps/${light_png})
endforeach()
add_custom_command(
    OUTPUT ${ide_resource_cpp}
    COMMAND ${GLIB_COMPILE_RESOURCES} --sourcedir=${VERMILION_ICON_BUILD_DIR}
            --c-name=vermilion_ide --generate-source --target=${ide_resource_cpp}
            ${ide_resource_xml}
    DEPENDS ${ide_resource_xml} ${ide_pngs}
    VERBATIM)
add_executable(vermilion-ide main.cpp ${ide_resource_cpp})
target_link_libraries(vermilion-ide PRIVATE vermilion_editor vermilion_warnings vermilion_noexc)
# The icons are made by a rule of src/ui, in another folder: that target is built first.
add_dependencies(vermilion-ide vermilion_resources)
