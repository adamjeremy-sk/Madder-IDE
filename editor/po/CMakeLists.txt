# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Compiles the translations and installs them with the light editor. tools/update_translations.sh
# collects the texts from the source and brings the .po files up to date.
find_program(MSGFMT msgfmt)
if(NOT MSGFMT)
    message(FATAL_ERROR "msgfmt was not found. Install the gettext package.")
endif()
file(STRINGS LINGUAS languages REGEX "^[a-z]")
set(catalogues)
foreach(language ${languages})
    set(catalogue ${CMAKE_CURRENT_BINARY_DIR}/${language}/LC_MESSAGES/vermilion.mo)
    add_custom_command(
        OUTPUT ${catalogue}
        COMMAND ${CMAKE_COMMAND} -E make_directory
                ${CMAKE_CURRENT_BINARY_DIR}/${language}/LC_MESSAGES
        COMMAND ${MSGFMT} --check --output-file=${catalogue}
                ${CMAKE_CURRENT_SOURCE_DIR}/${language}.po
        DEPENDS ${language}.po
        COMMENT "Translation ${language}"
        VERBATIM)
    list(APPEND catalogues ${catalogue})
    install(FILES ${catalogue} DESTINATION ${CMAKE_INSTALL_LOCALEDIR}/${language}/LC_MESSAGES
        COMPONENT vermilion)
endforeach()
add_custom_target(vermilion_translations ALL DEPENDS ${catalogues})
