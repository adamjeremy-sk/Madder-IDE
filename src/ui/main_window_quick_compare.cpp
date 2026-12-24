// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// MainWindow's quick compares (LB-41): Rearview Diff with the marked last tab, and Compare with
// Clipboard.

#include <gdk/gdk.h>
#include <gtk/gtk.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "core/diff_disk.h"
#include "core/quick_compare.h"
#include "core/translate.h"
#include "ui/compare_target.h"
#include "ui/editor_page.h"
#include "ui/gtkx/signal.h"
#include "ui/gtkx/string.h"
#include "ui/main_window.h"
#include "ui/text_passage.h"

namespace vermilion::ui {

namespace {

// What a comparison with the clipboard keeps between its reads.
struct ClipboardText {
    std::optional<std::string> text; // nothing while there is none
};

// One read of the clipboard on its way.
struct ClipboardRead {
    std::shared_ptr<ClipboardText> into;
    std::function<void()> ready;
};

// The read has ended: null, with an error that says why, when the clipboard gives no text.
void on_clipboard_text(GObject* source, GAsyncResult* result, gpointer data) {
    std::unique_ptr<ClipboardRead> read(static_cast<ClipboardRead*>(data));
    g_autoptr(GError) error = nullptr;
    char* text = gdk_clipboard_read_text_finish(GDK_CLIPBOARD(source), result, &error);
    if (text == nullptr) {
        read->into->text.reset();
    } else {
        read->into->text = gtkx::take_string(text);
    }
    read->ready();
}

// Whether the clipboard offers text, as Paste asks it.
bool has_text(GdkClipboard* clipboard) {
    GdkContentFormats* formats = gdk_clipboard_get_formats(clipboard); // borrowed
    return gdk_content_formats_contain_gtype(formats, G_TYPE_STRING) != FALSE;
}

} // namespace

void MainWindow::start_quick_compare() {
    clipboard_ = gtk_widget_get_clipboard(GTK_WIDGET(window_)); // borrowed; the display owns it
    clipboard_changed_ = gtkx::connect<void(GdkClipboard*)>(
        clipboard_, "changed", [this](GdkClipboard*) { update_quick_compare(); });
}

// The active document goes to the front of the order; the one behind it carries the mark. A
// comparison needs both texts whole, so a document that loads waits.
void MainWindow::update_quick_compare() {
    tab_history_.follow(list_);
    const std::optional<DocumentId> last = tab_history_.last();
    tabs_.set_last_tab(last);
    const EditorPage* page = tabs_.active_editor(); // borrowed
    const EditorPage* other = last ? tabs_.editor(*last) : nullptr;
    const bool ready = page != nullptr && !page->busy();
    set_enabled("rearview-diff", ready && other != nullptr && !other->busy());
    set_enabled("compare-with-clipboard", ready && clipboard_ != nullptr && has_text(clipboard_));
}

// The request keeps both documents' ids: Refresh compares the same two again, whichever tab is in
// front by then, or says that one was closed.
void MainWindow::rearview_diff() {
    const std::optional<DocumentId> active = list_.active();
    const std::optional<DocumentId> last = tab_history_.last();
    if (!active || !last || tabs_.editor(*active) == nullptr || tabs_.editor(*last) == nullptr) {
        return;
    }
    DiffLauncher::Request request;
    request.parent = window_;
    request.left_label = last_tab_label(list_.find(*last)->title);
    request.right_label = editor_label(list_.find(*active)->title);
    auto target = std::make_shared<CompareTarget>(tabs_, *active, nullptr,
                                                  [this](DocumentId at) { places_changed(at); });
    target->join(request, std::string(), *last);
    request.take = [this, id = *active, other = *last, target]() -> std::optional<DiffRequest> {
        const DocumentRecord* right = list_.find(id);
        const DocumentRecord* left = list_.find(other);
        EditorPage* page = tabs_.editor(id);
        EditorPage* last_page = tabs_.editor(other);
        if (left == nullptr || right == nullptr || page == nullptr || last_page == nullptr) {
            return std::nullopt;
        }
        DiffRequest sides =
            last_tab_request(*left, last_page->text(), *right, page->text(), long_line_limit_);
        target->taken(sides, false);
        return sides;
    };
    diff_.compare(std::move(request));
}

// The clipboard is read before every comparison of the request, off the main loop's back: the
// program that owns it may answer late or never. The passage follows the edits made in it, so
// Refresh compares the same lines although the selection has gone.
void MainWindow::compare_with_clipboard() {
    const std::optional<DocumentId> active = list_.active();
    EditorPage* editor = tabs_.active_editor(); // borrowed
    if (!active || editor == nullptr || clipboard_ == nullptr) {
        return;
    }
    auto passage = std::make_shared<TextPassage>(GTK_TEXT_BUFFER(editor->buffer()));
    auto held = std::make_shared<ClipboardText>();
    const std::string& title = list_.find(*active)->title;
    DiffLauncher::Request request;
    request.parent = window_;
    request.left_label = std::string(tr(kClipboardLabel));
    request.right_label = passage->selection() ? selection_label(title) : editor_label(title);
    request.prepare = [clipboard = clipboard_, held](std::function<void()> ready) {
        auto read = std::make_unique<ClipboardRead>(ClipboardRead{held, std::move(ready)});
        gdk_clipboard_read_text_async(clipboard, nullptr, &on_clipboard_text, read.release());
    };
    auto target = std::make_shared<CompareTarget>(tabs_, *active, passage,
                                                  [this](DocumentId at) { places_changed(at); });
    target->join(request, std::string(), std::nullopt);
    request.take = [this, id = *active, passage, held, target]() -> std::optional<DiffRequest> {
        const DocumentRecord* record = list_.find(id);
        if (record == nullptr || !held->text) {
            return std::nullopt;
        }
        DiffRequest sides = clipboard_request(*held->text, *record, passage->text(),
                                              passage->selection(), long_line_limit_);
        target->taken(sides, false);
        return sides;
    };
    request.gone = [held] {
        return std::string(tr(held->text ? kDiffGoneMessage : kNoClipboardTextMessage));
    };
    diff_.compare(std::move(request));
}

} // namespace vermilion::ui
