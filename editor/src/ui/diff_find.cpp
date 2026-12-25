// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Find in the diff window: which pane it searches, the folds shown for it, and its Find window.

#include "ui/diff_find.h"

#include <utility>

namespace vermilion::ui {

DiffFind::DiffFind(GtkWindow* window, DiffView& view, std::unique_ptr<DebounceTimer> timer)
    : window_(window), view_(view), searched_(GTK_TEXT_VIEW(view.right().view())),
      controller_(std::move(timer)) {
    focus_signal_ = gtkx::connect<void(GObject*, GParamSpec*)>(
        window_, "notify::focus-widget", [this](GObject*, GParamSpec*) { focus_moved(); });
    left_buffer_signal_ = gtkx::connect<void(GObject*, GParamSpec*)>(
        view_.left().view(), "notify::buffer", [this](GObject*, GParamSpec*) { buffer_changed(); });
    right_buffer_signal_ = gtkx::connect<void(GObject*, GParamSpec*)>(
        view_.right().view(), "notify::buffer",
        [this](GObject*, GParamSpec*) { buffer_changed(); });
    focus_moved();
}

DiffFind::~DiffFind() {
    if (find_ != nullptr) {
        GtkWindow* window = find_->window();
        find_destroy_.disconnect();
        find_.reset();
        gtk_window_destroy(window);
    }
}

void DiffFind::open() {
    show_all();
    restart();
    if (find_ == nullptr) {
        FindWindow::Host host;
        host.active_view = [this] { return searched_; };
        host.closed = [this] { closed(); };
        find_ = std::make_unique<FindWindow>(window_, controller_, std::move(host));
        find_destroy_ = gtkx::connect<void(GtkWidget*)>(GTK_WIDGET(find_->window()), "destroy",
                                                        [this](GtkWidget*) { find_.reset(); });
    }
    find_->open(selected_find_text(gtk_text_view_get_buffer(searched_)));
}

bool DiffFind::is_open() const {
    return find_ != nullptr && find_->is_open();
}

void DiffFind::folds_changed() {
    if (showing_) {
        return;
    }
    const std::size_t count = view_.fold_count();
    const bool arrived = folds_ == 0 && count != 0;
    folds_ = count;
    if (!is_open()) {
        return;
    }
    if (arrived) {
        show_all();
    }
    restart();
}

void DiffFind::focus_moved() {
    GtkWidget* focus = gtk_window_get_focus(window_);
    if (focus != view_.left().view() && focus != view_.right().view()) {
        return;
    }
    searched_ = GTK_TEXT_VIEW(focus);
    if (is_open()) {
        follow();
    }
}

void DiffFind::buffer_changed() {
    if (is_open()) {
        follow();
    }
}

void DiffFind::follow() {
    // The pane views only ever show GtkSourceBuffers: an empty one while they fill, then the
    // filled one, so the cast is safe.
    controller_.set_buffer(GTK_SOURCE_BUFFER(gtk_text_view_get_buffer(searched_)));
}

void DiffFind::restart() {
    // The search library does not notice text being hidden or shown, and a new session counts the
    // text in view (amendment A8).
    controller_.set_buffer(nullptr);
    follow();
}

void DiffFind::show_all() {
    if (view_.fold_count() == 0 || view_.folds_shown()) {
        return;
    }
    showing_ = true;
    view_.show_all_folds(true);
    showing_ = false;
}

void DiffFind::closed() {
    controller_.set_buffer(nullptr);
    gtk_window_present(window_);
    gtk_widget_grab_focus(GTK_WIDGET(searched_));
}

} // namespace vermilion::ui
