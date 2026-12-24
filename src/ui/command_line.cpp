// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The command line of a launch: its files, the questions on the terminal, the files created, and
// the two files of `vermilion --diff`.

#include "ui/command_line.h"

#include <unistd.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

#include "core/create_questions.h"
#include "core/launch_arguments.h"
#include "core/open_arguments.h"
#include "core/open_messages.h"
#include "core/terminal_text.h"
#include "core/translate.h"
#include "ui/argument_looks.h"
#include "ui/gtkx/async_guard.h"
#include "ui/gtkx/object_ptr.h"
#include "ui/gtkx/string.h"

namespace vermilion::ui {

namespace {

// A terminal shows a readable "fd" property; a pipe (or a launch without one) has no such
// property or a negative descriptor.
bool is_terminal(GInputStream* stream) {
    if (stream == nullptr) {
        return false;
    }
    if (g_object_class_find_property(G_OBJECT_GET_CLASS(stream), "fd") == nullptr) {
        return false;
    }
    int fd = -1;
    g_object_get(stream, "fd", &fd, nullptr);
    return fd >= 0 && isatty(fd) == 1;
}

// Prints `text` on the launch's terminal, on standard error when `error` is true, with its control
// characters made visible (core/terminal_text.h; LB-6), then `end` as it is. Every line this file
// prints goes through here, so that no file name reaches the terminal as it was typed.
void print_line(GApplicationCommandLine* cmdline, bool error, const std::string& text,
                const char* end) {
    const std::string line = terminal_text(text) + end;
    if (error) {
        g_application_command_line_printerr(cmdline, "%s", line.c_str());
    } else {
        g_application_command_line_print(cmdline, "%s", line.c_str());
    }
}

// The file names of the launch (split_launch_arguments(), core/launch_arguments.h), in argument
// order, each resolved against the launch's own working folder. A location that is not a local
// file has no path.
std::vector<ArgumentFile> argument_files(GApplicationCommandLine* cmdline) {
    std::vector<ArgumentFile> arguments;
    int argc = 0;
    std::unique_ptr<gchar*, decltype(&g_strfreev)> argv(
        g_application_command_line_get_arguments(cmdline, &argc), &g_strfreev);
    const LaunchArguments launch = split_launch_arguments(argc, argv.get());
    for (const std::string& name : launch.files) {
        auto file = gtkx::ObjectPtr<GFile>::adopt(
            g_application_command_line_create_file_for_arg(cmdline, name.c_str()));
        ArgumentFile argument;
        argument.name = gtkx::take_string(g_filename_display_name(name.c_str()));
        std::string path = gtkx::take_string(g_file_get_path(file.get()));
        if (!path.empty()) {
            argument.path = path;
        }
        arguments.push_back(std::move(argument));
    }
    return arguments;
}

} // namespace

class CommandLineHandler::Launch {
public:
    Launch(CommandLineHandler& owner, GApplicationCommandLine* cmdline)
        : owner_(owner), cmdline_(gtkx::ObjectPtr<GApplicationCommandLine>::ref(cmdline)) {
        g_application_hold(owner_.app_);
    }

    ~Launch() { release(); }

    Launch(const Launch&) = delete;
    Launch& operator=(const Launch&) = delete;

    bool finished() const { return finished_; }

    void start();

private:
    static void on_line(GObject* source, GAsyncResult* result, gpointer ticket);

    // The names have been looked at: sorts them and asks the first question.
    void on_looked();
    void step();
    void create_current();
    void note(const std::string& message);
    void finish();
    void release();

