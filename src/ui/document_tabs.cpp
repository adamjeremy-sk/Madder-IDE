// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Adds the editor pages, finds them and keeps their labels; DocumentTabs' load and save events
// are in document_tabs_events.cpp, selecting and closing in document_tabs_select.cpp.

#include "ui/document_tabs.h"

#include <string>
#include <utility>

#include "core/log.h"
#include "core/recovery_store.h"
#include "core/translate.h"
#include "ui/document_tabs_page.h"
#include "ui/gtkx/string.h"

namespace vermilion::ui {

// Floating box and notebook from _new; adopt_floating sinks them, so this object keeps them alive
// until its own connections and pages are gone (members are destroyed in reverse order).
DocumentTabs::DocumentTabs(DocumentList& list, Callbacks callbacks)
    : list_(list), callbacks_(std::move(callbacks)),
      box_(gtkx::ObjectPtr<GtkWidget>::adopt_floating(gtk_box_new(GTK_ORIENTATION_VERTICAL, 0))),
      notebook_(gtkx::ObjectPtr<GtkWidget>::adopt_floating(gtk_notebook_new())) {
    gtk_notebook_set_scrollable(notebook(), TRUE);
    gtk_widget_set_vexpand(notebook_.get(), TRUE);
    gtk_box_append(GTK_BOX(box_.get()), notebook_.get());
    page_changed_ = gtkx::connect<void(GObject*, GParamSpec*)>(
        notebook_.get(), "notify::page", [this](GObject*, GParamSpec*) { on_page_changed(); });
    reordered_ = gtkx::connect<void(GtkNotebook*, GtkWidget*, guint)>(
        notebook_.get(), "page-reordered", [this](GtkNotebook*, GtkWidget* child, guint index) {
            Page* page = find_page_by_widget(child);
            if (page != nullptr) {
                list_.move(page->id, index);
            }
        });
    // Capture phase on the box runs before the notebook's own press handling.
    // gtk_widget_add_controller takes the full reference that _new returned (transfer full).
    GtkGesture* press = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(press), GDK_BUTTON_PRIMARY);
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(press), GTK_PHASE_CAPTURE);
    gtk_widget_add_controller(box_.get(), GTK_EVENT_CONTROLLER(press));
    pressed_ = gtkx::connect<void(GtkGestureClick*, int, double, double)>(
        press, "pressed", [this](GtkGestureClick*, int, double x, double y) { on_press(x, y); });
}

DocumentTabs::~DocumentTabs() {
    if (idle_id_ != 0) {
        g_source_remove(idle_id_);
    }
}

void DocumentTabs::add_untitled() {
    create_page(list_.add_untitled());
    callbacks_.changed();
}

// The list makes a new document active and puts it last: for one that opens behind, both are undone
// before its page is made.
std::optional<DocumentId> DocumentTabs::add_file(const std::string& path, const std::string& title,
                                                 const ScanResult& scan,
                                                 std::optional<std::size_t> behind) {
    const DocumentRecord* open = list_.find_by_path(path);
    if (open != nullptr) {
        select(open->id);
        return std::nullopt;
    }
    const std::optional<DocumentId> active = list_.active();
    DocumentId id = list_.add_file(path, title, scan.format, scan.mixed_line_endings);
    if (scan.binary) {
        list_.set_read_only(id, true);
    }
    if (!active) {
        behind.reset();
    }
    if (behind) {
        list_.move(id, *behind);
        list_.set_active(*active);
    }
    Page& page = create_page(id, behind);
    page.first_load = true;
    page.editor.load(path, scan.format.encoding, scan);
    callbacks_.changed();
    return id;
}

// The text goes in with one insert, which is timed in the log: the cost on a big document is what
// the last step of M2.2c measures.
DocumentId DocumentTabs::add_recovered(Recovered recovered) {
    static_assert(kRecoveryMaxFileBytes < (std::uint64_t{1} << 31),
                  "the buffer takes the text in one call, with an int length");
    bool as_file = recovered.path && list_.find_by_path(*recovered.path) == nullptr;
    DocumentId id = 0;
    if (as_file) {
        std::string title = gtkx::take_string(g_filename_display_basename(recovered.path->c_str()));
        id = list_.add_file(*recovered.path, title, recovered.format, recovered.mixed_line_endings);
    } else {
        id = list_.add_untitled();
        list_.set_format(id, recovered.format, recovered.mixed_line_endings);
    }
    Page& page = create_page(id);
    gint64 started = g_get_monotonic_time();
    page.editor.restore_text(recovered.text);
    gint64 elapsed_ms = (g_get_monotonic_time() - started) / 1000;
    logging::debug("recovery: " + std::to_string(page.editor.char_count()) +
                   " characters inserted in " + std::to_string(elapsed_ms) + " ms");
    if (as_file) {
        page.editor.guess_language(*recovered.path);
        if (recovered.file_mtime_us) {
            page.editor.expect_file_time(*recovered.path, *recovered.file_mtime_us);
        }
    }
    callbacks_.changed();
    return id;
}

