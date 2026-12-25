# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# The checks of the repository, its package and its releases, run by ctest beside the tests of the
# code; tests/CMakeLists.txt includes them when Vermilion is the project that is built.

add_test(NAME SourceCheck.Repo COMMAND ${PROJECT_SOURCE_DIR}/tools/check_sources.sh)
# The rules of SourceCheck.Repo (headers, purpose comments, sizes) on made-up files (M2.11).
add_test(NAME SourceCheck.Rules
    COMMAND ${PROJECT_SOURCE_DIR}/tools/check_sources_test.sh
    ${PROJECT_SOURCE_DIR}/tools/check_sources.sh)
# Every action of the workflows is pinned to a full commit hash with its version in a comment
# (LB-15). grep finds none that is not and ends with 1, which is the pass here.
add_test(NAME Workflows.PinnedActions
    COMMAND grep -rnP "uses:(?! *[^ @]+@[0-9a-f]{40} # v[0-9])" ${PROJECT_SOURCE_DIR}/.github/workflows)
set_tests_properties(Workflows.PinnedActions PROPERTIES WILL_FAIL TRUE)
# No test registers the program's resource itself: test_resource.h does it once per program (LB-24).
# grep finds nothing and ends with 1, which is the pass here.
add_test(NAME TestResource.RegisteredInOnePlace
    COMMAND grep -rnw --include=*.cpp vermilion_register_resource ${CMAKE_CURRENT_SOURCE_DIR})
set_tests_properties(TestResource.RegisteredInOnePlace PROPERTIES WILL_FAIL TRUE)
# Every text can be translated, and the languages offered are those there are (2026-12-24).
add_test(NAME Translations.Check COMMAND ${PROJECT_SOURCE_DIR}/tools/check_translations.sh)
set_tests_properties(Translations.Check PROPERTIES SKIP_RETURN_CODE 77)
add_test(NAME Format.Check COMMAND ${PROJECT_SOURCE_DIR}/tools/check_format.sh)
set_tests_properties(Format.Check PROPERTIES SKIP_RETURN_CODE 77)
# The light editor links no VTE, libsoup, libsecret or expat and no agent, ctxmon, project or guard
# code (M2.9; expat and the project library since M3.1, the guard's library since M3.2c); Enchant 2
# it may (spell checking, LB-34).
add_test(NAME LinkCheck.Vermilion
    COMMAND ${PROJECT_SOURCE_DIR}/tools/check_links.sh $<TARGET_FILE:vermilion>
    $<TARGET_FILE:vermilion_agent> $<TARGET_FILE:vermilion_ctxmon_core>
    $<TARGET_FILE:vermilion_project> $<TARGET_FILE:vermilion_guard>)
set_tests_properties(LinkCheck.Vermilion PROPERTIES SKIP_RETURN_CODE 77)
# The guard needs no GTK, GDK, Pango, GtkSourceView or VTE (M3.2c).
add_test(NAME LinkCheck.Guard
    COMMAND ${PROJECT_SOURCE_DIR}/tools/check_links.sh --no-gui $<TARGET_FILE:vermilion-guard>)
set_tests_properties(LinkCheck.Guard PROPERTIES SKIP_RETURN_CODE 77)
# The guard's usage names its two options, never the X11 helper's hidden one (fix C3).
add_test(NAME Guard.HelpHidesTheHelper COMMAND $<TARGET_FILE:vermilion-guard> --help)
set_tests_properties(Guard.HelpHidesTheHelper PROPERTIES PASS_REGULAR_EXPRESSION
    "Usage:.*--version" FAIL_REGULAR_EXPRESSION "helper|x11-input")
# The script itself, on small programs built with and without link-time optimisation (LB-29).
add_test(NAME LinkCheck.Rules
    COMMAND ${PROJECT_SOURCE_DIR}/tools/check_links_test.sh ${PROJECT_SOURCE_DIR}/tools/check_links.sh
    ${CMAKE_CXX_COMPILER})
set_tests_properties(LinkCheck.Rules PROPERTIES SKIP_RETURN_CODE 77)
# The script that leaves out what cannot have changed, on a small project of its own (LB-21).
add_test(NAME RunTests.Rules
    COMMAND ${PROJECT_SOURCE_DIR}/tools/run_tests_test.sh ${PROJECT_SOURCE_DIR}/tools/run_tests.sh
    ${CMAKE_CXX_COMPILER})
set_tests_properties(RunTests.Rules PROPERTIES SKIP_RETURN_CODE 77)
# The light editor installs exactly its files, and its desktop entry is valid (M2.9).
add_test(NAME InstallCheck.Vermilion
    COMMAND ${PROJECT_SOURCE_DIR}/tools/check_install.sh ${CMAKE_COMMAND} ${PROJECT_BINARY_DIR})
add_test(NAME DesktopEntry.Valid
    COMMAND ${PROJECT_SOURCE_DIR}/tools/check_desktop_entry.sh
    ${PROJECT_SOURCE_DIR}/src/apps/vermilion/io.github.adamjeremy_sk.Vermilion.desktop)
set_tests_properties(DesktopEntry.Valid PROPERTIES SKIP_RETURN_CODE 77)
# The AppStream file is valid, and its newest release and screenshots match the version (M2.9b).
add_test(NAME AppStream.Valid
    COMMAND ${PROJECT_SOURCE_DIR}/tools/check_appstream.sh
    ${PROJECT_SOURCE_DIR}/src/apps/vermilion/io.github.adamjeremy_sk.Vermilion.metainfo.xml
    ${VERMILION_VERSION})
