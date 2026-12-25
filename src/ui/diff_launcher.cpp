// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Runs the diff window's comparisons: the window, the worker, Refresh, the reads and the returns.

#include "ui/diff_launcher.h"

#include <glib.h>

#include <algorithm>
#include <utility>

#include "core/diff_choice.h"
#include "core/text_lines.h"
#include "core/translate.h"

namespace vermilion::ui {

std::string time_of_day(GDateTime* time) {
    if (time == nullptr) {
        return std::string();
    }
    g_autofree char* text = g_date_time_format(time, "%H:%M:%S");
    return text == nullptr ? std::string() : std::string(text);
}

std::string local_time_text() {
    g_autoptr(GDateTime) now = g_date_time_new_now_local();
    return time_of_day(now);
}

std::string diff_title(std::string_view label, std::string_view time) {
    std::string result(label);
    result += " (";
    result += time;
    result += ")";
    return result;
}

DiffLauncher::DiffLauncher(GtkApplication* app, DiffClock clock)
    : app_(app), clock_(clock ? std::move(clock) : DiffClock(local_time_text)) {}

DiffLauncher::~DiffLauncher() {
    watch_.reset();
    prepared_.reset();
    scope_.reset();
    if (window_ != nullptr) {
        GtkWindow* window = window_->window();
        window_destroy_.disconnect();
        // Off the screen while the link of its panes can still end their scrolls (DiffScroll).
        gtk_widget_set_visible(GTK_WIDGET(window), FALSE);
        window_.reset();
        gtk_window_destroy(window);
    }
}

void DiffLauncher::compare(Request request) {
    release_read();
    if (request.closed) {
        returns_.push_back(std::move(request.closed));
        request.closed = nullptr;
    }
    if (window_ == nullptr) {
        open_window(request.parent);
    } else if (request.parent != nullptr && request.parent != parent_) {
        gtk_window_set_transient_for(window_->window(), request.parent);
        gtk_window_set_destroy_with_parent(window_->window(), TRUE);
        parent_ = request.parent;
    }
    current_ = std::move(request);
    chosen_lines_.clear();
    window_->present();
    start();
}

void DiffLauncher::apply_look(const EditorLook& look) {
    look_ = look;
    if (window_ != nullptr) {
        window_->view().apply_look(look);
    }
}

void DiffLauncher::font_changed() {
    if (window_ != nullptr && look_) {
        window_->view().apply_look(*look_);
    }
}

void DiffLauncher::open_window(GtkWindow* parent) {
    DiffWindow::Host host;
    host.refresh = [this] { start(); };
    host.take_back = [this] { take_back(); };
    window_ = std::make_unique<DiffWindow>(app_, parent, std::move(host));
    parent_ = parent;
    if (look_) {
        window_->view().apply_look(*look_);
    }
    window_->view().set_choice_listener(
        [this](const DiffChange& change, DiffChoice choice) { choose(change, choice); });
    window_destroy_ = gtkx::connect<void(GtkWidget*)>(GTK_WIDGET(window_->window()), "destroy",
                                                      [this](GtkWidget*) { on_destroyed(); });
}

void DiffLauncher::start() {
    // The old scope goes, so the comparison in progress never delivers.
    scope_ = std::make_unique<BackgroundScope>();
    prepared_.reset();
    again_.reset();
    if (!current_.prepare) {
        take_sides();
        return;
    }
    prepared_ = std::make_shared<bool>(true);
    busy_ = true;
    window_->view().show_message(std::string(tr(kDiffComparingMessage)));
    current_.prepare([this, wanted = std::weak_ptr<bool>(prepared_)] {
        if (!wanted.expired()) {
            prepared_.reset(); // a second call does nothing
            take_sides();
        }
    });
}

void DiffLauncher::start_again(std::size_t right_line, std::string message) {
    scope_ = std::make_unique<BackgroundScope>();
    prepared_.reset();
    again_ = Again{right_line, std::move(message), window_->view().has_open_place()};
    take_sides();
}

void DiffLauncher::choose(const DiffChange& change, DiffChoice choice) {
    if (busy_ || window_ == nullptr || compared_ == nullptr || !current_.target.choose) {
        return;
    }
    Made made{change, choice, std::nullopt, places_hold(*compared_)};
    std::size_t after = change.b_end; // the line of the right text after what is chosen
    if (choice != DiffChoice::KeepMine) {
        made.edit =
            choice_edit(compared_->left.side.text, compared_->right.side.text, change, choice);
        after = made.edit->begin + line_starts(made.edit->text).size() - 1;
    }
    watch_.reset(); // the choice changes the text too
    if (!current_.target.choose(made)) {
        start_again(change.b_begin, std::string(tr(kDiffChoiceLateMessage)));
        return;
    }
    chosen_lines_.push_back(change.b_begin);
    start_again(after, std::string());
}

void DiffLauncher::take_back() {
    if (busy_ || window_ == nullptr || !current_.target.take_back) {
        return;
    }
    std::shared_ptr<void> watch = std::move(watch_);
    if (!current_.target.take_back()) {
        watch_ = std::move(watch);
        window_->view().say(std::string(tr(kDiffNothingToTakeBackMessage)));
        return;
    }
    const std::size_t line = chosen_lines_.empty() ? 0 : chosen_lines_.back();
    if (!chosen_lines_.empty()) {
        chosen_lines_.pop_back();
    }
    start_again(line, std::string(tr(kDiffTakenBackMessage)));
}

void DiffLauncher::take_sides() {
    watch_.reset();
    std::optional<DiffRequest> sides;
    if (current_.take) {
        sides = current_.take();
    }
    DiffView& view = window_->view();
    view.set_note(std::string());
    if (!sides) {
        busy_ = false;
        view.offer_choices(false, false);
        view.show_message(current_.gone ? current_.gone() : std::string(tr(kDiffGoneMessage)));
        release_read();
        return;
    }
    const std::string time = clock_();
    view.set_titles(diff_title(current_.left_label, time), diff_title(current_.right_label, time));
    if (!again_) {
        view.show_message(std::string(tr(kDiffComparingMessage)));
    }
    view.offer_choices(static_cast<bool>(current_.target.choose),
                       current_.target.can_change && current_.target.can_change());
    if (current_.watch) {
        watch_ = current_.watch([this](const std::string& line) {
            if (window_ != nullptr) {
                window_->view().set_note(line);
            }
        });
    }
    view.set_syntax_files(sides->left.syntax_file, sides->right.syntax_file);
    busy_ = true;
    auto request = std::make_shared<DiffRequest>(std::move(*sides));
    scope_->run<DiffSnapshot>(
        [request](const CancelCheck& cancelled) { return read_sides(*request, cancelled); },
        [this](DiffSnapshot snapshot) { on_read(std::move(snapshot)); },
        BackgroundPriority::Normal);
}

void DiffLauncher::on_read(DiffSnapshot snapshot) {
    release_read();
    auto shared = std::make_shared<const DiffSnapshot>(std::move(snapshot));
    compared_ = shared;
    scope_->run<DiffReport>(
        [shared](const CancelCheck& cancelled) { return compare_sides(*shared, cancelled); },
        [this](DiffReport report) { on_report(std::move(report)); }, BackgroundPriority::Normal);
}

void DiffLauncher::on_report(DiffReport report) {
    if (!again_) {
        window_->view().show(report, [this] { busy_ = false; });
        return;
    }
    const Again again = std::move(*again_);
    again_.reset();
    std::string message = again.message;
    const bool place = std::any_of(report.layout.changes.begin(), report.layout.changes.end(),
                                   [](const DiffChange& c) { return c.place != kNoPlace; });
    if (message.empty() && again.had_place && !place) {
        message = std::string(tr(kDiffAllDecidedMessage));
    }
    window_->view().show_again(report, again.right_line, message, [this] { busy_ = false; });
}

void DiffLauncher::on_destroyed() {
    // GTK has already cleared the window's transient parent here, so the launcher's own parent_
    // is asked.
    const bool parent_gone =
        parent_ != nullptr && gtk_widget_in_destruction(GTK_WIDGET(parent_)) != FALSE;
    std::function<void()> read = std::move(current_.read);
    std::vector<std::function<void()>> returns = std::move(returns_);
    returns_.clear();
    watch_.reset();
    current_ = Request{};
    prepared_.reset();
    scope_.reset();
    compared_.reset();
    again_.reset();
    window_.reset();
    parent_ = nullptr;
    busy_ = false;
    if (read) {
        read();
    }
    if (!parent_gone) {
        for (std::function<void()>& back : returns) {
            back();
        }
    }
}

void DiffLauncher::release_read() {
    std::function<void()> read = std::move(current_.read);
    current_.read = nullptr; // a moved-from std::function is not guaranteed to be empty
    if (read) {
        read();
    }
}

} // namespace vermilion::ui