// The corner is drawn by the stylesheet on the notebook's own tab widget, the label's parent.
void DocumentTabs::set_last_tab(std::optional<DocumentId> id) {
    if (id == last_tab_) {
        return;
    }
    const std::optional<DocumentId> before = last_tab_;
    last_tab_ = id;
    for (const std::optional<DocumentId>& changed : {before, id}) {
        Page* page = changed ? find_page(*changed) : nullptr;
        if (page != nullptr) {
            refresh_label(*page);
        }
    }
}

std::optional<CursorStatus> DocumentTabs::active_status() const {
    std::optional<DocumentId> active = list_.active();
    Page* page = active ? find_page(*active) : nullptr;
    const DocumentRecord* record = active ? list_.find(*active) : nullptr;
    if (page == nullptr || record == nullptr) {
        return std::nullopt;
    }
    CursorStatus status = page->editor.status();
    status.encoding = encoding_label(record->format);
    status.line_ending =
        record->mixed_line_endings ? tr("Mixed") : line_ending_label(record->format.line_ending);
    return status;
}

void DocumentTabs::refresh_tab(DocumentId id) {
    Page* page = find_page(id);
    if (page != nullptr) {
        refresh_label(*page);
    }
}

EditorPage* DocumentTabs::editor(DocumentId id) const {
    Page* page = find_page(id);
    return page != nullptr ? &page->editor : nullptr;
}

EditorPage* DocumentTabs::active_editor() const {
    std::optional<DocumentId> active = list_.active();
    Page* page = active ? find_page(*active) : nullptr;
    return page != nullptr ? &page->editor : nullptr;
}

GtkNotebook* DocumentTabs::notebook() const {
    return GTK_NOTEBOOK(notebook_.get());
}

DocumentTabs::Page* DocumentTabs::find_page(DocumentId id) const {
    for (const std::unique_ptr<Page>& page : pages_) {
        if (page->id == id) {
            return page.get();
        }
    }
    return nullptr;
}

DocumentTabs::Page* DocumentTabs::find_page_by_widget(GtkWidget* widget) const {
    for (const std::unique_ptr<Page>& page : pages_) {
        if (page->editor.widget() == widget) {
            return page.get();
        }
    }
    return nullptr;
}

// Builds the editor for a record DocumentList has just added, and its tab.
DocumentTabs::Page& DocumentTabs::create_page(DocumentId id, std::optional<std::size_t> behind) {
    auto page = std::make_unique<Page>(
        id,
        EditorPage::Callbacks{
            [this, id] { request_close(id); }, [this](int step) { select_relative(step, false); },
            [this, id](bool modified) { on_modified(id, modified); },
            [this, id] { notify_if_active(id); },
            [this, id](int percent) { on_load_progress(id, percent); },
            [this, id](DocumentLoader::Outcome outcome, const std::string& error) {
                on_loaded(id, outcome, error);
            },
            [this, id](int percent) { on_save_progress(id, percent); },
            [this, id](DocumentSaver::Outcome outcome, const std::string& error) {
                on_saved(id, outcome, error);
            },
            [this, id] { on_edited(id); }, [this, id] { on_read_back_late(id); },
            [this, id] {
                if (callbacks_.undone_after_merge) {
                    callbacks_.undone_after_merge(id);
                }
            }});
    Page& added = *page;
    added.editor.apply_look(look_);
    attach_spelling(added);
    refresh_label(added);
    // In the list before it is appended: appending the first page announces it as current.
    pages_.push_back(std::move(page));
    GtkWidget* widget = added.editor.widget();
    if (behind) {
        // The current page gets another number, which the notebook announces like a new page.
        changing_ = true;
        gtk_notebook_insert_page(notebook(), widget, added.editor.tab(), static_cast<int>(*behind));
        changing_ = false;
        gtk_notebook_set_tab_reorderable(notebook(), widget, TRUE);
        return added;
    }
    int index = gtk_notebook_append_page(notebook(), widget, added.editor.tab());
    gtk_notebook_set_tab_reorderable(notebook(), widget, TRUE);
    gtk_notebook_set_current_page(notebook(), index);
    return added;
}

// The tooltip is the file's path for display (on disk it may not be UTF-8), or the title.
void DocumentTabs::refresh_label(Page& page) {
    const DocumentRecord* record = list_.find(page.id);
    if (record == nullptr) {
        return;
    }
    std::string tooltip = record->path.empty()
                              ? record->title
                              : gtkx::take_string(g_filename_display_name(record->path.c_str()));
    const bool last = last_tab_ == page.id;
    if (last) {
        tooltip += std::string("\n") + tr("Last tab: Rearview Diff compares with this one");
    }
    page.editor.set_label(record->title, tooltip, record->needs_save());
    GtkWidget* tab = gtk_widget_get_parent(page.editor.tab()); // borrowed; null before the append
    if (tab == nullptr) {
        return;
    }
    if (last) {
        gtk_widget_add_css_class(tab, "vm-last-tab");
    } else {
        gtk_widget_remove_css_class(tab, "vm-last-tab");
    }
}

} // namespace vermilion::ui
