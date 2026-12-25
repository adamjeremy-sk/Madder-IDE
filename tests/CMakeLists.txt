# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Madder's tests. The editor's own are in editor/tests and run beside them; its checks of its own
# repository, package and releases do not run here (editor/tests/repository_checks.cmake).
add_executable(vermilion_agent_tests agent_info_test.cpp)
target_link_libraries(vermilion_agent_tests PRIVATE
    GTest::gtest_main
    vermilion_agent
    vermilion_warnings)
gtest_discover_tests(vermilion_agent_tests)

add_subdirectory(ctxmon)
add_subdirectory(project)
add_subdirectory(guard)
include(repository_checks.cmake)
