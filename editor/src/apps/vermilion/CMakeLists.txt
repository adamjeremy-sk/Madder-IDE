# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# The light editor `vermilion`: its main() over the editor base; its install.
add_executable(vermilion main.cpp)
target_link_libraries(vermilion PRIVATE vermilion_editor vermilion_warnings vermilion_noexc)

# The install, all in the component `vermilion`: the program, its desktop entry, its AppStream file,
# its manual page and the icons that src/ui renders for the resources (VERMILION_ICON_BUILD_DIR),
# under the application ID.
install(TARGETS vermilion RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT vermilion)
install(FILES io.github.adamjeremy_sk.Vermilion.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications COMPONENT vermilion)
install(FILES io.github.adamjeremy_sk.Vermilion.metainfo.xml
        DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo COMPONENT vermilion)
install(FILES vermilion.1 DESTINATION ${CMAKE_INSTALL_MANDIR}/man1 COMPONENT vermilion)
install(DIRECTORY ${VERMILION_ICON_BUILD_DIR}/icons/
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor COMPONENT vermilion
        FILES_MATCHING PATTERN "*.png")

# An install straight into a prefix refreshes that prefix's MIME cache, so that the file manager's
# "Open with" offers the editor at once, and rebuilds its icon cache if it has one: GTK trusts an
# old cache and would not see the new icons. It never creates an icon cache. A package build
# (DESTDIR set) leaves both to the package.
install(CODE "set(vermilion_applications \"${CMAKE_INSTALL_DATADIR}/applications\")"
        COMPONENT vermilion)
install(CODE "set(vermilion_hicolor \"${CMAKE_INSTALL_DATADIR}/icons/hicolor\")"
        COMPONENT vermilion)
install(CODE [[
if("$ENV{DESTDIR}" STREQUAL "")
    find_program(vermilion_update_db update-desktop-database)
    if(vermilion_update_db)
        message(STATUS "Updating the MIME cache: ${CMAKE_INSTALL_PREFIX}/${vermilion_applications}")
        execute_process(COMMAND "${vermilion_update_db}"
                        "${CMAKE_INSTALL_PREFIX}/${vermilion_applications}")
    endif()
    set(vermilion_icons "${CMAKE_INSTALL_PREFIX}/${vermilion_hicolor}")
    find_program(vermilion_update_icons NAMES gtk-update-icon-cache gtk4-update-icon-cache)
    if(vermilion_update_icons AND EXISTS "${vermilion_icons}/icon-theme.cache")
        message(STATUS "Updating the icon cache: ${vermilion_icons}")
        execute_process(COMMAND "${vermilion_update_icons}" -q -t -f "${vermilion_icons}")
    endif()
endif()
]] COMPONENT vermilion)
