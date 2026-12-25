# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# The checks of Madder's repository and of its programs as built, run by ctest beside the tests of
# the code. The scripts are the editor's; the ones that look at a whole repository are links in
# tools/, so that they look at this one.
set(EDITOR_TOOLS ${PROJECT_SOURCE_DIR}/editor/tools)

add_test(NAME SourceCheck.Repo COMMAND ${PROJECT_SOURCE_DIR}/tools/check_sources.sh)
add_test(NAME Format.Check COMMAND ${PROJECT_SOURCE_DIR}/tools/check_format.sh)
set_tests_properties(Format.Check PROPERTIES SKIP_RETURN_CODE 77)
# Every action of the workflows is pinned to a full commit hash with its version in a comment
# (LB-15). grep finds none that is not and ends with 1, which is the pass here.
add_test(NAME Workflows.PinnedActions
    COMMAND grep -rnP "uses:(?! *[^ @]+@[0-9a-f]{40} # v[0-9])" ${PROJECT_SOURCE_DIR}/.github/workflows)
set_tests_properties(Workflows.PinnedActions PROPERTIES WILL_FAIL TRUE)
# The guard needs no GTK, GDK, Pango, GtkSourceView or VTE.
add_test(NAME LinkCheck.Guard
    COMMAND ${EDITOR_TOOLS}/check_links.sh --no-gui $<TARGET_FILE:vermilion-guard>)
set_tests_properties(LinkCheck.Guard PROPERTIES SKIP_RETURN_CODE 77)
# The guard's usage names its two options, never the X11 helper's hidden one.
add_test(NAME Guard.HelpHidesTheHelper COMMAND $<TARGET_FILE:vermilion-guard> --help)
set_tests_properties(Guard.HelpHidesTheHelper PROPERTIES PASS_REGULAR_EXPRESSION
    "Usage:.*--version" FAIL_REGULAR_EXPRESSION "helper|x11-input")
# The IDE answers --version, --help and -h without a display, and refuses the default-program
# options, which its --help does not name.
add_test(NAME EarlyOptions.VermilionIde
    COMMAND ${EDITOR_TOOLS}/check_early_options.sh $<TARGET_FILE:vermilion-ide>
    "Vermilion IDE ${VERMILION_VERSION}")
add_test(NAME RefusedOptions.VermilionIde
    COMMAND ${PROJECT_SOURCE_DIR}/tools/check_refused_options.sh $<TARGET_FILE:vermilion-ide>)
# It carries its icon in seven sizes under its own application ID.
add_test(NAME Icons.VermilionIde
    COMMAND ${EDITOR_TOOLS}/check_icons.sh $<TARGET_FILE:vermilion-ide>
    io.github.adamjeremy_sk.VermilionIde)
set_tests_properties(Icons.VermilionIde PROPERTIES SKIP_RETURN_CODE 77)
