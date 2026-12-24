// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Main editor window: assembles the menu bar, document tabs and status bar, and owns the actions.

#pragma once

#include <gtk/gtk.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/document_list.h"
#include "core/log.h"
#include "core/open_arguments.h"
#include "core/recent_files.h"
#include "core/recovery_store.h"
#include "core/reopen_plan.h"
#include "core/settings_file.h"
#include "core/spell_word_list.h"
#include "core/tab_history.h"
#include "core/text_scan.h"
#include "ui/appearance_controller.h"
#include "ui/appearance_host.h"
#include "ui/diff_launcher.h"
#include "ui/document_tabs.h"
#include "ui/encrypted_hand_over.h"
#include "ui/external_change_controller.h"
#include "ui/file_drop.h"
#include "ui/file_opener.h"
#include "ui/find_window.h"
#include "ui/format_commands.h"
#include "ui/glib_timer.h"
#include "ui/goto_line_window.h"
#include "ui/gtkx/object_ptr.h"
#include "ui/gtkx/signal.h"
#include "ui/help_window.h"
#include "ui/manual_library.h"
#include "ui/menu_focus.h"
#include "ui/open_report.h"
#include "ui/print_controller.h"
#include "ui/recent_menu.h"
#include "ui/recovery_controller.h"
#include "ui/recovery_prompt.h"
#include "ui/replace_controller.h"
#include "ui/replace_window.h"
#include "ui/save_controller.h"
#include "ui/search_controller.h"
#include "ui/settings_window.h"
#include "ui/spell_checker.h"
#include "ui/status_bar.h"
#include "ui/system_theme.h"
#include "ui/tabs_external_host.h"

namespace vermilion::ui {

class MainWindow {
public:
    // Loads the menu bar from the resources and sets the shortcuts of window_shortcuts.h on
    // app. Call it before each main window is created, and give that window the section it
    // returns: File > Open Recent's section (kRecentSectionId), or null when the menu has none.
    static gtkx::ObjectPtr<GMenu> install_menus_and_shortcuts(GtkApplication* app);

    // Creates the window: with one untitled document when the program starts with a blank page
    // (core/editor_program.h), else empty. GTK owns the window; this object must be destroyed when
    // the window emits "destroy". `style` and `font_style` are borrowed, may be null
    // (then that part of the look is not changed) and must outlive the window: the settings give
    // them the palette and the editor font (start_appearance, M2.5). `manual` is borrowed and must
    // outlive the window: the help window reads its pages there. `diff` is borrowed and must
    // outlive the window: Compare with Disk shows its comparisons in the program's one diff window.
    // `recent_section` is the section install_menus_and_shortcuts() returned, or null (then the
    // menu shows no recent file); the window takes a reference of its own. `program` names the
    // program the window belongs to: its recovery folder and the group of state.ini that holds its
    // tabs and recent files.
    MainWindow(GtkApplication* app, Style* style, FontStyle* font_style, ManualLibrary& manual,
               DiffLauncher& diff, GMenu* recent_section, RecoveryProgram program);

    // Detaches the recovery controller from the document tabs first (see the .cpp).
    ~MainWindow();

    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;

    GtkWindow* window() const { return window_; }

    void present();