set_tests_properties(AppStream.Valid PROPERTIES SKIP_RETURN_CODE 77)
# The newest entry of debian/changelog is for this version (M2.9b).
add_test(NAME Version.Changelog
    COMMAND ${PROJECT_SOURCE_DIR}/tools/check_changelog.sh ${PROJECT_SOURCE_DIR}/debian/changelog
    ${VERMILION_VERSION})
set_tests_properties(Version.Changelog PROPERTIES SKIP_RETURN_CODE 77)
# docs/CHANGELOG.md has a section for every version of debian/changelog and the AppStream file (M2.9b).
add_test(NAME Changelog.Sections
    COMMAND ${PROJECT_SOURCE_DIR}/tools/check_changelog_md.sh ${PROJECT_SOURCE_DIR}/docs/CHANGELOG.md
    ${PROJECT_SOURCE_DIR}/debian/changelog
    ${PROJECT_SOURCE_DIR}/src/apps/vermilion/io.github.adamjeremy_sk.Vermilion.metainfo.xml
    ${VERMILION_VERSION})
# The PPA upload, dry: the three source packages of the work tree, unsigned, one tarball (M2.9b).
# The package's scripts on the PPA's source and pin, in a temporary folder (LB-10).
add_test(NAME PpaFiles.Scripts
    COMMAND ${PROJECT_SOURCE_DIR}/tools/check_ppa_files.sh ${PROJECT_SOURCE_DIR})
set_tests_properties(PpaFiles.Scripts PROPERTIES SKIP_RETURN_CODE 77)
add_test(NAME PpaUpload.DryRun COMMAND ${PROJECT_SOURCE_DIR}/tools/ppa_upload.sh --dry-run)
set_tests_properties(PpaUpload.DryRun PROPERTIES SKIP_RETURN_CODE 77)
# The release's version set in copies of the version files, then the whole release script against
# a throw-away repository with stand-ins for GitHub and the PPA (M3.0).
add_test(NAME ReleaseVersion.Edit
    COMMAND ${PROJECT_SOURCE_DIR}/tools/release_version_test.sh ${PROJECT_SOURCE_DIR})
set_tests_properties(ReleaseVersion.Edit PROPERTIES SKIP_RETURN_CODE 77)
add_test(NAME Release.Flow COMMAND ${PROJECT_SOURCE_DIR}/tools/release_test.sh ${PROJECT_SOURCE_DIR})
set_tests_properties(Release.Flow PROPERTIES SKIP_RETURN_CODE 77)
# The light editor answers --version, --help and -h without a display (M2.9b).
add_test(NAME EarlyOptions.Vermilion
    COMMAND ${PROJECT_SOURCE_DIR}/tools/check_early_options.sh $<TARGET_FILE:vermilion>
    "Vermilion Editor ${VERMILION_VERSION}")
# The IDE answers them too, with its own name, and refuses the default-program options, which its
# --help does not name (M3.0).
add_test(NAME EarlyOptions.VermilionIde
    COMMAND ${PROJECT_SOURCE_DIR}/tools/check_early_options.sh $<TARGET_FILE:vermilion-ide>
    "Vermilion IDE ${VERMILION_VERSION}")
add_test(NAME RefusedOptions.VermilionIde
    COMMAND ${PROJECT_SOURCE_DIR}/tools/check_refused_options.sh $<TARGET_FILE:vermilion-ide>)
# Each program carries its icon in seven sizes under its own application ID (M3.0).
add_test(NAME Icons.Vermilion
    COMMAND ${PROJECT_SOURCE_DIR}/tools/check_icons.sh $<TARGET_FILE:vermilion>
    io.github.adamjeremy_sk.Vermilion)
add_test(NAME Icons.VermilionIde
    COMMAND ${PROJECT_SOURCE_DIR}/tools/check_icons.sh $<TARGET_FILE:vermilion-ide>
    io.github.adamjeremy_sk.VermilionIde)
set_tests_properties(Icons.Vermilion Icons.VermilionIde PROPERTIES SKIP_RETURN_CODE 77)
# --make-default and --revert-default in a throw-away home with fake programs (M2.9b).
add_test(NAME MakeDefault.Vermilion
    COMMAND ${PROJECT_SOURCE_DIR}/tools/check_make_default.sh $<TARGET_FILE:vermilion>
    ${PROJECT_SOURCE_DIR}/src/apps/vermilion/io.github.adamjeremy_sk.Vermilion.desktop)
# The .tar.gz and its install.sh in a throw-away home: install, make default, uninstall (M2.9b).
add_test(NAME InstallScript.Home
    COMMAND ${PROJECT_SOURCE_DIR}/tools/check_install_script.sh ${CMAKE_COMMAND} ${PROJECT_BINARY_DIR}
    ${VERMILION_VERSION})
# Both install the component from this build folder, so they never run at the same time.
set_tests_properties(InstallCheck.Vermilion InstallScript.Home PROPERTIES
    RESOURCE_LOCK vermilion_install)
# The sign-off check on throw-away commits; it skips without git, as in a package build (M2.11).
add_test(NAME SignOff.Check
    COMMAND ${PROJECT_SOURCE_DIR}/tools/check_signoff_test.sh
    ${PROJECT_SOURCE_DIR}/tools/check_signoff.sh)
set_tests_properties(SignOff.Check PROPERTIES SKIP_RETURN_CODE 77)
