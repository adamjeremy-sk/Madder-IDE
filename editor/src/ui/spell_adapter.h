// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Spell checking of one editor page: the visible part first, the rest in pieces on a worker
// thread, the edited lines again, and the misspelt words tagged for the view's dotted line.

#pragma once

#include <gtksourceview/gtksource.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/spell_piece.h"
#include "core/spell_words.h"
#include "ui/background_task.h"
#include "ui/glib_timer.h"
#include "ui/gtkx/signal.h"
#include "ui/spell_checker.h"

namespace vermilion::ui {

// The text is checked in pieces of about kPieceChars characters (whole lines, or a long line cut
// at a blank). A piece goes through two halves. On the main thread: GtkSourceView's highlighting
// is made sure of for it (so its context classes are known), its regions without no-spell-check
// are found, and its text copied; then on a worker thread (BackgroundScope) its words are asked
// of a dictionary lent by the checker's pool. Back on the main loop the misspelt words get the
// tag `misspelt_tag()`, which the editor text view dots, and the piece the tag of checked text.
// The next piece is the first unchecked text in view, else after the view, else before it.
//
// GtkSourceView can only find the classes of a part once it has worked through everything before
// it, which for a part far into a long file takes seconds: so the adapter keeps a frontier, the
// end of the text known to be worked through (GtkSourceView's "highlight-updated" moves it, an
// edit takes it back to the line before the edit), and works the frontier forward a piece at a
// time (for about 8 ms a step) before it checks text beyond it.
//
// An edit marks the touched lines; once edits pause for kEditPauseMs, those lines lose the checked
// tag and are checked again. A piece's result is dropped when an edit touched it, or anything else
// changed (its stamp, generation_, is old): the piece stays unchecked and is checked again. A
// change of "highlight-updated" (the classes of a part changed) does the same for its lines.
//
// Main thread only. Not copyable.
class SpellAdapter {
public:
    // `buffer` is the page's buffer and `view` its editor text view (ui/editor_text_view.h);
    // `checker` the window's. All three are borrowed and outlive the adapter. `busy` is asked at
    // each step: while it says true (the page loads or is locked), the checking waits.
    SpellAdapter(GtkSourceBuffer* buffer, GtkWidget* view, SpellChecker& checker,
                 std::function<bool()> busy);
    ~SpellAdapter();

    SpellAdapter(const SpellAdapter&) = delete;
    SpellAdapter& operator=(const SpellAdapter&) = delete;

    // Whether the document is checked: its own choice once set_checking() was called (Tools >
    // Check Spelling), until then the checker's option (Settings). Off takes every mark away.
    bool checking() const;
    void set_checking(bool on);
    bool has_own_choice() const { return own_choice_.has_value(); }

    // The document's own language ("" follows Settings), and the one in use
    // (SpellChecker::language_for). A change checks everything again.
    void set_language(const std::string& tag);
    const std::string& own_language() const { return own_language_; }
    std::string language() const;

    // The misspelt word at `at` (inside it, or just after its last letter): its bounds.
    bool misspelt_at(const GtkTextIter& at, GtkTextIter* start, GtkTextIter* end) const;

    // The next misspelt word after `from` (forward) or before it, round the ends of the text: its
    // bounds. False when there is none.
    bool next_misspelt(const GtkTextIter& from, bool forward, GtkTextIter* start,
                       GtkTextIter* end) const;

    // The tag of the misspelt words (in the buffer's table).
    GtkTextTag* misspelt_tag() const { return misspelt_; }

    // True while checking is on and nothing is left to do: no piece on its way, no edit waiting,
    // and no unchecked text.
    bool settled() const;

    // Whether a piece is on its way to the worker and back, and how many have come back (for the
    // tests).
    bool sending() const { return piece_.has_value(); }
    std::size_t received() const { return received_; }

    // The character offset of the frontier (for the tests).
    int frontier() const;

    // The most processor time one step took on the main thread so far, in microseconds: what a
    // step costs the main loop on a machine that is not busy with other work (the notes' stall
    // figures and the tests, which a loaded machine would otherwise fail).
    std::int64_t longest_step_us() const { return longest_step_us_; }

    static constexpr int kPieceChars = 8192;
    static constexpr unsigned kEditPauseMs = 300;
    // How long a step waits while the page is busy.
    static constexpr unsigned kBusyWaitMs = 200;

private:
    // A piece on its way to the worker and back: its bounds (marks that move with the text),
    // whether an edit touched it, and the stamp it was cut with.
    struct Piece {
        GtkTextMark* start = nullptr; // owned by the buffer; deleted by end_piece()
        GtkTextMark* end = nullptr;
        bool touched = false;
        std::uint64_t generation = 0;
    };
    // What the worker gives back.
    struct Found {
        std::vector<CharRange> misspelt;
        bool dictionary = true; // false: Enchant had no dictionary for the language
    };

    // spell_adapter.cpp: the switches, the edits and the checker's news.
    void start();
    void stop();
    void reset();
    void on_checker(const std::string& word);
    void note_edit(const GtkTextIter& from, const GtkTextIter& to);
    void after_pause();
    void uncheck_lines(const GtkTextIter& from, const GtkTextIter& to);
    void move_frontier_back(const GtkTextIter& to);
    bool touches_piece(const GtkTextIter& from, const GtkTextIter& to) const;

    // spell_adapter_marks.cpp (with the queries above): a word's marks taken away.
    void forget_word(const std::string& word);

    // spell_adapter_pass.cpp: the pass over the text.
    void schedule(unsigned delay_ms);
    void step();
    bool next_piece(GtkTextIter* start) const;
    void cut_piece(const GtkTextIter& start, GtkTextIter* end) const;
    bool work_frontier(const GtkTextIter& start);
    void send(const GtkTextIter& start, const GtkTextIter& end);
    void receive(Found found);
    bool in_view(const GtkTextIter& start, const GtkTextIter& end) const;
    void end_piece();
    void note_step(std::int64_t began);

    GtkSourceBuffer* buffer_; // borrowed; the page owns it
    GtkWidget* view_;         // borrowed; the page owns it
    SpellChecker& checker_;   // borrowed; the window owns it
    std::function<bool()> busy_;
    GtkTextTag* misspelt_ = nullptr;  // owned by the buffer's tag table; removed by the destructor
    GtkTextTag* checked_ = nullptr;   // as misspelt_: the text checked for the stamp in use
    GtkTextMark* frontier_ = nullptr; // owned by the buffer; see the class comment
    GtkTextMark* dirty_start_ = nullptr; // owned by the buffer: the edits since the last pause
    GtkTextMark* dirty_end_ = nullptr;
    bool dirty_ = false;
    std::optional<bool> own_choice_;
    std::string own_language_;
    bool on_ = false;              // checking now (start() ran, stop() did not)
    std::uint64_t generation_ = 1; // the stamp; raised by every change that makes results stale
    std::optional<Piece> piece_;
    bool settled_ = false;
    std::int64_t longest_step_us_ = 0;
    std::size_t received_ = 0;
    std::size_t listener_ = 0;
    GlibTimer edit_pause_;
    GlibTimer step_timer_;
    gtkx::SignalConnection inserted_;
    gtkx::SignalConnection deleted_;
    gtkx::SignalConnection language_changed_;
    gtkx::SignalConnection highlighted_;
    BackgroundScope jobs_; // last: goes first, so no answer reaches a half-destroyed adapter
};

} // namespace vermilion::ui