    // Window actions; the action table in window_actions.cpp calls these. Each one works on the
    // active document and does nothing in the blank window.
    void new_file();
    void open_file();
    // File > Open Recent (main_window_recent.cpp). An entry: the file of `uri` gets its tab
    // selected when one shows it; otherwise a file that is gone (missing, a folder, not a regular
    // file) is named on the status bar and leaves the list, and a regular file opens as File > Open
    // opens it. The disk is asked on a worker thread (LB-31). A URI that names no local file does
    // nothing.
    void open_recent(const std::string& uri);
    // Clear Recent: empties the list.
    void clear_recent();
    void save();
    void save_as();
    void reload_from_disk(); // File > Reload from Disk (Ctrl+R); may ask first (M2.4)
    // File > Print... (Ctrl+P) and Print Preview (Ctrl+Shift+P) of the active document, as it is
    // now, unsaved edits and all. The code is in main_window_print.cpp.
    void print();
    void print_preview();
    // Tools > Compare with Disk (Ctrl+D): the active document against its file, in the diff window.
    // The code is in main_window_diff.cpp.
    void compare_with_disk();
    // Tools > Rearview Diff (Ctrl+Shift+D): the active document against the one of the last tab the
    // person was in, which carries a mark; Tools > Compare with Clipboard: its selection, or all of
    // it, against the clipboard's text. In the diff window, the active document on the right. The
    // code is in main_window_quick_compare.cpp.
    void rearview_diff();
    void compare_with_clipboard();
    void close_active();
    void quit();
    void edit(const char* widget_action); // runs e.g. "clipboard.copy" on the active editor
    // Edit > Move Line Up (Alt+Up) and Down: the cursor's line, or the lines of the selection,
    // change places with the line above or below. Insert Page Break (Ctrl+Enter): a form feed at
    // the cursor, where printing begins a page (core/print_pages.h).
    void move_line(bool down);
    void insert_page_break();
    // View > Zoom In, Zoom Out and Normal Size, for every text of the program, until it ends: the
    // font of Settings stays as it is. The code is in main_window_zoom.cpp.
    void zoom_in();
    void zoom_out();
    void zoom_normal();
    void next_tab();
    void previous_tab();
    void set_word_wrap(bool wrap);
    void reopen_as(const std::string& encoding_id);
    void save_with_encoding(const std::string& encoding_id);
    void set_line_ending(const std::string& line_ending_id);
    void about();
    void show_help();  // Help > Index: opens the help window, or brings it forward
    void find();       // Search > Find: shows the Find window for the active document
    void replace();    // Search > Replace: shows the Replace window for the active document
    void go_to_line(); // Search > Go to Line: shows the Go to Line window for the active document
    // Search > Find Next (F3) and Find Previous (Shift+F3): the next or previous match of the
    // shared search, with the Find and Replace windows open or closed. Before anything has been
    // searched they open the Find window instead.
    void find_next();
    void find_previous();

    // Tools > Check Spelling, Tools > Next Misspelt Word (F7) and Previous (Shift+F7), for the
    // active document: its own choice, and the next misspelt word after the cursor (or before it),
    // round the ends of the text, selected; "No misspelt words" on the status bar when there is
    // none. The code is in main_window_spelling.cpp.
    void set_check_spelling(bool on);
    void next_misspelt(bool forward);

    // Tools > Settings (Ctrl+Comma): shows the Settings window, which is made on first use and kept
    // (hidden) after it closes. What Apply does is in main_window_settings.cpp.
    void open_settings();

    // The start of the window. Call once, after present(); a second call does nothing. First the
    // question about the recovery copies an earlier run left; when it has ended, and only when
    // `plain` (a start without files) and Settings say "Reopen last tabs", the file
    // tabs of the last quit (state.ini) open as the command line's files do, and the active one of
    // them is selected. The code is in main_window_start.cpp.
    void start(bool plain);

