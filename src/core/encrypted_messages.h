// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The texts about a file inside an open encrypted project, which the editor hands over or refuses
// (core/editor_program.h): the status lines, the errors, and the line of --diff.

#pragma once

#include <string>

#include "core/encrypted_place.h"
#include "core/open_messages.h"
#include "core/translate.h"

namespace vermilion {

// T is the file's title, D the project's eight digits (core/encrypted_place.h). A message names
// the project only by its digits, never by a name or by what the file holds.

// The light editor's status line once Vermilion IDE has taken the file:
// "“T” is in an encrypted project: Vermilion IDE opens it."
std::string handed_over_message(const std::string& title);

// The light editor's error when the file cannot be handed over, because of `why` (one of the three
// below): "Could not open “T”" / "It is in an encrypted project, which only Vermilion IDE
// opens, and WHY."
OpenQuestion hand_over_error(const std::string& title, const std::string& why);

// The `why` when no folder of PATH holds the IDE (find_ide(), core/editor_program.h).
inline constexpr const char* kNoIdeReason = tr_later("Vermilion IDE is not installed");

// The `why` when the IDE could not be started: "Vermilion IDE could not be started: REASON".
std::string ide_not_started_reason(const std::string& reason);

// The REASON of ide_not_started_reason() when the IDE started does not appear on the session bus
// in time.
inline constexpr const char* kIdeSilentReason = tr_later("it did not answer in time");

// The `why` when the session bus or the running IDE did not take the file: "Vermilion IDE did not
// take it: REASON".
std::string ide_refused_reason(const std::string& reason);

// The IDE's refusal of a file in `place`: "Could not open “T”" / "“T” is in the encrypted project
// D. Open the project to edit it.", or, when it cannot be told (EncryptedPlace::is_project()),
// "“T” is in an encrypted disk image that was not opened by Vermilion."
OpenQuestion encrypted_open_refusal(const std::string& title, const EncryptedPlace& place);

// Save As to a name inside an encrypted project, refused in both programs: "Could not save
// “T”" / "The name chosen is in the encrypted project D. Files in an encrypted project
// are saved from Vermilion IDE, with the project open."
OpenQuestion encrypted_save_refusal(const std::string& title, const std::string& digits);

// The refusal of a file of --diff on the launch's terminal, with `name` as the user typed it, as
// the other refusals of the command line (core/open_arguments.h): "NAME is in the encrypted
// project D".
std::string encrypted_file_message(const std::string& name, const std::string& digits);

// The status line when the start-up question leaves a recovery copy of the file T for Vermilion
// IDE, neither recovered nor compared: "“T” is in the encrypted project D: its recovery copy is
// kept for Vermilion IDE."
std::string encrypted_copy_message(const std::string& title, const std::string& digits);

} // namespace vermilion
