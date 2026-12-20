// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What tells the two editors apart beyond their application ID: the rules of the light editor and
// of the IDE, as pure functions of the program, so they are tested without a display (M3.0).

#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "core/recovery_store.h"
#include "core/start_choice.h"

namespace vermilion {

// The name the program shows in its windows and in --version: "Vermilion Editor" for the light
// editor, "Vermilion IDE" for the IDE.
const char* program_name(RecoveryProgram program);

// The command that starts the program: "vermilion" or "vermilion-ide".
const char* program_command(RecoveryProgram program);

// Whether the main window starts with one untitled document. The light editor does; the IDE starts
// with the empty window, with no tab.
bool starts_with_blank_page(RecoveryProgram program);

// Whether a start reopens the file tabs of the last quit: in the light editor, a plain start (no
// file on the command line) when `choice` is ReopenTabs; in the IDE, never.
bool reopens_last_tabs(RecoveryProgram program, StartChoice choice, bool plain);

// Whether a confirmed quit writes the program's tabs and its active tab into state.ini. The light
// editor does; the IDE never writes them.
bool keeps_last_tabs(RecoveryProgram program);

// Whether Settings show the On start row: the start choice is the light editor's alone, and the
// IDE keeps [files] on_start as it finds it.
bool has_start_setting(RecoveryProgram program);

// Whether the program takes --make-default and --revert-default. The light editor does; the IDE
// refuses them with default_option_refusal().
bool takes_default_options(RecoveryProgram program);

// The line, with its newline, that refuses `option` in a program that does not take it: the
// program's command, " has no ", the option, ": run ", the light editor's command, a space, the
// option and " instead.", as in "vermilion-ide has no --make-default: run vermilion --make-default
// instead.".
std::string default_option_refusal(RecoveryProgram program, std::string_view option);

// What a program does with a file inside an open encrypted project (core/encrypted_place.h),
// whichever way the file comes: the light editor hands it to the IDE (HandOver) on the session
// bus; the IDE refuses it (Refuse) until it can open the project the file belongs to (M3.3).
// Either way nothing about the file is written: no tab, no recent entry, no recovery copy.
enum class EncryptedFileAction { HandOver, Refuse };

EncryptedFileAction encrypted_file_action(RecoveryProgram program);

// The IDE's application ID: the name it owns on the session bus while it runs.
inline constexpr const char* kIdeApplicationId = "io.github.adamjeremy_sk.VermilionIde";

// Whether the program takes files handed to it on the session bus (GApplication's Open, which
// needs G_APPLICATION_HANDLES_OPEN): the IDE does, from the light editor's hand-over, which never
// puts the file's path on a command line; the light editor does not.
bool takes_handed_over_files(RecoveryProgram program);

// The IDE's program file found on `search_path`, the value of PATH: the first of its folders, in
// order, that holds a regular, executable file named program_command(RecoveryProgram::Ide). Only
// absolute folders are searched, since an empty or relative element names the working folder,
// where anyone may have left a program of that name. Nothing when no folder holds one.
std::optional<std::string> find_ide(std::string_view search_path);

} // namespace vermilion
