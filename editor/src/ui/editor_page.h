// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// One document's editor page: buffer, view, tab label, and for a file its source file, load, save.

#pragma once

#include <gtksourceview/gtksource.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/baseline.h"
#include "core/editor_look.h"
#include "core/held_events.h"
#include "core/indent_style.h"
#include "core/open_timing.h"
#include "core/saved_check.h"
#include "core/text_format.h"
#include "core/text_merge.h"
#include "core/text_scan.h"
#include "ui/background_task.h"
#include "ui/banner_offer.h"
#include "ui/change_banner.h"
#include "ui/document_loader.h"
#include "ui/document_saver.h"
#include "ui/glib_timer.h"
#include "ui/gtkx/async_guard.h"
#include "ui/gtkx/object_ptr.h"
#include "ui/gtkx/signal.h"
#include "ui/merge_places.h"
#include "ui/status_bar.h"
#include "ui/tab_label.h"
#include "ui/typewriter_scroll.h"

namespace vermilion::ui {

// How long a save waits for its file to be read back: after that it ends as one that does not
// count, and a look at the file after a save that failed takes no longer either.
inline constexpr unsigned kReadBackLimitMs = 5000;

class EditorPage {
public:
    // While a file loads, the buffer's signals are not passed on: the inserted text is not an
    // edit, and measuring the cursor column after every inserted block of a very long line would
    // make the load slow. While it saves, the page cannot be edited.
    struct Callbacks {
        std::function<void()> close;            // the tab's close button or a middle click
        std::function<void(int)> scroll_tabs;   // mouse wheel over the tab: +1 or -1
        std::function<void(bool)> modified;     // the buffer's modified flag changed
        std::function<void()> cursor;           // the cursor moved or the mode was toggled
        std::function<void(int)> load_progress; // percent loaded, only when it changes
        // The load ended; runs last and may destroy this page. The error text when Failed.
        std::function<void(DocumentLoader::Outcome, const std::string&)> loaded;
        std::function<void(int)> save_progress; // percent saved, only when it changes
        // The save ended; runs last and may destroy this page. The error text when Failed.
        std::function<void(DocumentSaver::Outcome, const std::string&)> saved;
        // The text changed, or its format was marked as changed (mark_modified); not while a file
        // loads.
        std::function<void()> edited;
        // The file of a save was read back only after kReadBackLimitMs: read_back() has the answer,
        // and when it is right and the text has not changed since, the document is saved now.
        std::function<void()> read_back_late = {};
        // An Undo came after a merge: the page knows its file as it did before the merge, so the
        // file is to be looked at.
        std::function<void()> undone_after_merge = {};
    };

    // An empty, editable page with the classic scheme, line numbers and no word wrap. The text is
    // kept exactly as in the file: no newline is removed at the end on load or added on save.
    explicit EditorPage(Callbacks callbacks);

    EditorPage(const EditorPage&) = delete;
    EditorPage& operator=(const EditorPage&) = delete;

    // The notebook page: a vertical box with the change banner (hidden) above the scrolled view.
    GtkWidget* widget() const { return root_.get(); }
    GtkWidget* tab() const { return label_->widget(); }
    GtkWidget* view() const { return GTK_WIDGET(view_); }
    // The document's text buffer (borrowed); the search runs on it.
    GtkSourceBuffer* buffer() const { return buffer_; }

    // The strip above the text (ui/change_banner.h). show_banner() shows the offer's text with its
    // buttons (the third only when its label is not empty) and replaces a banner that is already
    // shown, together with its functions. A click runs on_primary, on_secondary or on_third (a
    // copy, so the function may call hide_banner()); the banner stays until hide_banner(). load()
    // hides it. The functions must not destroy the page.
    void show_banner(BannerOffer offer);
    void hide_banner();
    bool banner_visible() const;
    // The text of the banner that is shown; empty when none.
    const std::string& banner_text() const;

    void set_label(const std::string& title, const std::string& tooltip, bool modified);
    bool contains_close_button(GtkWidget* widget) const;

    // Starts loading the bytes that a scan of the file at path (absolute) read (scan.bytes; see
    // core/text_scan.h) with exactly this encoding, replacing the text. The file is not opened
    // again: the text is exactly the bytes that were checked, and once the load ends well (Loaded
    // or LoadedWithInvalidBytes) their stamp (file_stamp(scan)) is the page's baseline, with no
    // new read of the file (F1). The page cannot be edited, and the text is outside the undo
    // history, until the load ends.
    void load(const std::string& path, TextEncoding encoding, const ScanResult& scan);
    bool loading() const { return loader_ != nullptr; }

