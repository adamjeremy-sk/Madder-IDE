// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The diff view's folds: opened in both panes at once, all shown or all folded, and the listener.

#include <utility>

#include "ui/diff_view.h"

namespace vermilion::ui {

std::size_t DiffView::fold_count() const {
    return filling() ? 0 : left_.fold_count();
}

bool DiffView::folds_shown() const {
    return left_.folds_shown();
}

void DiffView::open_fold(std::size_t index) {
    if (index >= fold_count() || left_.fold_open(index)) {
        return;
    }
    left_.open_fold(index);
    right_.open_fold(index);
    folds_changed();
}

void DiffView::show_all_folds(bool all) {
    if (fold_count() == 0) {
        return;
    }
    left_.show_all_folds(all);
    right_.show_all_folds(all);
    folds_changed();
}

void DiffView::set_folds_listener(std::function<void()> changed) {
    folds_listener_ = std::move(changed);
}

void DiffView::folds_changed() {
    if (folds_listener_) {
        folds_listener_();
    }
}

} // namespace vermilion::ui
