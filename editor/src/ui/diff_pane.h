// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// One pane of the diff window: a scrolled diff text view whose text is filled in slices.

#pragma once

#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/diff_fill.h"
#include "core/diff_job.h"
#include "core/diff_rows.h"
#include "core/editor_look.h"
#include "ui/diff_folds.h"
#include "ui/diff_gutter.h"
#include "ui/diff_text_view.h"
#include "ui/gtkx/object_ptr.h"
#include "ui/gtkx/signal.h"

namespace vermilion::ui {

// The names of the pane's click and pointer controllers on its view, so a test can find them.
inline constexpr char kDiffPaneClickController[] = "diff-pane-click";
inline constexpr char kDiffPaneMotionController[] = "diff-pane-motion";

// One side of the diff window (amendment A11): a scrolled window holding a diff text view that
// shows one pane text of a DiffReport (core/diff_job.h) with the colours of its rows. The view is
// read-only with no visible cursor, never wraps, has a gutter of its own with the numbers of its
// side's lines and, when they are shown, the buttons of the choices (ui/diff_gutter.h), but not
// GtkSourceView's line numbers, which would count the rows, and no current-line band,
// and carries the class kEditorFontClass (ui/font_css.h), so it has the editor's font. Every
// buffer of the pane is a GtkSourceBuffer without bracket matching and without undo. The text is
// filled on the main loop in slices (next_slice_end() of kDiffFillSlice bytes, one slice per idle
// call, below GTK's redraw priority) into a buffer that no view holds, while the view shows an
// empty buffer; the filled buffer is then attached, so the fill costs no layout. Main loop only.
//
// The folds (amendments A1 and A13): the fold tags of diff_folds.h are made in every buffer the
// pane fills, and the folds of its layout are tagged after the text, kDiffFoldBatch per idle call,
// before the buffer is attached, so a text is never laid out unfolded. The pane shows its text
// folded; folds open alone (open_fold) or all at once (show_all_folds). A click on the marker row
// of a closed fold calls the fold listener, and the pointer is a hand over such a row; the pane
// opens nothing by itself, so its owner can open the fold in both panes.
//
// Syntax colouring (design item 17): set_syntax_file() names the file whose language colours the
// texts the pane shows from then on. The language is set on a buffer only once its text and its
// folds are in and it is attached, so the fill costs nothing more. The row colours are painted
// below the text, and syntax highlighting puts its tags below the fold tags, so on a marker row
// the marker tag's colours win.
class DiffPane {
public:
    // An empty pane for `side`. Its paint, set on the view for the pane's whole life, has no runs,
    // no band, and the colours diff_shade_colours(nullptr, false) and diff_band_colours(nullptr,
    // false) (the light ones) until apply_look(); the marker text colour is
    // diff_marker_text_fallback(false) until then. The view gets a click controller (primary
    // button, named kDiffPaneClickController; its "released" calls click_at()) and a pointer
    // controller (named kDiffPaneMotionController; "motion" calls hover_at(), "leave" puts the
    // text pointer back); GTK starts it with the text pointer ("text").
    explicit DiffPane(PaneSide side);
    // Stops a fill (its `done` is never called) and takes the paint off the view, which may live
    // on in a parent after the pane is gone.
    ~DiffPane();

    DiffPane(const DiffPane&) = delete;
    DiffPane& operator=(const DiffPane&) = delete;

    // The scrolled window (the pane holds a reference; a parent takes its own).
    GtkWidget* widget() const { return scrolled_.get(); }
    // The diff text view inside it (borrowed: the scrolled window owns it).
    GtkWidget* view() const { return view_; }

    // Sets the scheme editor_scheme(look.dark) on every buffer of the pane (the empty one, the one
    // shown and the one being filled) and on every buffer it makes later, the paint's colours to
    // diff_shade_colours() and its band colours to diff_band_colours() of that scheme, and the
    // view's tab width, and the marker tag of the buffer shown and of the buffer being filled to
    // the text colour diff_marker_text_colour() of that scheme with the paint's new Marker colour
    // behind it (set_marker_colours); then redraws. The current-line band, the auto-indent and the
    // bracket shading of the look are not used (the panes never show a band, take no typing and
    // never shade brackets), nor its font (the class gives it).
    void apply_look(const EditorLook& look);

    // The language of the texts shown from the next show() on: guess_source_language(file)
    // (ui/source_language.h, as the editor guesses it), none (plain text) when nothing matches or
    // `file` is empty. The text shown now keeps its language.
    void set_syntax_file(const std::string& file);

