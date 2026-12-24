// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Builds the main window, wires its parts together and keeps the actions' enabled state current;
// the commands of its menus and keys are in main_window_commands.cpp.

#include "ui/main_window.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "core/diff_disk.h"
#include "core/editor_program.h"
#include "core/editor_settings.h"
#include "core/encrypted_messages.h"
#include "core/recovery_store.h"
#include "ui/editor_page.h"
#include "ui/glib_timer.h"
#include "ui/gtkx/object_ptr.h"
#include "ui/recent_forget.h"
#include "ui/start_size.h"
#include "ui/window_actions.h"
#include "ui/window_shortcuts.h"
#include "ui/window_title.h"

namespace vermilion::ui {

namespace {

constexpr const char* kMenuResource = "/io/github/adamjeremy_sk/Vermilion/menus.ui";

// Commands that need an open document; greyed out in the blank window.
constexpr const char* kDocumentActions[] = {"close-tab",  "copy",     "select-all",
                                            "replace",    "next-tab", "previous-tab",
                                            "go-to-line", "print",    "print-preview"};

// Commands that change the text, the view or the search: also greyed out while a Replace All job
// runs, which has locked the text and is using the search. Replace stays on, because it only
// brings the Replace window, where Cancel is, forward.
constexpr const char* kEditingActions[] = {"undo", "redo",      "cut",           "paste",
                                           "find", "find-next", "find-previous", "word-wrap"};

// Commands that write the document or change its format: also greyed out while it loads or
// saves, and for a read-only document. Reopen as and Reload from Disk are set in update_state():
// they need a file and an idle document.
constexpr const char* kWriteActions[] = {
    "save",         "save-as",        "save-encoding",    "line-ending",
    "move-line-up", "move-line-down", "insert-page-break"};

} // namespace

gtkx::ObjectPtr<GMenu> MainWindow::install_menus_and_shortcuts(GtkApplication* app) {
    // The builder owns the menu model; the application takes its own reference.
    auto builder = gtkx::ObjectPtr<GtkBuilder>::adopt(gtk_builder_new_from_resource(kMenuResource));
    GObject* menubar = gtk_builder_get_object(builder.get(), "menubar"); // borrowed
    if (menubar != nullptr) {
        gtk_application_set_menubar(app, G_MENU_MODEL(menubar));
    }
    set_shortcuts(app);
    // The section lives in the menu bar; the caller gets a reference of its own.
    GObject* recent = gtk_builder_get_object(builder.get(), kRecentSectionId); // borrowed
    if (recent == nullptr || !G_IS_MENU(recent)) {
        return {};
    }
    return gtkx::ObjectPtr<GMenu>::ref(G_MENU(recent));
}

// The window from _new is owned by GTK (its toplevel list and the application), so it is
// borrowed here, not adopted.
MainWindow::MainWindow(GtkApplication* app, Style* style, FontStyle* font_style,
                       ManualLibrary& manual, DiffLauncher& diff, GMenu* recent_section,
                       RecoveryProgram program)
    : window_(GTK_WINDOW(gtk_application_window_new(app))), manual_(manual), diff_(diff),
      program_(program), search_(std::make_unique<GlibTimer>()),
      replace_(search_, std::make_unique<GlibTimer>()),
      tabs_(list_, DocumentTabs::Callbacks{
                       [this] { refresh(); }, [this](DocumentId id) { close_document(id); },
                       [this](const std::string& message) { status_.show_message(message); },
                       [this](const std::string& message, const std::string& detail) {
                           show_error(message, detail);
                       },
                       [this](DocumentId id, DocumentSaver::Outcome outcome,
                              const std::string& error) { saves_.on_saved(id, outcome, error); },
                       [this](DocumentId id) {
                           if (external_) {
                               external_->settled(id);
                           }
                       },
                       [this](DocumentId id) { file_opened(id); },
                       [this](DocumentId id) { saves_.on_read_back_late(id); },
                       [this](DocumentId id) { external_->check(id); }}),
      opener_(window_,
              FileOpener::Callbacks{
                  [this](const std::string& message) { status_.show_message(message); },
                  [this](const std::string& message, const std::string& detail) {
                      show_error(message, detail);
                  },
                  [this](const std::string& path) {
                      const DocumentRecord* open = list_.find_by_path(path);
                      if (open == nullptr) {
                          return false;
                      }
                      tabs_.select(open->id);
                      return true;
                  },
                  [this](const std::string& path, const std::string& title, const ScanResult& scan,
                         bool remember) { open_checked_file(path, title, scan, remember); },
                  [this] { on_open_queue_idle(); },
                  [this](const std::string& path, const std::string& title,
                         const EncryptedPlace& place) {
                      // Nothing about it may stay outside its project, so a file dialog's entry in
                      // GTK's list of recent files goes too.
                      forget_recent_file(path);
                      const OpenQuestion problem = encrypted_open_refusal(title, place);
                      status_.show_message(problem.message + ".");
                      show_error(problem.message, problem.detail);
                  },
                  [this](const std::string& path) { return list_.find_by_path(path) != nullptr; }}),
      saves_(window_, list_, tabs_,
             SaveController::Callbacks{
                 [this] { refresh(); },
                 [this](const std::string& message) { status_.show_message(message); },
                 [this](const std::string& message, const std::string& detail) {
                     show_error(message, detail);
                 },
                 [this](DocumentId id, std::function<void(FileLook)> done) {
                     if (external_) {
                         external_->look(id, std::move(done));
                     } else {
                         done(FileLook::Unknown);
                     }
                 },
                 [this](const std::string& path) { add_recent(path); },
                 [this](DocumentId id) {
                     if (external_) {
                         external_->check(id);
                     }
                 },
                 [this](DocumentId id) { compare_document(id); }}),
      formats_(window_, list_, tabs_,
               FormatCommands::Callbacks{
                   [this] { refresh(); },
                   [this](const std::string& message) { status_.show_message(message); },
                   [this](DocumentId id, std::function<void(bool)> done) {
                       saves_.save(id, std::move(done));
                   }}),
      recovery_(list_, default_recovery_root(), program_,
                RecoveryController::Callbacks{
                    [this](DocumentId id) -> std::optional<std::string> {
                        EditorPage* page = tabs_.editor(id); // borrowed
                        if (page == nullptr) {
                            return std::nullopt;
                        }
                        return page->text();
                    },
                    [this](const std::string& message) { status_.show_message(message); }}),
      recent_menu_(recent_section) {
    gtk_widget_add_css_class(GTK_WIDGET(window_), "vm-main");
    gtk_window_set_title(window_, shown_name());
    add_window_actions(G_ACTION_MAP(window_), this);
    set_enabled("no-recent-files", false);
    gtk_application_window_set_show_menubar(GTK_APPLICATION_WINDOW(window_), TRUE);
    // Floating box from _new; the window sinks it. The window box adds its own reference to
    // the notebook and the status bar, which tabs_ and status_ also keep.
    GtkWidget* root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(root), tabs_.widget());
    gtk_box_append(GTK_BOX(root), status_.widget());
    gtk_window_set_child(window_, root);
    close_request_ = gtkx::connect<gboolean(GtkWindow*)>(
        window_, "close-request",
        [this](GtkWindow*) -> gboolean { return on_close_request() ? TRUE : FALSE; });
    tabs_.set_observer(&recovery_);
    const SettingsLoad settings_state = settings_.load();
    // The size of Settings, made to fit the screens, or maximized; set before the window is shown.
    apply_start_size(window_, load_settings(settings_),
                     screen_sizes(gtk_widget_get_display(GTK_WIDGET(window_))));
    external_host_ = std::make_unique<TabsExternalHost>(
        window_, tabs_, settings_,
        [this](const std::string& message) { status_.show_message(message); },
        [this](DocumentId id) { compare_document(id); },
        [this](DocumentId id) { saves_.save(id); });
    external_ = std::make_unique<ExternalChangeController>(list_, *external_host_,
                                                           std::make_unique<GlibTimer>());
    start_appearance(style, font_style);
    start_spelling();
    if (starts_with_blank_page(program_)) {
        tabs_.add_untitled();
        blank_id_ = list_.active();
    }
    menu_focus_ = std::make_unique<MenuFocus>(window_, [this]() -> GtkWidget* {
        EditorPage* page = tabs_.active_editor(); // borrowed
        return page != nullptr ? page->view() : nullptr;
    });
    file_drop_ = std::make_unique<FileDrop>(
        GTK_WIDGET(window_),
        FileDrop::Callbacks{
            [this](const std::vector<std::string>& paths) { opener_.open_paths(paths); },
            [this](const std::string& message, const std::string& detail) {
                show_error(message, detail);
            }});
    start_quick_compare();
    start_printing();
    start_zoom();
    start_recent();
    refresh();
    // A settings file that cannot be used: the defaults apply, and the status line says so.
    if (settings_state == SettingsLoad::Damaged || settings_state == SettingsLoad::Unreadable) {
        status_.show_message(settings_unusable_message(SettingsFile::default_path()));
    }
}

