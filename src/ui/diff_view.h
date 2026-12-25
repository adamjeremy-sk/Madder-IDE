// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The body of the diff window: the two panes side by side under their titles, and a status line.

#pragma once

#include <gtk/gtk.h>

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/diff_choice.h"
#include "core/diff_job.h"
#include "core/editor_look.h"
#include "ui/diff_pane.h"
#include "ui/diff_scroll.h"
#include "ui/gtkx/object_ptr.h"

namespace vermilion::ui {

// The body of the diff window (M2.6): a vertical box that holds a row of two columns of the same
// width, then the status line. The left column holds the left title, then the pane of
// PaneSide::Left; the right column the right title, then the pane of PaneSide::Right. A title is
// a label that cuts a long text in the middle. Each pane's scrolled window has the class
// "vm-editor-well", so it is drawn sunken like the editor. The status line is a box of the class
// "vm-statusbar" holding the message (class "vm-status-message", cut at the end) and, at its
// right, the formats of the two sides in a panel of the class "vm-status-panel", which is hidden
// while it has no text. Read-only: nothing in it changes a text or a file. Main loop only.
//
// The changes of a Different report can be moved through once both panes have its text; one of
// them is the current change. The current change has the band in both panes (DiffPane::set_band
// over its rows) and both panes scroll to its first row (DiffPane::scroll_to_row).
//
// The two panes scroll together (DiffScroll, amendment A12): up and down by row, sideways by value.
// A new report or message forgets where they were scrolled to.
//
// The folds (amendments A1 and A13): both panes show the folds of a report closed. A click on the
// marker row of a closed fold, in either pane, opens that fold in both panes (open_fold); Show All
// and Fold Unchanged (show_all_folds) change every fold in both. The panes do not scroll for it:
// GTK keeps the row at the top of each pane, so both keep the same top row.
class DiffView {
public:
    // Empty panes, empty titles, an empty message, the formats panel hidden.
    DiffView();

    DiffView(const DiffView&) = delete;
    DiffView& operator=(const DiffView&) = delete;

    // The vertical box (the view holds a reference; a parent takes its own).
    GtkWidget* widget() const { return root_.get(); }
    DiffPane& left() { return left_; }
    DiffPane& right() { return right_; }

    // Both panes take `look` (DiffPane::apply_look).
    void apply_look(const EditorLook& look);

    // The files whose names give the left and the right pane their syntax colouring
    // (DiffPane::set_syntax_file), for the reports shown from the next show() on.
    void set_syntax_files(const std::string& left, const std::string& right);

    // The titles above the left and the right pane ("On disk: main.cpp (12:04:31)").
    void set_titles(const std::string& left, const std::string& right);
    std::string left_title() const;
    std::string right_title() const;

    // Shows `report`. A Cancelled report changes nothing, and its `done` is never called. Otherwise
    // the panes' link forgets its position (DiffScroll::forget), the fills in progress are stopped
    // (their `done` is never called), and the message and the formats panel change at once: for a
    // Problem the message is report.message and the formats panel is hidden, and both panes show an
    // empty text with an empty layout; for Identical and Different the message is report.message,
    // the formats panel shows report.formats, the left pane shows report.left_text and the right
    // pane report.right_text, both with report.layout. The panes fill in slices (DiffPane::show).
    // The changes and the folds of the report shown before are forgotten at once. When both panes
    // have their text, the first change of a Different report becomes current (the message stays
    // report.message, which is its status), the folds listener is called when the report has
    // folds, and then `done` (may be empty) is called, once, never from inside show(); it may call
    // show() or show_message() again, but must not destroy the view.
    void show(const DiffReport& report, std::function<void()> done);

    // The same for a comparison made again after a choice: everything stays as it is until both
    // panes have their new text, folds that were all shown stay so, and the change that becomes
    // current is the first of those to visit (core/diff_job.h) at or after line `right_line` of the
    // right text, or the first of all when none comes after. `message`, when it is not empty, is
    // shown instead of that change's status.
    void show_again(const DiffReport& report, std::size_t right_line, const std::string& message,
                    std::function<void()> done);

    // A line above the panes that says that a text is not as it was compared; empty hides it.
    void set_note(const std::string& text);
    std::string note() const;

    // Whether the choices are offered (the right side is an open document), and whether they can be
    // made now (not in one that is read-only). Off and not offered until this is called.
    void offer_choices(bool offered, bool on);
    bool choices_offered() const { return choices_offered_; }
    // Whether the report shown has an open place, so that Keep Mine means something.
    bool has_open_place() const;
    // Whether `choice` can be made for the current change; and making it (the listener is told).
    bool can_choose(DiffChoice choice) const;
    void choose(DiffChoice choice);
    // `chosen` (may be empty) gets the change, which is the current one by then, and the choice:
    // from choose() or from a button in the gutter. It must not destroy the view.
    void set_choice_listener(std::function<void(const DiffChange&, DiffChoice)> chosen);

    // Stops the fills in progress (their `done` is never called), forgets the changes, the folds
    // and the panes' scroll position, empties both panes (no text, no colours), shows `text` as the
    // message and hides the formats panel. The titles stay.
    void show_message(const std::string& text);

