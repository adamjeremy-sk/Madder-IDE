# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# The tests of the project library (src/project): the XML tree and its messages.
add_executable(vermilion_project_tests xml_tree_test.cpp xml_messages_test.cpp)
target_link_libraries(vermilion_project_tests PRIVATE
    GTest::gtest_main
    vermilion_project
    vermilion_warnings)
gtest_discover_tests(vermilion_project_tests)
