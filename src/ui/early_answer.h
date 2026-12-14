// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The answers a program gives before GTK starts, to the options of core/early_option.h.

#pragma once

#include "core/early_option.h"
#include "ui/program.h"

namespace vermilion::ui {

// The answer to `option`, written to standard output and standard error: the program's usage for
// Help, its version line for Version, the default-program changes for MakeDefault and
// RevertDefault, or their refusal in a program that does not take them (core/editor_program.h).
// Returns main()'s exit status; None is not answered (0).
int answer_early(EarlyOption option, const ProgramInfo& info);

} // namespace vermilion::ui