    // Opens the files named on the command line and shows what was refused (the messages, joined
    // with "; ") on the status bar once the files are done. The files are opened one after the
    // other; the first that opens replaces the blank document of the start while it is still
    // untouched. With `remember` they go on the recent list as they open (the tabs reopened at a
    // start pass false). The code is in main_window_command_line.cpp.
    void open_command_line(const std::vector<std::string>& paths,
                           const std::vector<std::string>& messages, bool remember = true);

private:
    bool on_close_request(); // true stops the window from closing
    // The search follows the active document, then the actions and the status bar are brought up
    // to date.
    void refresh();
    // The second half of refresh(): the state of the actions and the status bar. It does not touch
    // the search, so a Replace All job's end can call it from inside a change of buffer.
    void update_state();
    // Closes a document after ending a Replace All job, which has locked it (the close may save).
    void close_document(DocumentId id);
    // Replace All jobs (main_window_search.cpp): the job just started, so the document is locked;
    // the job ended, so it is unlocked; and ending a running job before something acts on its
    // document.
    void replace_job_started();
    void replace_job_ended();
    void end_replace_job();
    void set_enabled(const char* action, bool enabled);
    void show_error(const std::string& message, const std::string& detail);
    // Starts the start-up question about the recovery copies (main_window_recovery.cpp); its
    // Host::ended calls on_recovery_ended().
    void offer_recovery();
    // The walk of the recovery question has ended: the tabs of the last quit open, when start()
    // asked for them (main_window_start.cpp).
    void on_recovery_ended();
    // Opens the files of the tabs kept in state.ini and names the skipped ones on the status bar
    // (main_window_start.cpp).
    void reopen_last_tabs();
    // The opener is idle: tells which of those files did not open and selects the active one.
    void end_reopen();
    // The ids of the documents in the order of their tabs: the document list follows a dragged tab
    // (main_window_start.cpp).
    std::vector<DocumentId> tab_order() const;
    // The tabs as they are when a quit starts, before its questions select and save them.
    struct QuitTabs {
        std::vector<DocumentId> order;
        std::optional<DocumentId> active;
        std::optional<std::string> not_come; // active_not_come() in core/reopen_plan.h
    };
    QuitTabs tabs_at_quit() const;
    // Keeps the tabs in state.ini at a quit (main_window_start.cpp): those of `quit` and the ones
    // that opened since, the files as the document list has them now.
    void remember_tabs(const QuitTabs& quit);
    // The window's parts of the recovery prompt's Host (main_window_recovery.cpp).
    void close_blank_document();
    // The FileOpener's callbacks for the command line: a file is about to open; the queue is empty.
    // The code is in main_window_command_line.cpp.
    void before_file_opens();
    void on_open_queue_idle();
    // Shows what the command line refused (and the tabs not reopened) once the queue is empty and
    // no page is loading (main_window_command_line.cpp).
    void show_pending_messages();
    // One more line for show_pending_messages().
    void add_pending_message(const std::string& text);
    RecoveryPrompt::Added add_recovered_document(RecoveryPrompt::Document document);
    // The recovery prompt's Compare: shows a copy against its file in the diff window, which
    // calls the comparison's `closed` when it closes (main_window_recovery.cpp).
    void compare_recovered(RecoveryPrompt::Comparison comparison);
    // Makes the host and the controller of the look and applies the settings once, before the first
    // document is made, so the first page already has its look. The code is in
    // main_window_appearance.cpp.
    void start_appearance(Style* style, FontStyle* font_style);
    // File > Open Recent (main_window_recent.cpp). Reads the list from state.ini, shows it, and
    // lets show_recent() follow the keyboard focus; the constructor calls it once.
    void start_recent();
    // Shows the list in the menu and enables Clear Recent while the list has an entry. While the
    // keyboard focus is in a menu (a popover) this waits until the focus leaves it: GTK 4.14 keeps
    // the focus on the entry just picked for a moment after the menus have closed, and taking that
    // entry out of the menu then leaves the menu bar unable to open Open Recent from the keyboard.
    void show_recent();
    // After a change of the list: shows it and writes it to state.ini. Returns the status line
    // for a failed write the first time a write fails in this window's life, else an empty text
    // (every failure is logged).
    std::string keep_recent();
    // An entry whose file is gone (`kind`: missing, a folder, not a regular file): it leaves the
    // list, and the status bar names it.
    void forget_recent(const std::string& path, PathKind kind);
    // Puts `path` at the top of the list (a file that opened, or a save's new name); a list that
    // does not change is neither shown again nor written. A failed write's first status line is
    // shown.
    void add_recent(const std::string& path);
    // The FileOpener's checked file: its tab opens (the blank page of a command-line start goes
    // first, before_file_opens()), in front, or in its place behind when it comes late
    // (FileOpener::late); with `remember` its new document waits in recent_waiting_ for
    // its first load to end. The file's check line goes to open_report_ first.
    void open_checked_file(const std::string& path, const std::string& title,
                           const ScanResult& scan, bool remember);
    // DocumentTabs::Callbacks::opened: the document's load goes to open_report_, and a waiting
    // document's file goes on the list.
    void file_opened(DocumentId id);
    // The search follows the active document (main_window_search.cpp).
    void sync_search_buffer();
    // The selected text when it is on one line and short enough to be a search text.
    std::optional<std::string> selected_search_text() const;
    // Brings the main window forward and puts the keyboard focus in the active text.
    void focus_active_view();
    // The text view of the active document (borrowed), or nullptr without one.
    GtkTextView* active_text_view() const;
    // Shows the Find or the Replace window and hides the other one (without a focus change).
    // `selection` is the text for "Find what"; nullopt keeps the shared search text, which is what
    // the windows' own Ctrl+F and Ctrl+H use.
    void open_find(const std::optional<std::string>& selection);
    void open_replace(const std::optional<std::string>& selection);
    // The work of find_next() and find_previous() (main_window_search.cpp).
    void find_again(bool forward);
    // Shows document `id` against its file in the diff window (Compare with Disk and the banner's
    // Show diff): does nothing for an unknown document, one without a page, or an untitled one
    // (main_window_diff.cpp).
    void compare_document(DocumentId id);
    // A choice of the diff window went into the document.
    void places_changed(DocumentId id);
    // The quick compares (main_window_quick_compare.cpp): follows the clipboard; and brings the
    // order of the tabs, the last tab's mark and the two commands up to date.
    void start_quick_compare();
    // Printing (main_window_print.cpp): makes the controller; what it prints of the active
    // document.
    void start_printing();
    // A print is on its way: says so, and closes the window once it has ended. False at the second
    // time of asking, so that a printer that never answers cannot keep the window open.
    bool wait_for_print();
    std::optional<PrintJob::Document> document_to_print();
    // The zoom (main_window_zoom.cpp): Ctrl and the wheel over the texts; and a new zoom.
    void start_zoom();
    void set_zoom(int percent);
    void update_quick_compare();
    // Spell checking (main_window_spelling.cpp): the checker takes the options of Settings and the
    // tabs take the checker, before the first page; Apply gives it the new options; the state of
    // the Tools items follows the active document; the system's language names.
    void start_spelling();
    void apply_spelling(const EditorSettings& settings);
    void update_spelling_state();
    static std::vector<std::string> language_names();