    CommandLineHandler& owner_;
    gtkx::ObjectPtr<GApplicationCommandLine> cmdline_;
    gtkx::ObjectPtr<GDataInputStream> input_; // empty without a terminal
    std::unique_ptr<ArgumentLooks> looks_;    // until on_looked()
    OpenRequest request_;
    std::unique_ptr<CreateQuestions> questions_;
    std::vector<std::string> messages_;
    bool held_ = true;
    bool finished_ = false;
    gtkx::AsyncGuard<Launch> guard_{this}; // last member, it goes first
};

void CommandLineHandler::Launch::start() {
    looks_ = std::make_unique<ArgumentLooks>(
        argument_files(cmdline_.get()), kSilentLaunchMs,
        ArgumentLooks::Callbacks{[this] { on_looked(); }, [this] { on_looked(); }});
    looks_->start();
}

void CommandLineHandler::Launch::on_looked() {
    request_ = make_open_request(looks_->arguments(), looks_->looks());
    looks_.reset(); // a late answer is not needed: the opener looks at a silent name itself
    for (const std::string& message : request_.messages) {
        note(message);
    }
    auto stdin_stream =
        gtkx::ObjectPtr<GInputStream>::adopt(g_application_command_line_get_stdin(cmdline_.get()));
    std::vector<MissingFile> to_ask;
    if (is_terminal(stdin_stream.get())) {
        input_ =
            gtkx::ObjectPtr<GDataInputStream>::adopt(g_data_input_stream_new(stdin_stream.get()));
        g_data_input_stream_set_newline_type(input_.get(), G_DATA_STREAM_NEWLINE_TYPE_ANY);
        to_ask = request_.missing;
    } else {
        for (const MissingFile& missing : request_.missing) {
            note(missing_no_terminal_message(missing.name));
        }
    }
    questions_ = std::make_unique<CreateQuestions>(std::move(to_ask));
    step();
}

void CommandLineHandler::Launch::step() {
    for (;;) {
        switch (questions_->action()) {
        case QuestionAction::Prompt:
            print_line(cmdline_.get(), false, questions_->prompt(), " ");
            g_data_input_stream_read_line_async(input_.get(), G_PRIORITY_DEFAULT, nullptr,
                                                &Launch::on_line, guard_.ticket());
            return;
        case QuestionAction::Create:
            create_current();
            break;
        case QuestionAction::Finished:
            finish();
            return;
        }
    }
}

void CommandLineHandler::Launch::on_line(GObject* source, GAsyncResult* result, gpointer ticket) {
    GError* raw = nullptr;
    gsize length = 0;
    char* line =
        g_data_input_stream_read_line_finish(G_DATA_INPUT_STREAM(source), result, &length, &raw);
    std::unique_ptr<GError, decltype(&g_error_free)> error(raw, &g_error_free);
    const bool got_line = line != nullptr;
    std::string text = gtkx::take_string(line);
    Launch* self = gtkx::AsyncGuard<Launch>::take(ticket);
    if (self == nullptr || self->finished_) {
        return;
    }
    if (got_line) {
        self->questions_->answer(std::string_view(text));
    } else {
        self->questions_->answer(std::nullopt);
    }
    self->step();
}

void CommandLineHandler::Launch::create_current() {
    const std::string name = questions_->current()->name;
    const std::string path = questions_->current()->path;
    auto file = gtkx::ObjectPtr<GFile>::adopt(g_file_new_for_path(path.c_str()));
    GError* raw = nullptr;
    auto stream = gtkx::ObjectPtr<GFileOutputStream>::adopt(
        g_file_create(file.get(), G_FILE_CREATE_NONE, nullptr, &raw));
    std::unique_ptr<GError, decltype(&g_error_free)> error(raw, &g_error_free);
    if (!stream) {
        note(fill(tr("Could not create {path}: {reason}"),
                  {{"path", name}, {"reason", error ? error->message : tr("unknown error")}}));
        questions_->created(false);
        return;
    }
    g_output_stream_close(G_OUTPUT_STREAM(stream.get()), nullptr, nullptr);
    questions_->created(true);
}

void CommandLineHandler::Launch::note(const std::string& message) {
    print_line(cmdline_.get(), true, message, "\n");
    messages_.push_back(message);
}

void CommandLineHandler::Launch::finish() {
    if (finished_) {
        return;
    }
    finished_ = true;
    Result result;
    result.paths = paths_to_open(request_, questions_->results());
    result.messages = messages_;
    input_.reset();
    owner_.done_(result);
    g_application_command_line_set_exit_status(cmdline_.get(), 0);
    // The launching process may end now that the launch is done.
    cmdline_.reset();
    release();
}

void CommandLineHandler::Launch::release() {
    if (held_) {
        held_ = false;
        g_application_release(owner_.app_);
    }
}

// One launch with --diff, until both names have answered.
class CommandLineHandler::Comparison {
public:
    Comparison(CommandLineHandler& owner, GApplicationCommandLine* cmdline)
        : owner_(owner), cmdline_(gtkx::ObjectPtr<GApplicationCommandLine>::ref(cmdline)),
          looks_(argument_files(cmdline), kSilentCompareMs,
                 ArgumentLooks::Callbacks{[this] { on_looked(); }, [this] { on_silent(); }}) {
        g_application_hold(owner_.app_);
        looks_.start();
    }

    ~Comparison() { release(); }

    Comparison(const Comparison&) = delete;
    Comparison& operator=(const Comparison&) = delete;

    bool finished() const { return !held_; }

private:
    void on_silent() { print_line(cmdline_.get(), true, waiting_message(looks_.waiting()), "\n"); }
    void on_looked();
    void release();

    CommandLineHandler& owner_;
    gtkx::ObjectPtr<GApplicationCommandLine> cmdline_;
    bool held_ = true;
    ArgumentLooks looks_; // last, so that no answer comes while the rest goes
};

void CommandLineHandler::Comparison::on_looked() {
    const DiffFiles files = make_diff_files(looks_.arguments(), looks_.looks());
    if (files.messages.empty()) {
        // The launching process waits while a reference on its command line is held.
        auto held = std::make_shared<gtkx::ObjectPtr<GApplicationCommandLine>>(std::move(cmdline_));
        owner_.compare_(files, [held] { held->reset(); });
        release();
        return;
    }
    for (const std::string& message : files.messages) {
        print_line(cmdline_.get(), true, message, "\n");
    }
    g_application_command_line_set_exit_status(cmdline_.get(), 1);
    if (g_application_command_line_get_is_remote(cmdline_.get()) == FALSE) {
        owner_.exit_status_ = 1;
    }
    cmdline_.reset();
    release();
}

void CommandLineHandler::Comparison::release() {
    if (held_) {
        held_ = false;
        g_application_release(owner_.app_);
    }
}

CommandLineHandler::CommandLineHandler(GApplication* app, Done done, Compare compare)
    : app_(app), done_(std::move(done)), compare_(std::move(compare)) {}

CommandLineHandler::~CommandLineHandler() = default;

void CommandLineHandler::drop_finished() {
    const auto finished = [](const auto& launch) { return launch->finished(); };
    launches_.erase(std::remove_if(launches_.begin(), launches_.end(), finished), launches_.end());
    comparisons_.erase(std::remove_if(comparisons_.begin(), comparisons_.end(), finished),
                       comparisons_.end());
}

void CommandLineHandler::handle(GApplicationCommandLine* cmdline) {
    drop_finished();
    launches_.push_back(std::make_unique<Launch>(*this, cmdline));
    launches_.back()->start();
}

void CommandLineHandler::compare(GApplicationCommandLine* cmdline) {
    drop_finished();
    comparisons_.push_back(std::make_unique<Comparison>(*this, cmdline));
}

} // namespace vermilion::ui
