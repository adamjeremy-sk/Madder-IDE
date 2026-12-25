// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The parts of DocumentTabs that select and close tabs: the next and previous tab, the close
// button, the active page and the closes that wait for the main loop.

#include "ui/document_tabs.h"

#include <algorithm>

#include "ui/document_tabs_page.h"

namespace vermilion::ui {

void DocumentTabs::close(DocumentId id) {
    auto it = std::find_if(pages_.begin(), pages_.end(),
                           [id](const std::unique_ptr<Page>& page) { return page->id == id; });
    if (it == pages_.end()) {
        return;
    }
    if (observer_ != nullptr) {
        observer_->document_closing(id);
    }
    int index = gtk_notebook_page_num(notebook(), (*it)->editor.widget());
    std::optional<DocumentId> restore;
    if (close_press_ && close_press_->closing == id) {
        restore = close_press_->active_before;
    }
    close_press_.reset();
    reloads_.erase(id);
    reopens_.erase(id);
    // The page's load, connections and label go first, then the notebook page itself.
    pages_.erase(it);
    list_.close(id);
    if (restore) {
        // A background tab was closed: its document stays active (false if it is gone).
        list_.set_active(*restore);
    }
    if (index >= 0) {
        // GTK picks a new current page on removal; DocumentList's neighbour rule decides instead.
        changing_ = true;
        gtk_notebook_remove_page(notebook(), index);
        changing_ = false;
    }
    select_active();
    callbacks_.changed();
}

void DocumentTabs::select_next() {
    select_relative(1, true);
}

void DocumentTabs::select_previous() {
    select_relative(-1, true);
}

void DocumentTabs::select(DocumentId id) {
    if (list_.set_active(id)) {
        select_active();
        callbacks_.changed();
    }
}

void DocumentTabs::on_press(double x, double y) {
    close_press_.reset();
    std::optional<DocumentId> active = list_.active();
    GtkWidget* target = gtk_widget_pick(box_.get(), x, y, GTK_PICK_DEFAULT); // borrowed
    for (const std::unique_ptr<Page>& page : pages_) {
        if (page->editor.contains_close_button(target)) {
            if (active && *active != page->id) {
                close_press_ = ClosePress{page->id, *active};
            }
            return;
        }
    }
}

void DocumentTabs::notify_if_active(DocumentId id) {
    if (list_.active() == id) {
        callbacks_.changed();
    }
}

void DocumentTabs::on_page_changed() {
    if (changing_) {
        return;
    }
    int index = gtk_notebook_get_current_page(notebook());
    Page* page =
        index >= 0 ? find_page_by_widget(gtk_notebook_get_nth_page(notebook(), index)) : nullptr;
    if (page == nullptr) {
        return;
    }
    list_.set_active(page->id);
    gtk_widget_grab_focus(page->editor.view());
    callbacks_.changed();
}

void DocumentTabs::select_active() {
    std::optional<DocumentId> active = list_.active();
    Page* page = active ? find_page(*active) : nullptr;
    if (page == nullptr) {
        return;
    }
    int index = gtk_notebook_page_num(notebook(), page->editor.widget());
    if (index >= 0) {
        gtk_notebook_set_current_page(notebook(), index);
    }
    gtk_widget_grab_focus(page->editor.view());
}

void DocumentTabs::select_relative(int step, bool wrap) {
    int count = gtk_notebook_get_n_pages(notebook());
    int index = gtk_notebook_get_current_page(notebook());
    if (count == 0 || index < 0) {
        return;
    }
    int next = index + step;
    if (wrap) {
        next = (next % count + count) % count;
    } else if (next < 0 || next >= count) {
        return;
    }
    gtk_notebook_set_current_page(notebook(), next);
}

void DocumentTabs::request_close(DocumentId id) {
    // Closing inside the click would destroy the tab label while its own event is delivered.
    if (std::find(pending_closes_.begin(), pending_closes_.end(), id) == pending_closes_.end()) {
        pending_closes_.push_back(id);
    }
    if (idle_id_ == 0) {
        idle_id_ = g_idle_add_once(&DocumentTabs::run_pending_closes, this);
    }
}

void DocumentTabs::run_pending_closes(gpointer data) {
    auto* self = static_cast<DocumentTabs*>(data);
    self->idle_id_ = 0;
    std::vector<DocumentId> ids;
    ids.swap(self->pending_closes_);
    for (DocumentId id : ids) {
        self->callbacks_.close_requested(id);
    }
}

} // namespace vermilion::ui
