# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# The agent library madder_agent. It holds no GTK.
add_library(madder_agent STATIC agent_info.cpp)
target_include_directories(madder_agent PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(madder_agent
    PUBLIC vermilion_core
    PRIVATE vermilion_warnings vermilion_noexc)