// The tabs hold a pointer to recovery_, which is destroyed before them: they stop calling it
// first. Then recovery_ waits for its worker and deletes the copies of the open documents (a
// clean end: every unsaved document was saved or given up).
MainWindow::~MainWindow() {
    printing_.reset();
    menu_focus_.reset();
    file_drop_.reset();
    clipboard_changed_.disconnect();
    tabs_.set_observer(nullptr);
    // The Settings window first: its functions reach the look and the file.
    settings_window_.reset();
    // The look next: its controller waits for a timer and its host reaches the parts below.
    system_theme_.reset();
    appearance_.reset();
    appearance_host_.reset();
    // The controller first (it cancels its looks and drops its answers), then its host.
    external_.reset();
    external_host_.reset();
}

void MainWindow::present() {
    gtk_window_present(window_);
}

// The file of every document is looked at first; then the documents that need a save (unsaved
// changes, or a file gone from disk) are asked about one by one (SaveController); when all are
// answered, the window closes for real. A window with no document closes at once. The tabs are
// kept in state.ini (remember_tabs, the light editor alone) when the quit is confirmed, in their
// order and with the active tab of the moment the quit started (each question selects its
// document); a cancelled quit keeps nothing.
bool MainWindow::on_close_request() {
    end_replace_job();
    if (wait_for_print()) {
        return true;
    }
    if (quit_confirmed_) {
        return false;
    }
    if (list_.empty()) {
        remember_tabs(tabs_at_quit());
        return false;
    }
    saves_.ask_before_quit([this, quit = tabs_at_quit()] {
        remember_tabs(quit);
        quit_confirmed_ = true;
        gtk_window_close(window_);
    });
    return true;
}