    // After a successful load: editable unless read_only, the language guessed from path, the
    // cursor at the start and the buffer unmodified.
    void finish_load(const std::string& path, bool read_only);

    // The times of the latest load (core/open_timing.h): load() sets started_us and clears the
    // rest, the end of the read sets read_us, and finish_load() sets language_us, the time of
    // its guess_language(). All zero before the first load.
    const LoadTimes& load_times() const { return load_times_; }

    // Starts saving the text to path (absolute) with format; Save As when path is not where the
    // page's file is. The page cannot be edited until the file is written. The save ends when the
    // file has been read back on a worker thread and compared with the text (core/saved_check.h):
    // Saved, with the stamp of the bytes read back as the new baseline; or NotKept or NotReadBack,
    // after which the document is edited, whatever Undo does, until a save goes well (LB-49).
    // Without an answer in kReadBackLimitMs it is NotReadBack, and the answer is taken when it
    // comes (Callbacks::read_back_late). Unless overwrite_changes is true, a save to the page's own
    // file first compares the file's time and size with the page's baseline (core/baseline.h); if
    // they differ the save ends with ChangedOnDisk and writes nothing (the caller asks Save
    // Anyway). GtkSourceView's own check is never used: the saver always gets its ignore flag.
    // A symbolic link stays one: the file it leads to is written. A save that Failed may have left
    // the page's file cut short (one with hard links is written in place), so the file is looked at
    // before the save ends: unless it is as it was, the document is edited, whatever Undo does, as
    // after NotKept. The next save writes over a file that was cut short, and asks before it writes
    // over what another program put there meanwhile. A text with a paragraph separator (U+2029) is
    // not written at all: GtkSourceView writes other bytes in its place (LB-23).
    void save(const std::string& path, const TextFormat& format, bool overwrite_changes);

    // True from the call of save() until its end, also while the file's time is being read and
    // while the file is read back.
    bool saving() const { return saver_ != nullptr || checking_ || reading_back_; }

    // What reading the file back after the latest save found: Differs when it holds something else
    // than the text, Unreadable also while there is no answer yet. None before the first save,
    // while a file is read back or after a save that failed, and once a load or a baseline of other
    // bytes has made it old. While a file is written it still tells of the save before.
    enum class ReadBack { None, Same, Differs, Unreadable };
    ReadBack read_back() const { return read_back_; }

    // How a saved file is read back, on a worker thread: check_saved_file with kReadBackLimitMs
    // unless a test sets another.
    using SavedChecker =
        std::function<SavedCheck(const std::string&, const std::string&, const TextFormat&)>;
    void set_saved_checker(SavedChecker checker, unsigned limit_ms = kReadBackLimitMs) {
        saved_checker_ = std::move(checker);
        read_back_limit_ms_ = limit_ms;
    }

    // Locks the page for a job that edits the buffer in slices (Replace All, Adam 2026-11-16): the
    // view cannot be edited (a read-only page stays read-only after the unlock), busy() is true,
    // and the buffer's edit and cursor notifications are held back and passed on once at the
    // unlock. Locking a page that loads or saves, locking a locked page and unlocking a page that
    // is not locked do nothing.
    void set_locked(bool locked);
    bool locked() const { return held_.holding(); }

    // True while the page loads, saves or is locked: the commands that write it are off.
    bool busy() const { return loading() || saving() || locked(); }

    // Sets the language (syntax colouring) of guess_source_language(path) (ui/source_language.h);
    // plain text when nothing matches.
    void guess_language(const std::string& path);

    // The text starts with U+FEFF, the byte-order mark as the text holds it.
    bool starts_with_bom() const;

    // Adds or removes the U+FEFF at the start, as one edit that Undo takes back.
    void set_bom(bool bom);

    // Marks the text as changed, so a new format reaches the file with the next save.
    void mark_modified();

    // Replaces the text with the text of a recovery copy (UTF-8 without NUL; at most INT_MAX
    // bytes): one insert, outside the undo history, with the cursor at the start and the buffer
    // modified. It is not passed on as an edit, because the copy it came from still exists.
    void restore_text(const std::string& text);