    GtkWindow* window_ = nullptr;   // borrowed; GTK owns the window, this object dies with it
    ManualLibrary& manual_;         // borrowed; the application owns it for the whole session
    DiffLauncher& diff_;            // borrowed; the application owns it for the whole session
    const RecoveryProgram program_; // the program the window belongs to (light or IDE)
    DocumentList list_;
    // The order in which the person was in the tabs (LB-41); before tabs_, which may call refresh()
    // while they are destroyed.
    TabHistory tab_history_;
    StatusBar status_;
    // The one search of the Find window (and, later, the Replace window). Before tabs_: the tabs
    // may call refresh(), which uses it, while they are destroyed, so it must outlive them.
    SearchController search_;
    // The replacement text and the scope of the Replace window. After search_, which it uses; it
    // is destroyed before search_, whose session keeps the buffer alive for its marks.
    ReplaceController replace_;
    // Spell checking's shared part (LB-34); before tabs_, whose pages use it, so it outlives them.
    SpellChecker spell_{word_list_path(), language_names()};
    DocumentTabs tabs_;           // after list_ and status_, which it uses
    EncryptedHandOver hand_over_; // files inside encrypted projects; after status_, which it uses
    FileOpener opener_;           // after tabs_, hand_over_ and status_, which it uses
    SaveController saves_;        // after tabs_; DocumentTabs reports saves to it
    FormatCommands formats_;      // after tabs_
    // After tabs_ and status_, which its callbacks use, so it is destroyed before them; its
    // destructor deletes the recovery copies of the documents that are still open.
    RecoveryController recovery_;
    // File > Open Recent: the section's entries and the list they show, newest first.
    RecentMenu recent_menu_;
    RecentFiles recent_;
    // Set by the first failed write of the list: later failures are only logged.
    bool recent_write_failed_ = false;
    // Set while show_recent() waits for the focus to leave the menus.
    bool recent_due_ = false;
    gtkx::SignalConnection recent_focus_;
    // Documents whose first load goes on the list when it ends well (open_checked_file()).
    std::vector<DocumentId> recent_waiting_;
    // The Open: lines of the files that new tabs open, seen under
    // G_MESSAGES_DEBUG=vermilion. After window_, which it watches.
    OpenReport open_report_{window_, &logging::debug, &g_get_monotonic_time};
    // The blank document the window made at start; none once it was closed by the recovery.
    std::optional<DocumentId> blank_id_;
    // Set by open_command_line() and the reopened tabs, cleared by the first file that opens or
    // when no file is waited for.
    bool close_blank_on_open_ = false;
    // What the command line refused, shown when the queue is empty and no page is loading.
    std::string pending_messages_;
    // Set when the queue is empty, cleared when the pending messages are shown.
    bool messages_due_ = false;
    // Shows the pending messages from the main loop (show_pending_messages). After status_, which
    // it uses, so it is destroyed first.
    GlibTimer messages_timer_;
    // Set by start(); a second start does nothing.
    bool started_ = false;
    // Set by start() when the tabs of the last quit are to open once the recovery walk has ended.
    bool reopen_on_start_ = false;
    // The tabs of the last quit while they open, until the last late one has come (end_reopen).
    std::optional<ReopenPlan> reopen_;
    // The document that a running Replace All job has locked; none without a job.
    std::optional<DocumentId> job_document_;
    // After recovery_ and tabs_, which its Host uses, so it is destroyed before them: a question
    // or a read that is still open then ends without effect. Created by offer_recovery().
    std::unique_ptr<RecoveryPrompt> prompt_;
    bool quit_confirmed_ = false;
    gtkx::SignalConnection close_request_;
    // The user's settings (settings.ini), loaded in the constructor before the host is created.
    // Declared before the host, which borrows it, so it is destroyed after the host.
    SettingsFile settings_{SettingsFile::default_path()};
    // The long-line limit of Settings, given with the look (main_window_appearance.cpp); every
    // comparison of a document with its file uses it.
    std::uint64_t long_line_limit_ = kDefaultLongLineLimit;
    // The look at the files of the open documents (M2.4). Created in the constructor after the
    // tabs, which the host uses; the destructor resets them first (the tabs may still call
    // refresh() while they are destroyed), and refresh() does nothing once they are gone.
    std::unique_ptr<TabsExternalHost> external_host_;
    std::unique_ptr<ExternalChangeController> external_;
    // The look that follows the settings: the host gives the palette, the editor look and the
    // limit of the long line to the parts that show them; the controller waits 100 ms after a
    // change. After the tabs, the opener and external_, which the host reaches, so they are
    // destroyed first; the destructor resets them before everything else.
    std::unique_ptr<AppearanceHost> appearance_host_;
    std::unique_ptr<AppearanceController> appearance_;
    // What the desktop says about light and dark; it calls appearance_, so it is destroyed first.
    std::unique_ptr<SystemTheme> system_theme_;
    std::unique_ptr<HelpWindow> help_; // created on first use, reset when its window is destroyed
    gtkx::SignalConnection help_destroy_;
    // After search_ and tabs_, which it uses, so it is destroyed first. Created by find() on first
    // use and reset when its window is destroyed.
    std::unique_ptr<FindWindow> find_;
    gtkx::SignalConnection find_destroy_;
    // Like find_: created by replace() on first use, reset when its window is destroyed.
    std::unique_ptr<ReplaceWindow> replace_window_;
    gtkx::SignalConnection replace_destroy_;
    // Created by go_to_line() on first use, reset when its window is destroyed. Declared last, so
    // it is destroyed first. It uses only the callbacks of its Host, which reach tabs_ and
    // status_.
    std::unique_ptr<GotoLineWindow> goto_;
    gtkx::SignalConnection goto_destroy_;
    // Made by open_settings() on first use and reset when its window is destroyed. Its functions
    // reach settings_, appearance_ and tabs_, which are declared before it.
    std::unique_ptr<SettingsWindow> settings_window_;
    gtkx::SignalConnection settings_window_destroy_;
    GdkClipboard* clipboard_ = nullptr; // borrowed; the display owns it (start_quick_compare)
    gtkx::SignalConnection clipboard_changed_;
    // The keyboard goes back to the text after a menu (LB-18). After tabs_, which it asks.
    std::unique_ptr<MenuFocus> menu_focus_;
    std::unique_ptr<FileDrop> file_drop_; // files dropped anywhere on the window (LB-63)
    std::unique_ptr<PrintController> printing_;
    bool quit_after_print_ = false;   // the window was to close while pages were on their way
    FontStyle* font_style_ = nullptr; // borrowed, may be null: it holds the zoom
    gtkx::SignalConnection zoom_wheel_;
};

} // namespace vermilion::ui
