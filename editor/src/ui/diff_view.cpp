// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Builds the body of the diff window and shows a report in it: the panes, titles and status line.

#include "ui/diff_view.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

#include "core/diff_rows.h"
#include "core/search_messages.h"

namespace vermilion::ui {

namespace {

// The pixels of the body's margins and gaps.
constexpr int kTitleStartMargin = 4;
constexpr int kTitleVerticalMargin = 2;
constexpr int kColumnGap = 4;

// A title above a pane: a left-aligned label that cuts a long text in the middle.
GtkWidget* make_title() {
    GtkWidget* label = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_MIDDLE);
    gtk_widget_set_margin_start(label, kTitleStartMargin);
    gtk_widget_set_margin_top(label, kTitleVerticalMargin);
    gtk_widget_set_margin_bottom(label, kTitleVerticalMargin);
    return label;
}

// A column of the row: a vertical box holding its title, then its pane's scrolled window.
GtkWidget* make_column(GtkWidget* title, GtkWidget* pane) {
    GtkWidget* column = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(column), title);
    gtk_box_append(GTK_BOX(column), pane);
    return column;
}

// The advance of one digit and the height of one line, in the view's font.
struct Measure {
    double advance = 0.0;
    int height = 0;
};

Measure measure_font(GtkWidget* view) {
    gtkx::ObjectPtr<PangoLayout> layout =
        gtkx::ObjectPtr<PangoLayout>::adopt(gtk_widget_create_pango_layout(view, "0000000000"));
    int width = 0;
    int height = 0;
    pango_layout_get_size(layout.get(), &width, &height);
    Measure m;
    m.advance = static_cast<double>(width) / (10.0 * PANGO_SCALE);
    m.height = static_cast<int>(std::lround(static_cast<double>(height) / PANGO_SCALE));
    return m;
}

} // namespace

DiffView::DiffView()
    : root_(gtkx::ObjectPtr<GtkWidget>::adopt_floating(gtk_box_new(GTK_ORIENTATION_VERTICAL, 0))) {
    left_title_ = make_title();
    right_title_ = make_title();
    gtk_widget_add_css_class(left_.widget(), "vm-editor-well");
    gtk_widget_add_css_class(right_.widget(), "vm-editor-well");
    GtkWidget* left_column = make_column(left_title_, left_.widget());
    GtkWidget* right_column = make_column(right_title_, right_.widget());
    GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, kColumnGap);
    gtk_box_set_homogeneous(GTK_BOX(row), TRUE);
    gtk_widget_set_vexpand(row, TRUE);
    gtk_box_append(GTK_BOX(row), left_column);
    gtk_box_append(GTK_BOX(row), right_column);
    GtkWidget* status = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(status, "vm-statusbar");
    message_ = gtk_label_new("");
    gtk_widget_add_css_class(message_, "vm-status-message");
    gtk_label_set_xalign(GTK_LABEL(message_), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(message_), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(message_, TRUE);
    gtk_box_append(GTK_BOX(status), message_);
    formats_ = gtk_label_new("");
    gtk_widget_add_css_class(formats_, "vm-status-panel");
    gtk_widget_set_visible(formats_, FALSE);
    gtk_box_append(GTK_BOX(status), formats_);
    GtkWidget* note_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(note_row, "vm-change-banner");
    note_ = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(note_), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(note_), TRUE);
    gtk_widget_set_hexpand(note_, TRUE);
    gtk_box_append(GTK_BOX(note_row), note_);
    gtk_widget_set_visible(note_row, FALSE);
    gtk_box_append(GTK_BOX(root_.get()), note_row);
    gtk_box_append(GTK_BOX(root_.get()), row);
    gtk_box_append(GTK_BOX(root_.get()), status);
    left_.set_fold_listener([this](std::size_t index) { open_fold(index); });
    right_.set_fold_listener([this](std::size_t index) { open_fold(index); });
    right_.gutter().set_listener([this](std::size_t row, DiffChoice choice) {
        const std::vector<DiffChange>& changes = changes_.layout.changes;
        const auto it = std::lower_bound(
            changes.begin(), changes.end(), row,
            [](const DiffChange& change, std::size_t at) { return change.row_begin < at; });
        if (ready_ && it != changes.end() && it->row_begin == row) {
            make_current(static_cast<std::size_t>(it - changes.begin()));
            choose(choice);
        }
    });
}

void DiffView::apply_look(const EditorLook& look) {
    left_.apply_look(look);
    right_.apply_look(look);
}

void DiffView::set_syntax_files(const std::string& left, const std::string& right) {
    left_.set_syntax_file(left);
    right_.set_syntax_file(right);
}

void DiffView::set_titles(const std::string& left, const std::string& right) {
    gtk_label_set_text(GTK_LABEL(left_title_), left.c_str());
    gtk_label_set_text(GTK_LABEL(right_title_), right.c_str());
}

std::string DiffView::left_title() const {
    return gtk_label_get_text(GTK_LABEL(left_title_));
}

std::string DiffView::right_title() const {
    return gtk_label_get_text(GTK_LABEL(right_title_));
}

