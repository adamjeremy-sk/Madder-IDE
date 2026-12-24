// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Runs the diff window's comparisons: the window, the worker, Refresh, the reads and the returns.

#include "ui/diff_launcher.h"

#include <glib.h>
#include <utility>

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
    prepared_.reset();
    scope_.reset();
    if (window_ != nullptr) {
        GtkWindow* window = window_->window();
        window_destroy_.disconnect();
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
    window_->present();
    start();
}

void DiffLauncher::apply_look(const EditorLook& look) {
    look_ = look;
    if (window_ != nullptr) {
        window_->view().apply_look(look);
    }
}

void DiffLauncher::open_window(GtkWindow* parent) {
    DiffWindow::Host host;
    host.refresh = [this] { start(); };
    window_ = std::make_unique<DiffWindow>(app_, parent, std::move(host));
    parent_ = parent;
    if (look_) {
        window_->view().apply_look(*look_);
    }
    window_destroy_ = gtkx::connect<void(GtkWidget*)>(GTK_WIDGET(window_->window()), "destroy",
                                                      [this](GtkWidget*) { on_destroyed(); });
}

void DiffLauncher::start() {
    // The old scope goes, so the comparison in progress never delivers.
    scope_ = std::make_unique<BackgroundScope>();
    prepared_.reset();
    if (!current_.prepare) {
        take_sides();
        return;
    }
    prepared_ = std::make_shared<bool>(true);
    busy_ = true;
    window_->view().show_message(std::string(kDiffComparingMessage));
    current_.prepare([this, wanted = std::weak_ptr<bool>(prepared_)] {
        if (!wanted.expired()) {
            prepared_.reset(); // a second call does nothing
            take_sides();
        }
    });
}

void DiffLauncher::take_sides() {
    std::optional<DiffRequest> sides;
    if (current_.take) {
        sides = current_.take();
    }
    DiffView& view = window_->view();
    if (!sides) {
        busy_ = false;
        view.show_message(current_.gone ? current_.gone() : std::string(kDiffGoneMessage));
        release_read();
        return;
    }
    const std::string time = clock_();
    view.set_titles(diff_title(current_.left_label, time), diff_title(current_.right_label, time));
    view.show_message(std::string(kDiffComparingMessage));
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
    auto shared = std::make_shared<DiffSnapshot>(std::move(snapshot));
    scope_->run<DiffReport>(
        [shared](const CancelCheck& cancelled) { return compare_sides(*shared, cancelled); },
        [this](DiffReport report) { on_report(std::move(report)); }, BackgroundPriority::Normal);
}

void DiffLauncher::on_report(DiffReport report) {
    window_->view().show(report, [this] { busy_ = false; });
}

void DiffLauncher::on_destroyed() {
    // GTK has already cleared the window's transient parent here, so the launcher's own parent_
    // is asked.
    const bool parent_gone =
        parent_ != nullptr && gtk_widget_in_destruction(GTK_WIDGET(parent_)) != FALSE;
    std::function<void()> read = std::move(current_.read);
    std::vector<std::function<void()>> returns = std::move(returns_);
    returns_.clear();
    current_ = Request{};
    prepared_.reset();
    scope_.reset();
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
