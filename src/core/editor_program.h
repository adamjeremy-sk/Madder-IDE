// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What a program built on the editor says of itself: its names, its folders and its rules. The
// editor knows no program by name but its own, whose values are the defaults here; another one
// states its own when it starts (ui/program.h), so its differences live with it and not here.

#pragma once

#include <string>
#include <string_view>

#include "core/start_choice.h"

namespace vermilion {

struct EditorProgram {
    // The name in its windows and in --version.
    std::string name = "Vermilion Editor";
    // The short name, for the middle of a sentence and the labels of Settings.
    std::string short_name = "Vermilion";
    // Its version (--version, About); empty for the version of this build (core/version.h).
    std::string version;
    // Its website, in About.
    std::string website = "https://github.com/adamjeremy-sk/Vermilion-Editor";
    // The command that starts it.
    std::string command = "vermilion";
    // The name of its folder below each of the person's folders (settings, state, cache) and of
    // its translations (FOLDER.mo): two programs with different ones share nothing.
    std::string folder = "vermilion";
    // Its recovery folder (core/recovery_store.h) and its group in state.ini. Never changed for a
    // program that has been released: the copies and the tabs people have lie under it.
    std::string group = "light";
    // Whether the main window starts with one untitled document, or else empty, with no tab.
    bool starts_with_blank_page = true;
    // Whether it keeps its file tabs at a quit, and so can reopen them at a start and shows the
    // On start setting. One that does not leaves [files] on_start and its tabs as it finds them.
    bool keeps_tabs = true;
    // Whether it takes --make-default and --revert-default, or else refuses them with
    // default_option_refusal().
    bool takes_default_options = true;
};

// The program that is running: Vermilion Editor until set_program() has named another, as in the
// tests. The reference holds as long as the process.
const EditorProgram& program();

// Names the running program. Once, before anything else of the program runs (run_program() does
// it), since other threads read it later without a lock.
void set_program(EditorProgram program);

// Whether a start of `program` reopens the file tabs of the last quit: a plain start (no file on
// the command line) of a program that keeps them, when `choice` is ReopenTabs.
bool reopens_tabs(const EditorProgram& program, StartChoice choice, bool plain);

// The line, with its newline, that refuses `option` in a program that does not take it: its
// command, " has no " and the option, as in "other-editor has no --make-default.".
std::string default_option_refusal(const EditorProgram& program, std::string_view option);

} // namespace vermilion
