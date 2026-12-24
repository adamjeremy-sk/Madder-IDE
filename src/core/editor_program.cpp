// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The rules that tell the light editor and the IDE apart, each a switch over the program.

#include "core/editor_program.h"

#include <string>

#include "core/translate.h"

namespace vermilion {

const char* program_name(RecoveryProgram program) {
    switch (program) {
    case RecoveryProgram::Light:
        return "Vermilion Editor";
    case RecoveryProgram::Ide:
        return "Vermilion IDE";
    }
    return "Vermilion Editor";
}

const char* program_command(RecoveryProgram program) {
    switch (program) {
    case RecoveryProgram::Light:
        return "vermilion";
    case RecoveryProgram::Ide:
        return "vermilion-ide";
    }
    return "vermilion";
}

bool starts_with_blank_page(RecoveryProgram program) {
    switch (program) {
    case RecoveryProgram::Light:
        return true;
    case RecoveryProgram::Ide:
        return false;
    }
    return false;
}

bool reopens_last_tabs(RecoveryProgram program, StartChoice choice, bool plain) {
    switch (program) {
    case RecoveryProgram::Light:
        return plain && choice == StartChoice::ReopenTabs;
    case RecoveryProgram::Ide:
        return false;
    }
    return false;
}

bool keeps_last_tabs(RecoveryProgram program) {
    switch (program) {
    case RecoveryProgram::Light:
        return true;
    case RecoveryProgram::Ide:
        return false;
    }
    return false;
}

bool has_start_setting(RecoveryProgram program) {
    switch (program) {
    case RecoveryProgram::Light:
        return true;
    case RecoveryProgram::Ide:
        return false;
    }
    return false;
}

bool takes_default_options(RecoveryProgram program) {
    switch (program) {
    case RecoveryProgram::Light:
        return true;
    case RecoveryProgram::Ide:
        return false;
    }
    return false;
}

std::string default_option_refusal(RecoveryProgram program, std::string_view option) {
    const std::string run =
        std::string(program_command(RecoveryProgram::Light)) + " " + std::string(option);
    return fill(tr("{program} has no {option}: run {command} instead."),
                {{"program", program_command(program)},
                 {"option", std::string(option)},
                 {"command", run}}) +
           "\n";
}

} // namespace vermilion