    // The number of changes that can be moved through: those of the Different report shown, from
    // the time both panes have its text until the next show() or show_message(); otherwise 0.
    std::size_t change_count() const;
    // The current change, counted from 0; 0 while change_count() is 0.
    std::size_t current_change() const;

    // Next Change: the change after the current one becomes current, among those to visit
    // (changes_to_visit() in core/diff_job.h: the open places first); after the last, the first,
    // and the message then ends with ". " and wrapped_message(true) ("Wrapped to the top").
    // Otherwise the message is change_status() of the report and the new current change. Does
    // nothing while change_count() is 0.
    void next_change();
    // Previous Change: as next_change(), towards the first; before the first comes the last, with
    // ". " and wrapped_message(false) ("Wrapped to the bottom").
    void previous_change();

    // `changed` (may be empty; replaces the one set before) is called each time change_count()
    // changes, after the change. It must not destroy the view.
    void set_changes_listener(std::function<void()> changed);

    // `moved` (may be empty) is called each time a change becomes the current one.
    void set_current_listener(std::function<void()> moved) { current_listener_ = std::move(moved); }

    // The number of folds of the report shown (those of its layout), from the time both panes have
    // its text until the next show() or show_message(); otherwise 0.
    std::size_t fold_count() const;
    // True while every fold is shown (show_all_folds(true)); false after show(), show_message() and
    // show_all_folds(false).
    bool folds_shown() const;
    // Opens fold `index` in both panes (DiffPane::open_fold) where it stands, then calls the folds
    // listener. Does nothing when `index` is not below fold_count() or the fold is open already. A
    // click on the marker row of a closed fold in either pane calls this.
    void open_fold(std::size_t index);
    // Show All (`all` true) or Fold Unchanged (`all` false, which closes the folds opened alone
    // too) in both panes (DiffPane::show_all_folds), then calls the folds listener. Does nothing
    // while fold_count() is 0.
    void show_all_folds(bool all);
    // `changed` (may be empty; replaces the one set before) is called each time fold_count(),
    // folds_shown() or the open folds change, after the change. It must not destroy the view.
    void set_folds_listener(std::function<void()> changed);

    // Shows `text` as the message; the panes stay.
    void say(const std::string& text);
    // The text of the message of the status line.
    std::string message() const;
    // The text of the formats panel, and whether the panel is shown.
    std::string formats() const;
    bool formats_shown() const;
    // True while either pane is filling.
    bool filling() const;

    // The width in pixels of the text area of a pane that shows `columns` columns of its font with
    // room for one more (the cursor), its left and right margins included.
    int text_width(int columns) const;
    // The height in pixels of the text area of a pane that shows `lines` lines of its font, its
    // top and bottom margins included.
    int text_height(int lines) const;

private:
    // Called by each pane's `done`; when it is the second, makes the first change current (when
    // there is one), calls the folds listener (when there are folds), then calls the view's `done`.
    void pane_done();
    // What the status of a change needs from `report` (changes_).
    static DiffReport changes_of(const DiffReport& report);
    void fill_panes(const DiffReport& report, bool behind);
    // Shows what show_again() filled in behind, and gives the change to go to.
    std::size_t take_again();
    // The changes to visit that come after, or before, the current one; the first or the last with
    // `wrapped` set when there is none.
    std::size_t next_to_visit(bool forward, bool* wrapped) const;
    void show_choices();
    // Makes change `index` current: the band over its rows and the scroll to its first row in
    // both panes.
    void make_current(std::size_t index);
    // Shows change_status() of change `index`, with the wrap notice when `wrapped`.
    void show_change(std::size_t index, bool wrapped, bool forward);
    // Forgets the changes; calls the listener when change_count() was not 0.
    void forget_changes();
    // Calls the folds listener when it is set.
    void folds_changed();

    gtkx::ObjectPtr<GtkWidget> root_;
    DiffPane left_{PaneSide::Left};
    DiffPane right_{PaneSide::Right};
    GtkWidget* left_title_ = nullptr; // the labels are borrowed; root_ owns them
    GtkWidget* right_title_ = nullptr;
    GtkWidget* message_ = nullptr;
    GtkWidget* formats_ = nullptr;
    int waiting_ = 0;            // the panes still filling for the report of done_
    std::function<void()> done_; // the done of the report being shown
    // What the status of a change needs from the report shown (DiffReport::layout holds only its
    // changes: no rows, no folds; no texts), kept from show() on.
    DiffReport changes_;
    bool ready_ = false; // both panes have the text of changes_
    std::size_t current_ = 0;
    std::function<void()> changes_listener_;
    std::function<void()> current_listener_;
    std::function<void()> folds_listener_;
    GtkWidget* note_ = nullptr; // borrowed, as the other labels
    bool choices_offered_ = false;
    bool choices_on_ = false;
    std::function<void(const DiffChange&, DiffChoice)> choice_listener_;
    // What show_again() was given, for the end of its fill.
    struct Again {
        std::size_t right_line = 0;
        std::string message;
        std::string status;
        std::string formats;
        DiffReport changes; // as changes_
    };
    std::optional<Again> again_;
    // The link of the panes' scrolling; declared after the panes, so it is made after them and
    // goes before them.
    DiffScroll scroll_{GTK_TEXT_VIEW(left_.view()), GTK_TEXT_VIEW(right_.view())};
};

} // namespace vermilion::ui
