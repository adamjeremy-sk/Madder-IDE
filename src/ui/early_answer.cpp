// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The answers a program gives before GTK starts (ui/early_answer.h): the usage, the version line
// and the default programs' changes or their refusal, on standard output and standard error.

#include "ui/early_answer.h"

#include <glib.h>

#include <cerrno>
#include <cstdio>
#include <string>
#include <string_view>

#include "core/default_apps.h"
#include "core/early_option.h"
#include "core/editor_program.h"
#include "core/recovery_store.h"
#include "core/translate.h"
#include "core/version.h"
#include "ui/program.h"

namespace {

// Writes `text` to standard output. Returns 0, or 1 with a line on standard error when standard
// output does not take the whole text.
int print_out(const std::string& text) {
    if (std::fputs(text.c_str(), stdout) == EOF || std::fflush(stdout) != 0) {
        const std::string reason = g_strerror(errno);
        const std::string line = vermilion::fill(
            vermilion::tr("Could not write to standard output: {reason}"), {{"reason", reason}});
        std::fprintf(stderr, "%s\n", line.c_str());
        return 1;
    }
    return 0;
}

// --make-default and --revert-default (core/default_apps.h): the program's desktop ID and its
// group in state.ini name the record; the outcome's error goes to standard error, then its output
// to standard output.
int change_defaults(vermilion::EarlyOption option, const vermilion::ui::ProgramInfo& info) {
    const std::string own_id = std::string(info.application_id) + ".desktop";
    const char* group = vermilion::recovery_program_name(info.program);
    const vermilion::DefaultsOutcome outcome = option == vermilion::EarlyOption::MakeDefault
                                                   ? vermilion::make_default(own_id, group)
                                                   : vermilion::revert_default(own_id, group);
    std::fputs(outcome.err.c_str(), stderr);
    const int written = print_out(outcome.out);
    return outcome.status != 0 ? outcome.status : written;
}

// --make-default or --revert-default in a program that does not take them
// (core/editor_program.h): one line on standard error and status 1, with nothing changed.
int refuse_default_option(vermilion::EarlyOption option, const vermilion::ui::ProgramInfo& info) {
    const std::string_view name = option == vermilion::EarlyOption::MakeDefault
                                      ? vermilion::kMakeDefaultOption
                                      : vermilion::kRevertDefaultOption;
    std::fputs(vermilion::default_option_refusal(info.program, name).c_str(), stderr);
    return 1;
}

} // namespace

namespace vermilion::ui {

// The answer to an early option (core/early_option.h): the usage for Help, the version line for
// Version, the default-program changes for the two default options, or their refusal in a program
// that does not take them. None is not answered here.
int answer_early(vermilion::EarlyOption option, const vermilion::ui::ProgramInfo& info) {
    switch (option) {
    case vermilion::EarlyOption::Help:
        return print_out(info.usage ? vermilion::tr(info.usage) : "");
    case vermilion::EarlyOption::Version:
        return print_out(vermilion::version_line(vermilion::program_name(info.program)) + "\n");
    case vermilion::EarlyOption::MakeDefault:
    case vermilion::EarlyOption::RevertDefault:
        if (!vermilion::takes_default_options(info.program)) {
            return refuse_default_option(option, info);
        }
        return change_defaults(option, info);
    case vermilion::EarlyOption::None:
        break;
    }
    return 0;
}

} // namespace vermilion::ui