    // Shows `text` (UTF-8: the rows joined by LF, as DiffReport gives a pane text, so row r is
    // line r) with the colours of the rows of `layout` on this pane's side and its folds. First
    // stops a fill in progress (its `done` is never called). The view at once shows the empty
    // buffer, no colours, no band and no folds; `text` goes into a new buffer with the fold tags
    // (add_fold_tags, the current marker colours), one slice per idle call, then the folds of
    // layout.folds, kDiffFoldBatch per idle call (tag_folds; none when it has none). When all of it
    // is in, the cursor is put at the start, the buffer is attached to the view and then gets the
    // language of set_syntax_file(), the paint gets the runs shade_runs(layout, side), every fold
    // is closed, and then `done` (may be empty) is
    // called, last: it may call show() or clear() again, but must not destroy the pane. `done` is
    // never called from inside show(), not even for an empty text.
    //
    // `behind` true: the pane goes on showing what it shows until the owner calls attach(), after
    // `done`, so that both panes change at once and nothing flickers when a comparison is made
    // again after a choice.
    void show(std::string text, const DiffLayout& layout, std::function<void()> done,
              bool behind = false);
    void attach();

    // The words to mark in the text of the next show(), whose rows they name, in row order.
    void set_marks(std::vector<RowMark> marks) { marks_ = std::move(marks); }

    DiffGutter& gutter() { return *gutter_; }

    // Stops a fill in progress (its `done` is never called), then shows the empty buffer, no
    // colours, no band and no folds.
    void clear();

    // The band of the current change: the rows `begin` to `end` (not included) are painted in the
    // band colours of their shades; begin == end takes the band away. Redraws. The band stays
    // until the next set_band(), show() or clear().
    void set_band(std::size_t begin, std::size_t end);

    // Scrolls the view so that the top of `row` (line `row` of the text shown when the scroll
    // runs; a row past the last is the last row) is a quarter of the way down the pane and the
    // start of its line is at the left edge, as GTK scrolls to a line start (to the left margin).
    // The scroll runs from an idle callback of G_PRIORITY_LOW, so after GTK has laid out the whole
    // text: earlier, GTK places a far row by the heights of lines it has not laid out yet and
    // misses it. A call while a scroll waits replaces its row; show(), clear() and the pane's
    // destruction cancel it.
    void scroll_to_row(std::size_t row);

    // Puts the cursor at the start of `row`, and with it nothing is selected.
    void put_cursor(std::size_t row);

    // True while a scroll of scroll_to_row() waits to run.
    bool scrolling() const { return scroll_source_ != 0; }

    // True from show() until its fill ends (just before its `done`) or is stopped.
    bool filling() const { return fill_source_ != 0; }