void DiffView::show(const DiffReport& report, std::function<void()> done) {
    if (report.kind == ReportKind::Cancelled) {
        return;
    }
    const bool had_folds = fold_count() != 0;
    again_.reset();
    scroll_.forget();
    forget_changes();
    changes_ = changes_of(report);
    gtk_label_set_text(GTK_LABEL(message_), report.message.c_str());
    if (report.kind == ReportKind::Problem) {
        gtk_label_set_text(GTK_LABEL(formats_), "");
        gtk_widget_set_visible(formats_, FALSE);
    } else {
        gtk_label_set_text(GTK_LABEL(formats_), report.formats.c_str());
        gtk_widget_set_visible(formats_, TRUE);
    }
    waiting_ = 2;
    done_ = std::move(done);
    if (report.kind == ReportKind::Problem) {
        left_.show(std::string(), DiffLayout{}, [this] { pane_done(); });
        right_.show(std::string(), DiffLayout{}, [this] { pane_done(); });
    } else {
        fill_panes(report, false);
    }
    if (had_folds) {
        folds_changed();
    }
}

DiffReport DiffView::changes_of(const DiffReport& report) {
    DiffReport changes;
    if (report.kind == ReportKind::Different) {
        changes.kind = report.kind;
        changes.layout.changes = report.layout.changes;
        changes.left_place = report.left_place;
        changes.right_place = report.right_place;
        changes.newline_note = report.newline_note;
    }
    return changes;
}

void DiffView::fill_panes(const DiffReport& report, bool behind) {
    left_.set_marks(report.left_marks);
    right_.set_marks(report.right_marks);
    left_.show(report.left_text, report.layout, [this] { pane_done(); }, behind);
    right_.show(report.right_text, report.layout, [this] { pane_done(); }, behind);
}

// Until the panes have their new text the old one stays, with its changes.
void DiffView::show_again(const DiffReport& report, std::size_t right_line,
                          const std::string& message, std::function<void()> done) {
    if (report.kind != ReportKind::Identical && report.kind != ReportKind::Different) {
        show(report, std::move(done));
        return;
    }
    again_ = Again{right_line, message, report.message, report.formats, changes_of(report)};
    waiting_ = 2;
    done_ = std::move(done);
    fill_panes(report, true);
}

// Both panes have their new text behind what they show.
std::size_t DiffView::take_again() {
    const Again again = std::move(*again_);
    again_.reset();
    changes_ = again.changes;
    ready_ = false;
    const bool folds_shown = left_.folds_shown();
    scroll_.forget();
    left_.attach();
    right_.attach();
    if (folds_shown) {
        left_.show_all_folds(true);
        right_.show_all_folds(true);
    }
    const std::vector<DiffChange>& changes = changes_.layout.changes;
    const std::vector<std::size_t> visit = changes_to_visit(changes_.layout);
    const auto it = std::find_if(visit.begin(), visit.end(), [&](std::size_t i) {
        return changes[i].b_begin >= again.right_line;
    });
    const std::size_t current = visit.empty() ? 0 : it != visit.end() ? *it : visit.front();
    std::string text = again.message;
    if (text.empty()) {
        text = changes.empty() ? again.status : change_status(changes_, current);
    }
    gtk_label_set_text(GTK_LABEL(message_), text.c_str());
    gtk_label_set_text(GTK_LABEL(formats_), again.formats.c_str());
    gtk_widget_set_visible(formats_, TRUE);
    return current;
}

void DiffView::set_note(const std::string& text) {
    gtk_label_set_text(GTK_LABEL(note_), text.c_str());
    gtk_widget_set_visible(gtk_widget_get_parent(note_), text.empty() ? FALSE : TRUE);
}

std::string DiffView::note() const {
    return gtk_label_get_text(GTK_LABEL(note_));
}

void DiffView::offer_choices(bool offered, bool on) {
    choices_offered_ = offered;
    choices_on_ = on;
    show_choices();
    if (changes_listener_) {
        changes_listener_();
    }
}

bool DiffView::has_open_place() const {
    const std::vector<DiffChange>& changes = changes_.layout.changes;
    return ready_ && std::any_of(changes.begin(), changes.end(),
                                 [](const DiffChange& c) { return c.place != kNoPlace; });
}

bool DiffView::can_choose(DiffChoice choice) const {
    return choices_offered_ && choices_on_ && change_count() != 0 &&
           vermilion::can_choose(changes_.layout.changes[current_], choice);
}

void DiffView::choose(DiffChoice choice) {
    if (can_choose(choice) && choice_listener_) {
        const std::function<void(const DiffChange&, DiffChoice)> run = choice_listener_;
        const DiffChange change = changes_.layout.changes[current_]; // a new report may come
        run(change, choice);
    }
}

void DiffView::set_choice_listener(std::function<void(const DiffChange&, DiffChoice)> chosen) {
    choice_listener_ = std::move(chosen);
}

