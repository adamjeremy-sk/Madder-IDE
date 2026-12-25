# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# The model monitor's logic, madder_ctxmon_core. It holds no GTK.
add_library(madder_ctxmon_core STATIC format.cpp log_tokens.cpp timing.cpp server_api.cpp server_state.cpp graph.cpp vram.cpp)
target_include_directories(madder_ctxmon_core PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(madder_ctxmon_core PRIVATE vermilion_warnings vermilion_noexc PkgConfig::GLIB2 PkgConfig::JSONGLIB)
