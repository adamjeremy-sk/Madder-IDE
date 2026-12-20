// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The start-up question's copies of files inside an open encrypted project (fix A11): left for
// Vermilion IDE, never recovered into a tab nor compared.

#pragma once

#include <functional>
#include <string>

#include "ui/recovery_io.h"

namespace vermilion::ui {

// Whether `read` gave a whole copy of a file inside an open encrypted project (CopyRead::place),
// which the start-up question leaves alone under Recover, Compare and Recover All; then `message`
// is given the status line that says it is kept for Vermilion IDE (encrypted_copy_message()).
bool leave_for_ide(const CopyRead& read, const std::function<void(const std::string&)>& message);

} // namespace vermilion::ui
