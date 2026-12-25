// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The running program's own words, and the two answers that follow from them.

#include "core/editor_program.h"

#include <string>
#include <utility>

#include "core/translate.h"

namespace vermilion {

namespace {

EditorProgram& running() {
    static EditorProgram program;
    return program;
}

} // namespace

const EditorProgram& program() {
    return running();
}

void set_program(EditorProgram program) {
    running() = std::move(program);
}

bool reopens_tabs(const EditorProgram& program, StartChoice choice, bool plain) {
    return program.keeps_tabs && plain && choice == StartChoice::ReopenTabs;
}

std::string default_option_refusal(const EditorProgram& program, std::string_view option) {
    return fill(tr("{program} has no {option}."),
                {{"program", program.command}, {"option", std::string(option)}}) +
           "\n";
}

} // namespace vermilion