    // The number of folds of the text shown: those of the layout of the last show(), once its fill
    // has ended; 0 while a fill runs and after clear().
    std::size_t fold_count() const { return shown_folds_.size(); }
    // True while every fold is shown (show_all_folds(true)); false after show(), clear() and
    // show_all_folds(false).
    bool folds_shown() const { return all_shown_; }
    // True when fold `index` (below fold_count()) shows its rows: every fold is shown, or it was
    // opened alone; false for an index not below fold_count().
    bool fold_open(std::size_t index) const;
    // Opens fold `index` alone (open_fold of diff_folds.h): its rows show, its marker hides. Does
    // nothing when `index` is not below fold_count() or the fold is already open.
    void open_fold(std::size_t index);
    // Show All (`all` true): every fold shows its rows and every marker hides (show_all_folds of
    // diff_folds.h). `all` false folds every fold again, those opened alone too (close_fold), and
    // shows every marker. Does nothing while fold_count() is 0.
    void show_all_folds(bool all);
    // `clicked` (may be empty; replaces the one set before) is called with the index of a fold
    // when its marker row is clicked while it is closed. It may open folds, but must not destroy
    // the pane.
    void set_fold_listener(std::function<void(std::size_t)> clicked);
    // What a click at (`x`, `y`) does, in the view's widget coordinates: nothing (false) while the
    // buffer shown has a selection (a drag that selected text is not a click); otherwise, when the
    // row there (the line whose height holds `y`) is the marker row of a closed fold, calls the
    // fold listener with its index and returns true; false for any other place.
    bool click_at(double x, double y);
    // The pointer at (`x`, `y`), in the view's widget coordinates: "pointer" (a hand) over the
    // marker row of a closed fold, "text" anywhere else.
    void hover_at(double x, double y);
    // True while the pointer is a hand (the last hover_at() found a closed fold's marker row).
    bool pointer_on_marker() const { return pointer_on_marker_; }

private:
    // The idle callback of the fill; `data` is the pane.
    static gboolean on_fill(gpointer data);
    // Inserts the next slice of the text, or, once it is all in, tags the next batch of folds;
    // true while more remain, false once finish_fill() has run.
    bool fill_slice();
    // Attaches the filled buffer, unless it is `behind`, and calls `done` last.
    void finish_fill();
    void tag_marks(std::size_t end);
    // Removes the idle source and drops what the fill held (buffer, text, runs, done).
    void stop_fill();
    // The idle callback of scroll_to_row(); `data` is the pane.
    static gboolean on_scroll(gpointer data);
    // Scrolls to scroll_row_ in the text shown now.
    void scroll_now();
    // Removes the idle source of a scroll that waits.
    void stop_scroll();
    // Cancels a scroll that waits; the view shows the empty buffer, and the paint has no runs and
    // no band.
    void show_empty();
    // A new buffer: no bracket matching, no undo, the scheme of apply_look() when there is one.
    gtkx::ObjectPtr<GtkSourceBuffer> make_buffer() const;
    // The fold at (`x`, `y`) in the view's widget coordinates when the row there is the marker row
    // of a closed fold; fold_count() otherwise.
    std::size_t closed_marker_at(double x, double y) const;
    // Sets the pointer: a hand when `hand`, otherwise the text pointer.
    void set_pointer(bool hand);

    PaneSide side_;
    gtkx::ObjectPtr<GtkWidget> scrolled_;
    GtkWidget* view_ = nullptr;                    // owned by scrolled_
    gtkx::ObjectPtr<GtkSourceStyleScheme> scheme_; // the look's; null before apply_look()
    gtkx::ObjectPtr<GtkSourceLanguage> language_;  // of set_syntax_file(); null: plain text
    gtkx::ObjectPtr<GtkSourceBuffer> empty_;       // empty: shown during a fill and after clear()
    gtkx::ObjectPtr<GtkSourceBuffer> shown_;       // the filled buffer the view shows, or null
    gtkx::ObjectPtr<GtkSourceBuffer> next_;        // the buffer being filled, or null
    std::string text_;                             // the text being filled
    std::size_t offset_ = 0;                       // the bytes of text_ already in next_
    std::vector<ShadeRun> runs_;                   // the runs of the text being filled
    std::function<void()> done_;                   // the fill's done
    guint fill_source_ = 0;                        // the fill's idle source, or 0
    std::size_t scroll_row_ = 0;                   // the row of the scroll that waits
    guint scroll_source_ = 0;                      // its idle source, or 0
    DiffPaint paint_;                              // borrowed by the view
    GdkRGBA marker_text_{};                        // the marker text colour of the look
    FoldTags next_tags_;                           // the fold tags of next_
    std::vector<DiffFold> folds_;                  // the folds of the text being filled
    std::size_t folds_tagged_ = 0;                 // how many of folds_ are tagged in next_
    std::vector<RowMark> marks_;                   // the marks of the text being filled
    std::size_t marks_tagged_ = 0;                 // how many of them are tagged in next_
    GtkTextTag* next_word_ = nullptr;              // borrowed: the tag of the marks in next_
    GtkTextTag* shown_word_ = nullptr;             // and in shown_
    GdkRGBA word_{};                               // its colour, of the look
    std::vector<std::uint32_t> numbers_;           // the line numbers of the text being filled
    bool behind_ = false;                          // the fill waits for attach() once it is in
    std::unique_ptr<DiffGutter> gutter_;
    FoldTags shown_tags_;               // the fold tags of shown_
    std::vector<DiffFold> shown_folds_; // the folds of the text shown
    std::vector<std::size_t> opened_;   // the folds of shown_ opened alone
    bool all_shown_ = false;            // every fold of shown_ is shown
    std::function<void(std::size_t)> fold_listener_;
    bool pointer_on_marker_ = false;
    // Declared last, so they are disconnected first; the controllers belong to the view.
    gtkx::SignalConnection click_signal_;
    gtkx::SignalConnection motion_signal_;
    gtkx::SignalConnection leave_signal_;
};

} // namespace vermilion::ui