    // The text is based on the file at path (absolute) as it was at mtime_us (microseconds since
    // the Unix epoch): a time-only baseline, which a recovered document has until its first save.
    // See save(). Replaced after a successful save, and dropped by load().
    void expect_file_time(const std::string& path, std::int64_t mtime_us);

    // Where the user is looking: the cursor's place and how far the view is scrolled. A reload
    // from disk keeps it.
    struct ViewPosition {
        int line = 0;         // 0-based line of the cursor
        int line_offset = 0;  // 0-based character offset of the cursor in its line
        double scroll = 0.0;  // the vertical scroll position, in pixels
        bool centred = false; // typewriter mode holds the cursor's line in the middle
    };

    ViewPosition view_position() const;

    // Puts the cursor back at the saved line and column, clamped to the text as it is now, and the
    // scroll position back: at once and again from an idle callback, because GTK works out the
    // height of a long text a little at a time. Does nothing while the page loads. Call it after
    // finish_load().
    void restore_view_position(const ViewPosition& position);

    // True when the page's text and baseline can be trusted: it does not load or save, and is not
    // locked. A look at the file waits until this is true.
    bool quiet() const { return !busy(); }

    // The page's baseline (core/baseline.h), when it has one.
    const std::optional<Baseline>& baseline() const { return baseline_; }

    // Makes this stamp the baseline; its path stays. Does nothing for a page without a baseline.
    void set_baseline_stamp(const FileStamp& stamp);

    // The merge with the page's file after another program changed it (core/text_merge.h). It needs
    // the text both versions started from: the page keeps the text of its last good load or save,
    // up to kDiffMaxBytes, so there is none for a recovered document, after Keep mine (the changes
    // refused then would come back) or after a save that went wrong. Null then: the page cannot
    // merge. A load, a save and Keep mine replace it, so a file that was read for a merge belongs
    // to the document only while this is the same text.
    std::shared_ptr<const std::string> merge_base() const {
        return baseline_ ? merge_base_.text : nullptr;
    }

    // Locks the page (set_locked) and gives both texts; nothing for a page that is busy or cannot
    // merge. end_merge() or give_up_merge() must follow.
    std::optional<MergeTexts> begin_merge();
    void give_up_merge();

    // Makes the edits (gather_edits()) as one action, which one Undo takes back, and unlocks the
    // page. The file as it was read, its stamp and its text, is what the page knows of it from now
    // on, so the next save does not ask about those changes. GTK does not tell what an Undo takes
    // back, so any Undo from then on, until a save has gone well, brings the old knowledge back:
    // the file counts as changed again, the next save asks, and the document can be merged again.
    // False, and nothing but the unlocking, when the text is not the one that begin_merge() gave:
    // the edits are for that one.
    //
    // `places` are where both versions changed the same lines (MergePlan::places): they stay open
    // until somebody chooses (choose()), and until then the next save is to ask (undecided()). They
    // are about the file as it was read, so a load, a save, Keep mine and an Undo end them.
    bool end_merge(const GatheredEdits& edits, const FileStamp& stamp, FileText theirs,
                   const std::vector<DiffPlace>& places = {});

    // The open places as lines of merge_base() and of the text now, and how many of them still
    // have other lines than the file.
    std::vector<DiffPlace> open_places() const;
    std::size_t undecided() const;
    // Every open place counts as decided as it is.
    void decide_all();

    // The number of changes of the text so far: the same number, the same text.
    std::uint64_t edits() const { return edits_; }

    // Whether the text can be edited just now; a read-only page's never can.
    bool editable() const;

    // A choice of the diff window (core/diff_choice.h) as it is made in the text.
    struct Choice {
        std::uint64_t edits = 0;          // edits() of the text that was compared
        std::optional<TextEdit> edit;     // what it changes, if anything
        std::optional<std::size_t> place; // the open place that it decides, if any
        // The line of merge_base() after the change, when that is what the text was compared with.
        std::optional<std::size_t> their_end;
    };
    // Makes it, its edit as a step of its own that one Undo takes back. False, and nothing done,
    // when the text is another one by now, or cannot be edited (it is read-only, or the page is
    // busy).
    bool choose(const Choice& choice);
    // Whether the text is still as the latest choice left it; and that choice taken back, up to
    // kMostTakenBack of them one after another: its text and its place are as before. This is an
    // edit too, not an Undo, so that what the page knows of its file stays.
    bool can_take_back() const;
    bool take_back();

    void set_wrap(bool wrap);
    bool wraps() const;