void DiffView::show_choices() {
    ChoiceRows rows;
    if (ready_ && choices_offered_) {
        for (const DiffChange& change : changes_.layout.changes) {
            for (std::size_t i = 0; i < rows.size(); ++i) {
                if (vermilion::can_choose(change, static_cast<DiffChoice>(i))) {
                    rows[i].push_back(change.row_begin);
                }
            }
        }
    }
    right_.gutter().show_choices({choices_offered_, choices_offered_, has_open_place()}, rows,
                                 choices_on_);
}

void DiffView::show_message(const std::string& text) {
    const bool had_folds = fold_count() != 0;
    again_.reset();
    scroll_.forget();
    forget_changes();
    left_.clear();
    right_.clear();
    waiting_ = 0;
    done_ = nullptr;
    gtk_label_set_text(GTK_LABEL(message_), text.c_str());
    gtk_label_set_text(GTK_LABEL(formats_), "");
    gtk_widget_set_visible(formats_, FALSE);
    if (had_folds) {
        folds_changed();
    }
}

void DiffView::say(const std::string& text) {
    gtk_label_set_text(GTK_LABEL(message_), text.c_str());
}

std::string DiffView::message() const {
    return gtk_label_get_text(GTK_LABEL(message_));
}

std::string DiffView::formats() const {
    return gtk_label_get_text(GTK_LABEL(formats_));
}

bool DiffView::formats_shown() const {
    return gtk_widget_get_visible(formats_) != FALSE;
}

bool DiffView::filling() const {
    return left_.filling() || right_.filling();
}

std::size_t DiffView::change_count() const {
    return ready_ ? changes_.layout.changes.size() : 0;
}

std::size_t DiffView::current_change() const {
    return current_;
}

void DiffView::next_change() {
    if (change_count() == 0) {
        return;
    }
    bool wrapped = false;
    const std::size_t index = next_to_visit(true, &wrapped);
    make_current(index);
    show_change(index, wrapped, true);
}

void DiffView::previous_change() {
    if (change_count() == 0) {
        return;
    }
    bool wrapped = false;
    const std::size_t index = next_to_visit(false, &wrapped);
    make_current(index);
    show_change(index, wrapped, false);
}

std::size_t DiffView::next_to_visit(bool forward, bool* wrapped) const {
    const std::vector<std::size_t> visit = changes_to_visit(changes_.layout);
    const auto after = std::upper_bound(visit.begin(), visit.end(), current_);
    const auto from = std::lower_bound(visit.begin(), visit.end(), current_);
    *wrapped = forward ? after == visit.end() : from == visit.begin();
    if (forward) {
        return *wrapped ? visit.front() : *after;
    }
    return *wrapped ? visit.back() : *(from - 1);
}

void DiffView::set_changes_listener(std::function<void()> changed) {
    changes_listener_ = std::move(changed);
}

void DiffView::make_current(std::size_t index) {
    current_ = index;
    const DiffChange& change = changes_.layout.changes[index];
    left_.set_band(change.row_begin, change.row_end);
    right_.set_band(change.row_begin, change.row_end);
    left_.put_cursor(change.row_begin); // its number is the bold one
    right_.put_cursor(change.row_begin);
    left_.scroll_to_row(change.row_begin);
    right_.scroll_to_row(change.row_begin);
    if (current_listener_) {
        current_listener_();
    }
}

void DiffView::show_change(std::size_t index, bool wrapped, bool forward) {
    std::string text = change_status(changes_, index);
    if (wrapped) {
        text += ". ";
        text += wrapped_message(forward);
    }
    gtk_label_set_text(GTK_LABEL(message_), text.c_str());
}

void DiffView::forget_changes() {
    const bool had = change_count() != 0;
    changes_ = DiffReport{};
    ready_ = false;
    current_ = 0;
    if (had && changes_listener_) {
        changes_listener_();
    }
}

void DiffView::pane_done() {
    if (--waiting_ > 0) {
        return;
    }
    const bool had_changes = change_count() != 0;
    const bool had_folds = fold_count() != 0;
    const std::optional<std::size_t> again =
        again_ ? std::optional<std::size_t>(take_again()) : std::nullopt;
    if (!changes_.layout.changes.empty()) {
        ready_ = true;
        make_current(again.value_or(changes_to_visit(changes_.layout).front()));
    }
    show_choices();
    if ((ready_ || had_changes) && changes_listener_) {
        changes_listener_();
    }
    if (fold_count() != 0 || (again && had_folds)) {
        folds_changed();
    }
    std::function<void()> done = std::move(done_);
    done_ = nullptr;
    if (done) {
        done();
    }
}

int DiffView::text_width(int columns) const {
    const Measure m = measure_font(left_.view());
    GtkTextView* view = GTK_TEXT_VIEW(left_.view());
    return static_cast<int>(std::ceil((columns + 1) * m.advance)) +
           gtk_text_view_get_left_margin(view) + gtk_text_view_get_right_margin(view);
}

int DiffView::text_height(int lines) const {
    const Measure m = measure_font(left_.view());
    GtkTextView* view = GTK_TEXT_VIEW(left_.view());
    return lines * m.height + gtk_text_view_get_top_margin(view) +
           gtk_text_view_get_bottom_margin(view);
}

} // namespace vermilion::ui
