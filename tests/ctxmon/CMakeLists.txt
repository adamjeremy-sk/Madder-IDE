# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# The tests of the model monitor's logic, against the values its Python original gave
# (tools/ctxmon_oracle.py).
add_executable(madder_ctxmon_tests format_test.cpp log_tokens_test.cpp timing_test.cpp server_api_test.cpp server_state_test.cpp graph_test.cpp vram_test.cpp)
target_compile_definitions(madder_ctxmon_tests PRIVATE
    CTXMON_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
target_link_libraries(madder_ctxmon_tests PRIVATE
    GTest::gtest_main
    madder_ctxmon_core
    vermilion_warnings
    PkgConfig::JSONGLIB
    PkgConfig::GLIB2)
gtest_discover_tests(madder_ctxmon_tests)