    // Brings the page to this look (core/editor_look.h): the editor scheme (light or dark), the
    // highlight of the cursor's line, the tab width, the view's auto-indent (Enter starts the new
    // line with the indentation of the line above), the buffer's shading of the bracket beside the
    // cursor and its partner, typewriter mode (ui/typewriter_scroll.h), and the class vm-editor on
    // the text view, so that the font rule of ui/font_style.h reaches it, and the colour of the
    // misspelt words' dots (ui/editor_text_view.h) of the scheme. The Tab key types a tab or as
    // many spaces as the tab width (which also is how wide a tab character is drawn):
    // core/indent_style.h says which, from the language, the text as it was when the language was
    // guessed (a load, Save As, a recovery) and the look's indent_with. A page made new has
    // the default look until its tabs give it the wanted one. Nothing else of the page changes: the
    // text, the cursor and the undo history stay. The code is in editor_page_look.cpp.
    void apply_look(const EditorLook& look);

    // Puts `text` in at the cursor, or where the selection begins, which stays in the text, and the
    // cursor after it.
    void insert(const std::string& text);
    // The cursor's line, or the lines that the selection touches, change places with the line below
    // or above. The cursor and the selection go with them; at the edge of the text nothing happens.
    // Each of the two is one step of Undo, and does nothing in a text that cannot be edited. The
    // code is in editor_page_edit.cpp.
    void move_lines(bool down);

    // Line, column, mode, tab width and language; the format fields are left to the caller.
    CursorStatus status() const;

    // The whole text as the buffer holds it: UTF-8, a byte-order mark as U+FEFF.
    std::string text() const;

    // The length of the text in characters (the buffer keeps the count, so this is cheap).
    std::uint64_t char_count() const;

private:
    // What the page knows of its file; and a text by its length in characters and its hash
    // (core/file_hash.h).
    struct Known {
        Baseline baseline;
        FileText base;
    };
    struct TextMark {
        int characters = 0;
        std::uint64_t hash = 0;
        bool operator==(const TextMark& other) const {
            return characters == other.characters && hash == other.hash;
        }
    };

    void look_at_indent(); // how the text is indented, for the Tab key
    void set_tab_key();
    void begin_load(const std::string& path);
    DocumentLoader::Callbacks loader_callbacks();
    void on_loaded(DocumentLoader::Outcome outcome, const std::string& error);
    void on_saved(DocumentSaver::Outcome outcome, const std::string& error);
    void check_file(const std::string& path, const std::string& written, const TextFormat& format,
                    bool overwrite_changes);
    void begin_save(const std::string& path, const std::string& written, const TextFormat& format);
    void read_file_back();
    void on_read_back(const std::string& path, const SavedCheck& check);
    void on_late_read_back(const std::string& path, const SavedCheck& check);
    void take_read_back(const std::string& path, const SavedCheck& check);
    void end_read_back();
    void look_after_failure(const std::string& error);
    void end_failed(bool as_it_was, const std::string& error);
    void forget_read_back();
    void end_save(DocumentSaver::Outcome outcome, const std::string& error);
    void set_merge_base(FileText file);
    TextMark text_mark() const;
    bool text_is(const TextMark& mark) const;
    void make_edits(const GatheredEdits& gathered);
    void begin_own_step();
    bool places_hold() const;
    TextEdit change_text(const TextEdit& edit);
    void look_behind_merge();
    void leave_banner();
    void begin_history();
    void end_history();
    void settle_modified();
    void allow_history();
    void apply_scroll(double value);
    static gboolean on_restore_scroll(gpointer ticket);

