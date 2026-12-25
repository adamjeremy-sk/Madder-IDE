// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The start-up question's copies of files inside an open encrypted project, left for Madder IDE.

#include "ui/recovery_encrypted.h"

#include "core/encrypted_messages.h"
#include "core/recovery_question.h"

namespace vermilion::ui {

bool leave_for_ide(const CopyRead& read, const std::function<void(const std::string&)>& message) {
    if (!read.copy.has_value() || !read.place.has_value()) {
        return false;
    }
    message(encrypted_copy_message(recovery_name(read.copy->header), read.place->digits));
    return true;
}

} // namespace vermilion::ui
