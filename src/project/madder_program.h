// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What Madder IDE says of itself to the editor it is built on (core/editor_program.h), for the IDE
// and for its guard, which reads the IDE's settings and state.

#pragma once

#include "core/editor_program.h"

namespace madder {

// The name of Madder's folder below each of the person's folders (settings, state, cache, the
// runtime folder) and in ../share (a name never changes once Madder has been released).
inline constexpr const char* kMadderFolder = "madder";

// The name of the IDE's recovery folder and of its group in state.ini (EditorProgram::group).
inline constexpr const char* kIdeGroup = "ide";

// Madder's names, folders, version (CMakeLists.txt) and rules. A program of Madder's gives them to
// the editor's code first of all: the IDE through run_program(), the guard with set_program().
vermilion::EditorProgram madder_program();

} // namespace madder
