// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The start both editor programs share (run_program): early_answer.cpp answers the options taken
// before GTK starts; otherwise this registers the resources, makes what lives for the session
// (AppState) in its order, runs the GtkApplication of its ProgramInfo, sends each launch on and
// takes the session down.
// What belongs here: what lives for the session, the order it is made and destroyed in, and where
// each launch goes. A member of AppState with its making and teardown, a branch of a launch handler
// that hands the launch to one call elsewhere, a call to a hook of ProgramInfo, or a function about
// order or lifetime may be added. Checks, messages, printing, dialogs, files, processes and
// anything only one program uses go into files of their own.

#include <gtk/gtk.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/colour_mode.h"
#include "core/diff_arguments.h"
#include "core/early_option.h"
#include "core/editor_program.h"
#include "core/editor_settings.h"
#include "core/launch_arguments.h"
#include "core/log.h"
#include "core/settings_file.h"
#include "core/start_timing.h"
#include "ui/command_line.h"
#include "ui/diff_appearance.h"
#include "ui/diff_launcher.h"
#include "ui/early_answer.h"
#include "ui/font_style.h"
#include "ui/gtkx/object_ptr.h"
#include "ui/gtkx/signal.h"
#include "ui/main_window.h"
#include "ui/manual_library.h"
#include "ui/program.h"
#include "ui/start_language.h"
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

// The theme the program starts in: the choice of settings.ini. The two system choices count as
// light here; the main window or the diff window's own look gives the desktop's answer
// (SystemTheme) before the first window is shown.
vermilion::Theme start_theme() {
    return vermilion::resolve_theme(saved_settings().colour_mode, vermilion::SystemHints{});
}

// The stylesheet, the editor font and the icon, once, before the program's first window (the
// main window, or the diff window alone).
void prepare_look(GtkApplication* app, AppState& state) {
    if (state.prepared) {
        return;
    }
    state.prepared = true;
    // Null when a stylesheet is missing (logged): the program then runs with the desktop's look.
    state.style = vermilion::ui::Style::install(start_theme());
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

// Files handed over on the session bus (GApplication's Open; the IDE only, from the light
// editor's hand-over): opened as files of the command line are, so each is looked at first.
void on_open(GtkApplication* app, GFile** files, int count, AppState& state) {
    std::vector<std::string> paths;
    for (int i = 0; i < count; ++i) {
        std::unique_ptr<char, decltype(&g_free)> path(g_file_get_path(files[i]), &g_free);
        if (path) {
            paths.emplace_back(path.get());
        }
    }
    show_window(app, state, false).open_command_line(paths, {});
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
        state.command_line->compare(cmdline);
        return 0;
    }
    if (launch.files.empty()) {
        g_application_activate(app);
        return 0;
    }
    state.command_line->handle(cmdline);
    return 0;
}

} // namespace

namespace vermilion::ui {

int run_program(const ProgramInfo& info, int argc, char** argv) {
    start_language();
    // Before GTK starts, so these need no display and never reach a running editor.
    const vermilion::EarlyOption early = vermilion::early_option(argc, argv);
    if (early != vermilion::EarlyOption::None) {
        return answer_early(early, info);
    }
    // The name every window shows (ui/window_title.h), set once for the process.
    g_set_application_name(vermilion::program_name(info.program));
    vermilion_register_resource();
    vermilion_manual_register_resource();
    AppState state;
    state.info = &info;
    vermilion::gtkx::ObjectPtr<GtkApplication> app =
        vermilion::gtkx::ObjectPtr<GtkApplication>::adopt(gtk_application_new(
            info.application_id,
            static_cast<GApplicationFlags>(G_APPLICATION_HANDLES_COMMAND_LINE |
                                           (vermilion::takes_handed_over_files(info.program)
                                                ? G_APPLICATION_HANDLES_OPEN
                                                : 0))));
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
    vermilion::gtkx::SignalConnection open =
        vermilion::gtkx::connect<void(GtkApplication*, GFile**, int, const char*)>(
            application, "open",
            [&state](GtkApplication* active, GFile** files, int count, const char*) {
                on_open(active, files, count, state);
            });
    vermilion::gtkx::SignalConnection command_line =
        vermilion::gtkx::connect<int(GApplication*, GApplicationCommandLine*)>(
            application, "command-line",
            [&state](GApplication* launched, GApplicationCommandLine* cmdline) {
                return on_command_line(launched, cmdline, state);
            });
    int status = g_application_run(G_APPLICATION(application), argc, argv);
    if (status == 0) {
        status = state.command_line->exit_status();
    }
    // Its launches hold the application; they let go while the application still exists.
    state.command_line.reset();
    // The diff window's own look goes before the launcher it borrows.
    state.diff_look.reset();
    // A diff window that is still open goes while the application still exists.
    state.diff.reset();
    return status;
}

} // namespace vermilion::ui