// While the window is destroyed (external_ is gone first) only the search and the state follow.
void MainWindow::refresh() {
    sync_search_buffer();
    update_state();
    if (external_) {
        external_->follow_active();
        show_pending_messages();
    }
}

void MainWindow::update_state() {
    bool has_document = !list_.empty();
    for (const char* action : kDocumentActions) {
        set_enabled(action, has_document);
    }
    const bool editing = has_document && !replace_.job_active();
    for (const char* action : kEditingActions) {
        set_enabled(action, editing);
    }
    EditorPage* editor = tabs_.active_editor(); // borrowed
    std::optional<DocumentId> active = list_.active();
    const DocumentRecord* record = active ? list_.find(*active) : nullptr;
    bool idle = editor != nullptr && record != nullptr && !editor->busy();
    for (const char* action : kWriteActions) {
        set_enabled(action, idle && !record->read_only);
    }
    set_enabled("reopen-encoding", idle && !record->path.empty());
    set_enabled("reload-from-disk", idle && !record->path.empty());
    set_enabled("compare-with-disk", idle && can_compare_with_disk(*record));
    // Word wrap belongs to each document, so the menu's check mark follows the active one.
    GAction* wrap = g_action_map_lookup_action(G_ACTION_MAP(window_), "word-wrap"); // borrowed
    if (wrap != nullptr) {
        g_simple_action_set_state(G_SIMPLE_ACTION(wrap),
                                  g_variant_new_boolean(editor != nullptr && editor->wraps()));
    }
    update_quick_compare();
    update_spelling_state();
    std::optional<CursorStatus> status = tabs_.active_status();
    if (status) {
        status_.show_document(*status);
    } else {
        status_.show_no_document();
    }
}

void MainWindow::set_enabled(const char* name, bool enabled) {
    GAction* action = g_action_map_lookup_action(G_ACTION_MAP(window_), name); // borrowed
    if (action != nullptr) {
        g_simple_action_set_enabled(G_SIMPLE_ACTION(action), enabled ? TRUE : FALSE);
    }
}

// Full reference from _new (not floating); show() keeps its own while the dialog is open.
void MainWindow::show_error(const std::string& message, const std::string& detail) {
    auto dialog =
        gtkx::ObjectPtr<GtkAlertDialog>::adopt(gtk_alert_dialog_new("%s", message.c_str()));
    gtk_alert_dialog_set_detail(dialog.get(), detail.c_str());
    gtk_alert_dialog_set_modal(dialog.get(), TRUE);
    gtk_alert_dialog_show(dialog.get(), window_);
}

} // namespace vermilion::ui
