// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The command line of a launch: its files, the questions on the terminal, the files created, and
// the two files of `vermilion --diff`.

#pragma once

#include <gio/gio.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/diff_arguments.h"

namespace vermilion::ui {

// Handles the "command-line" signal for launches that name files (a launch without arguments is
// the caller's business). The names of a launch are looked at on worker threads (ArgumentLooks,
// LB-31); once every one has answered, or none has for kSilentLaunchMs, the launch is sorted with
// make_open_request(), a silent name among the files to open; folders and other
// entries that cannot be opened are refused on the launching terminal; a name that does not exist
// is asked about on that terminal (Y/n) and the file is created on a yes. The questions are read
// asynchronously, so the main loop (and a window that is already open) keeps running while one
// waits. Without a terminal nothing is asked or created. Every line printed on the terminal shows
// the control characters of the names in it as escapes (core/terminal_text.h, LB-6); the status
// bar gets the messages as they are.
class CommandLineHandler {
public:
    struct Result {
        std::vector<std::string> paths;    // the files to open, in argument order
        std::vector<std::string> messages; // one line each for the status bar, in the order told
    };
    using Done = std::function<void(const Result&)>;
    // The two files of an accepted `vermilion --diff` launch, and `read`, which lets the launch go:
    // it is called once, when both files have been read (amendment A2: the launching process
    // waits until then). `read` may outlive the handler; dropped without a call, it lets the launch
    // go too.
    using Compare = std::function<void(const DiffFiles& files, std::function<void()> read)>;

    // `app` is borrowed and must outlive this object. `done` runs on the main loop once per
    // launch, when every name has been looked at and every question of that launch is answered.
    // `compare` (not empty) runs once for each launch that compare() accepts.
    CommandLineHandler(GApplication* app, Done done, Compare compare);
    ~CommandLineHandler();

    CommandLineHandler(const CommandLineHandler&) = delete;
    CommandLineHandler& operator=(const CommandLineHandler&) = delete;

    // Takes up one launch with at least one argument after the program name. `cmdline` is
    // borrowed: the handler takes its own reference and drops it when the launch is done, which
    // lets the launching process end. The application is held until then.
    void handle(GApplicationCommandLine* cmdline);

    // Takes up one launch with kDiffOption among its options (core/launch_arguments.h): its file
    // names are looked at and checked with make_diff_files(), each resolved against the launch's
    // own working folder; when one is silent for kSilentCompareMs, a line on the terminal says so,
    // and the launch goes on waiting. Refused: every refusal is printed on the launch's terminal
    // (standard error), nothing else is done and the launch's exit status is 1. Accepted: `compare`
    // is called with the files and a `read` that keeps a reference on `cmdline` until it is called,
    // and the status is 0. Nothing is asked and nothing is created.
    void compare(GApplicationCommandLine* cmdline);

    // 1 once a comparison was refused that this very process was launched for, else 0:
    // g_application_run() has only the status that the signal's handler returned.
    int exit_status() const { return exit_status_; }

    // How long a launch waits for names that do not answer before the others open, and how long a
    // comparison waits before it says so.
    static constexpr unsigned kSilentLaunchMs = 500;
    static constexpr unsigned kSilentCompareMs = 5000;

private:
    class Launch;
    class Comparison;
    // Forgets the launches and the comparisons that have ended.
    void drop_finished();

    GApplication* app_; // borrowed
    Done done_;
    Compare compare_;
    std::vector<std::unique_ptr<Launch>> launches_; // the finished ones go at the next launch
    std::vector<std::unique_ptr<Comparison>> comparisons_; // as launches_
    int exit_status_ = 0;                                  // exit_status()
};

} // namespace vermilion::ui
