# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# The tests of the project library (src/project): the XML tree, its messages, the reader,
# the writer and the allowlist.
add_executable(vermilion_project_tests xml_tree_test.cpp xml_messages_test.cpp xml_reader_test.cpp
    xml_reader_refusals_test.cpp xml_writer_test.cpp xml_round_trip_test.cpp
    xml_allowlist_test.cpp)
target_link_libraries(vermilion_project_tests PRIVATE
    GTest::gtest_main
    vermilion_project
    vermilion_warnings
    PkgConfig::GLIB2)
gtest_discover_tests(vermilion_project_tests)

# LinkCheck.Probe: check_links.sh finds expat in a program that reads XML through the project
# library, so LinkCheck.Vermilion would find it in the light editor (M3.1).
add_executable(vermilion_link_probe link_probe.cpp)
target_link_libraries(vermilion_link_probe PRIVATE vermilion_project vermilion_warnings)
add_test(NAME LinkCheck.Probe
    COMMAND ${CMAKE_SOURCE_DIR}/tools/check_links.sh $<TARGET_FILE:vermilion_link_probe>
    $<TARGET_FILE:vermilion_project>)
set_tests_properties(LinkCheck.Probe PROPERTIES SKIP_RETURN_CODE 77
    PASS_REGULAR_EXPRESSION "FORBIDDEN-LIBRARY libexpat[.]so[.]1")
