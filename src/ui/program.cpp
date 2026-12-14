// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The start of an editor program (run_program): answers --help, -h, --version, --make-default and
// --revert-default before GTK starts; otherwise registers the resources, creates the
// GtkApplication of its ProgramInfo, and answers the activation and the command line of each
// launch.

#include <gtk/gtk.h>

#include <cerrno>
#include <cstdio>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "core/colour_mode.h"
#include "core/default_apps.h"
#include "core/diff_arguments.h"
#include "core/early_option.h"
#include "core/editor_program.h"
#include "core/editor_settings.h"
#include "core/launch_arguments.h"
#include "core/log.h"
#include "core/settings_file.h"
#include "core/start_timing.h"
#include "core/version.h"
#include "ui/command_line.h"
#include "ui/diff_appearance.h"
#include "ui/diff_launcher.h"
#include "ui/font_style.h"
#include "ui/gtkx/object_ptr.h"
#include "ui/gtkx/signal.h"
#include "ui/main_window.h"
#include "ui/manual_library.h"
#include "ui/program.h"
#include "ui/start_report.h"
#include "ui/style.h"
#include "vermilion_manual.h"
#include "vermilion_resources.h"

namespace {

struct AppState {
    // Set once the look of the program is installed (prepare_look).
    bool prepared = false;
    // The program being run (run_program), which outlives the application.
    const vermilion::ui::ProgramInfo* info = nullptr;
    // Declared first, so it is destroyed last, after the windows.
    std::unique_ptr<vermilion::ui::Style> style;
    // After the style (its rule wins a tie), so it is destroyed before it.
    std::unique_ptr<vermilion::ui::FontStyle> font_style;
    // The manual, read in the background once the first window is shown; before the window, so it
    // is destroyed after it (the help window reads its pages).
    vermilion::ui::ManualLibrary manual;
    // The one diff window of the program and its comparisons (M2.6), made with the application;
    // before the window, which borrows it, so it is destroyed after it.
    std::unique_ptr<vermilion::ui::DiffLauncher> diff;
    // The look of the program while the diff window is its only window (amendment A15); it borrows
    // the style, the font style and the launcher, so it comes after them.
    std::unique_ptr<vermilion::ui::DiffAppearance> diff_look;
    std::unique_ptr<vermilion::ui::MainWindow> window;
    // The start-up lines of the program's first main window; after the window and the manual,
    // so it is destroyed before them.
    std::unique_ptr<vermilion::ui::StartReport> start_report;
    vermilion::gtkx::SignalConnection window_destroy;
    std::unique_ptr<vermilion::ui::CommandLineHandler> command_line;
};

// The settings as settings.ini holds them now. A missing or damaged file gives the defaults; the
// main window reports a damaged file.
vermilion::EditorSettings saved_settings() {
    vermilion::SettingsFile file(vermilion::SettingsFile::default_path());
    file.load();
    return vermilion::load_settings(file);
}

// Whether the program starts dark: the colour mode of settings.ini. Follow system counts as light
// here; the main window or the diff window's own look gives the desktop's answer (SystemTheme)
// before the first window is shown.
bool start_dark() {
    return vermilion::resolve_dark(saved_settings().colour_mode, vermilion::SystemHints{});
}

// The stylesheet, the editor font and the icon, once, before the program's first window (the
// main window, or the diff window alone).
void prepare_look(GtkApplication* app, AppState& state) {
    if (state.prepared) {
        return;
    }
    state.prepared = true;
    // Null when a stylesheet is missing (logged): the program then runs with the desktop's look.
    state.style = vermilion::ui::Style::install(start_dark());
    // Null without a display (logged): the text then keeps the system monospace font.
    state.font_style = vermilion::ui::FontStyle::install();
    // The icon is named after the application ID; GTK picks the size (badge in the title bar).
    gtk_window_set_default_icon_name(g_application_get_application_id(G_APPLICATION(app)));
}

// Without a main window the diff window takes its look from the settings and the desktop itself
// (amendment A15); a main window gives it its look while it exists.
void follow_look_alone(AppState& state) {
    if (state.window == nullptr && state.diff_look == nullptr) {
        state.diff_look = std::make_unique<vermilion::ui::DiffAppearance>(
            state.style.get(), state.font_style.get(), *state.diff, saved_settings(), true);
    }
}

// Brings the window forward; the first call creates it and starts it. `plain` is a start without
// files (an activation): only then may the tabs of the last quit reopen (MainWindow::start).
vermilion::ui::MainWindow& show_window(GtkApplication* app, AppState& state, bool plain) {
    if (state.window) {
        state.window->present();
        return *state.window;
    }
    prepare_look(app, state);
    // From here on the main window gives the diff window its look.
    state.diff_look.reset();
    // The window shows File > Open Recent in the section of the menu bar just installed.
    vermilion::gtkx::ObjectPtr<GMenu> recent_section =
        vermilion::ui::MainWindow::install_menus_and_shortcuts(app);
    state.window = std::make_unique<vermilion::ui::MainWindow>(
        app, state.style.get(), state.font_style.get(), state.manual, *state.diff,
        recent_section.get(), state.info->program);
    // The C++ side of the window goes when GTK destroys the window. An open diff window that is
    // not transient for it (one that `vermilion --diff` opened alone) stays, and the program with
    // it, so it takes its own look again.
    GtkWindow* main_window = state.window->window();
    state.window_destroy = vermilion::gtkx::connect<void(GtkWidget*)>(
        main_window, "destroy", [&state, main_window](GtkWidget*) {
            state.window.reset();
            vermilion::ui::DiffWindow* open = state.diff->window();
            if (open != nullptr && gtk_window_get_transient_for(open->window()) != main_window) {
                follow_look_alone(state);
            }
        });
    state.window->present();
    // The question about the recovery copies of an earlier run comes once the window is shown,
    // then the tabs of the last quit when Settings ask for them.
    state.window->start(plain);
    // The start-up lines, seen under G_MESSAGES_DEBUG=vermilion, for the
    // first main window only. Everything that window does not need to draw is prepared once it
    // has painted its first frame and the main loop is idle, unless VERMILION_NO_WARMUPS asks
    // for a start without the warm-ups.
    if (state.start_report == nullptr) {
        state.start_report = std::make_unique<vermilion::ui::StartReport>(
            main_window, state.manual,
            [](const std::string& line) { vermilion::logging::debug(line); },
            &vermilion::process_age_ms,
            [&state] {
                if (!vermilion::warmups_off(g_getenv(vermilion::kNoWarmupsVariable))) {
                    state.manual.prepare_when_idle();
                }
            });
    }
    return *state.window;
}

void on_activate(GtkApplication* app, AppState& state) {
    show_window(app, state, true);
}

// An accepted `vermilion --diff FILE1 FILE2` (amendment A2): the diff window shows the two files,
// over the main window when there is one (as Compare with Disk), else alone with its own look.
// Each comparison (the first and every Refresh) reads both paths again with the launcher's
// long-line limit of that moment.
void compare_files(GtkApplication* app, AppState& state, const vermilion::DiffFiles& files,
                   std::function<void()> read) {
    prepare_look(app, state);
    follow_look_alone(state);
    vermilion::ui::DiffLauncher::Request request;
    request.parent = state.window ? state.window->window() : nullptr;
    request.left_label = files.left.name;
    request.right_label = files.right.name;
    vermilion::ui::DiffLauncher* launcher = state.diff.get();
    request.take = [launcher, files]() -> std::optional<vermilion::DiffRequest> {
        return vermilion::files_request(files, launcher->long_line_limit());
    };
    request.read = std::move(read);
    state.diff->compare(std::move(request));
}

// The arguments are sorted by split_launch_arguments() (core/launch_arguments.h). A launch with
// --diff among its options goes to the command-line handler's compare(), which calls
// compare_files() for two good files; a launch with neither the option nor a file is an
// activation; a launch with files goes to the handler, which calls show_window() when its
// questions are answered. --help, -h, --version, --make-default and --revert-default never get
// here: run_program answers them before the application exists. GApplication parses no options of
// ours; it drops a "--" that protects nothing, which changes no file name.
int on_command_line(GApplication* app, GApplicationCommandLine* cmdline, AppState& state) {
    int argc = 0;
    gchar** argv = g_application_command_line_get_arguments(cmdline, &argc);
    const vermilion::LaunchArguments launch = vermilion::split_launch_arguments(argc, argv);
    g_strfreev(argv);
    if (launch.diff) {
        return state.command_line->compare(cmdline);
    }
    if (launch.files.empty()) {
        g_application_activate(app);
        return 0;
    }
    state.command_line->handle(cmdline);
    return 0;
}

// Writes `text` to standard output. Returns 0, or 1 with a line on standard error when standard
// output does not take the whole text.
int print_out(const std::string& text) {
    if (std::fputs(text.c_str(), stdout) == EOF || std::fflush(stdout) != 0) {
        std::fprintf(stderr, "Could not write to standard output: %s\n", g_strerror(errno));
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

// The answer to an early option (core/early_option.h): the usage for Help, the version line for
// Version, the default-program changes for the two default options. None is not answered here.
int answer_early(vermilion::EarlyOption option, const vermilion::ui::ProgramInfo& info) {
    switch (option) {
    case vermilion::EarlyOption::Help:
        return print_out(info.usage ? info.usage : "");
    case vermilion::EarlyOption::Version:
        return print_out(vermilion::version_line(vermilion::program_name(info.program)) + "\n");
    case vermilion::EarlyOption::MakeDefault:
    case vermilion::EarlyOption::RevertDefault:
        return change_defaults(option, info);
    case vermilion::EarlyOption::None:
        break;
    }
    return 0;
}

} // namespace

namespace vermilion::ui {

int run_program(const ProgramInfo& info, int argc, char** argv) {
    // Before GTK starts, so these need no display and never reach a running editor.
    const vermilion::EarlyOption early = vermilion::early_option(argc, argv);
    if (early != vermilion::EarlyOption::None) {
        return answer_early(early, info);
    }
    vermilion_register_resource();
    vermilion_manual_register_resource();
    AppState state;
    state.info = &info;
    vermilion::gtkx::ObjectPtr<GtkApplication> app =
        vermilion::gtkx::ObjectPtr<GtkApplication>::adopt(
            gtk_application_new(info.application_id, G_APPLICATION_HANDLES_COMMAND_LINE));
    g_application_set_option_context_parameter_string(G_APPLICATION(app.get()), "[FILE...]");
    GtkApplication* application = app.get();
    state.diff = std::make_unique<vermilion::ui::DiffLauncher>(application);
    state.command_line = std::make_unique<vermilion::ui::CommandLineHandler>(
        G_APPLICATION(application),
        [application, &state](const vermilion::ui::CommandLineHandler::Result& result) {
            show_window(application, state, false).open_command_line(result.paths, result.messages);
        },
        [application, &state](const vermilion::DiffFiles& files, std::function<void()> read) {
            compare_files(application, state, files, std::move(read));
        });
    vermilion::gtkx::SignalConnection activate = vermilion::gtkx::connect<void(GtkApplication*)>(
        application, "activate", [&state](GtkApplication* active) { on_activate(active, state); });
    vermilion::gtkx::SignalConnection command_line =
        vermilion::gtkx::connect<int(GApplication*, GApplicationCommandLine*)>(
            application, "command-line",
            [&state](GApplication* launched, GApplicationCommandLine* cmdline) {
                return on_command_line(launched, cmdline, state);
            });
    int status = g_application_run(G_APPLICATION(application), argc, argv);
    // Its launches hold the application; they let go while the application still exists.
    state.command_line.reset();
    // The diff window's own look goes before the launcher it borrows.
    state.diff_look.reset();
    // A diff window that is still open goes while the application still exists.
    state.diff.reset();
    return status;
}

} // namespace vermilion::ui