    Callbacks callbacks_;
    gtkx::ObjectPtr<GtkWidget> root_;     // the notebook page; the notebook holds a reference too
    gtkx::ObjectPtr<GtkWidget> scrolled_; // the text view's scrolled window, a child of root_
    GtkSourceView* view_ = nullptr;       // borrowed; owned by scrolled_
    GtkSourceBuffer* buffer_ = nullptr;   // borrowed; the view holds its reference
    gtkx::ObjectPtr<GtkSourceFile> file_; // files only; also used for saving
    std::unique_ptr<TypewriterScroll> typewriter_;
    std::unique_ptr<TabLabel> label_;
    std::unique_ptr<ChangeBanner> banner_;
    std::function<void()> banner_primary_; // what the banner's buttons do, set by show_banner()
    std::function<void()> banner_secondary_;
    std::function<void()> banner_third_;
    std::function<void()> banner_merge_;
    std::unique_ptr<DocumentLoader> loader_; // set while the file loads
    LoadTimes load_times_;                   // load_times()
    std::unique_ptr<DocumentSaver> saver_;   // set while the text is saved
    gtkx::SignalConnection modified_changed_;
    gtkx::SignalConnection cursor_moved_;
    gtkx::SignalConnection overwrite_toggled_;
    gtkx::SignalConnection text_changed_;
    gtkx::SignalConnection undoing_;
    gtkx::SignalConnection undone_;
    gtkx::SignalConnection redoing_;
    gtkx::SignalConnection redone_;
    gtkx::SignalConnection lock_keys_; // stops the Undo and Redo keys while the page is locked
    // load() is emptying the buffer, or restore_text() is filling it: that is not an edit.
    bool clearing_ = false;
    // How the text is indented, if it is, and what Settings say for a text that is not.
    std::optional<IndentStyle> indented_with_;
    IndentStyle indent_with_ = IndentStyle::Spaces;
    // The file's path and stamp as they were when the text and the file were last equal; set by
    // a load of checked bytes once it ends well, by a save once its file is read back and by
    // expect_file_time(); dropped by load() and when a save has written the file. After a save
    // that went wrong: the stamp of what the file holds instead.
    std::optional<Baseline> baseline_;
    // The text that `baseline_` is about, for a merge; null when there is none.
    FileText merge_base_;
    // What the page knew before the first merge since the last load or good save; and whether an
    // Undo has come since the last save wrote the file.
    std::optional<Known> before_merge_;
    bool undone_since_written_ = false;
    std::uint64_t edits_ = 0;          // changes of the text, counted
    std::uint64_t edits_at_merge_ = 0; // as many when begin_merge() gave it
    // The places that a merge left open. They count only while merge_base_ is the text they name.
    std::unique_ptr<MergePlaces> places_;
    // A choice that can be taken back while the text is as it left it (`edits`): what was there,
    // and the places.
    struct Chosen {
        std::uint64_t edits = 0;
        std::optional<TextEdit> back;
        MergePlaces::State places;
    };
    static constexpr std::size_t kMostTakenBack = 100; // each holds all the places there were
    std::vector<Chosen> chosen_;
    // While checked bytes load: the baseline they bring, set as baseline_ when the load ends well.
    std::optional<Baseline> loading_baseline_;
    TextFormat loading_format_; // and the format of the file then
    // save() is reading the file's time, before it starts the saver or after a save that failed.
    bool checking_ = false;
    // The read back of a save: under way, its number (an answer with an older one is dropped), what
    // it found and its time limit.
    bool reading_back_ = false;
    unsigned read_number_ = 0;
    ReadBack read_back_ = ReadBack::None;
    SavedChecker saved_checker_ = check_saved_file;
    unsigned read_back_limit_ms_ = kReadBackLimitMs;
    GlibTimer read_back_timer_;
    // The text is in no file, as far as is known: a save went wrong and none has gone well since.
    bool in_no_file_ = false;
    // The buffer's modified flag at the start of the save, whose changes end_save() passes on; and
    // whether the text changed while the file was written.
    bool modified_before_save_ = false;
    bool edited_while_writing_ = false;
    // Another format was chosen since the save that wrote the file last (mark_modified()).
    bool other_format_ = false;
    // The format of the latest save, which the file is compared in.
    TextFormat saved_format_;
    // set_locked(): the notifications held back while a job edits the buffer, and whether the
    // view was editable before the lock.
    HeldEvents held_;
    // The same while one Undo or Redo runs, which can be thousands of edits (a Replace All, a
    // merge); it does not lock the page. And whether the text was modified before it.
    HeldEvents in_history_;
    bool modified_before_history_ = false;
    // The text that the page's file holds, or that a new document starts with: an Undo or a Redo
    // that comes to it makes the document unmodified. None while the file holds something else: a
    // recovered text, a save that went wrong, Keep mine, a merge, another format to save in.
    std::optional<TextMark> file_text_;
    bool editable_before_lock_ = true;
    double pending_scroll_ = 0.0; // the position restore_view_position() is putting back
    // The looks at a link and the reads of the file back; their answers never outlive the page.
    BackgroundScope checks_;
    gtkx::AsyncGuard<EditorPage> guard_{this}; // last member: it goes first
};

} // namespace vermilion::ui
