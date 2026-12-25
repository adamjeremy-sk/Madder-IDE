// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The main window's part of the command line: the files named at launch and what was refused.

#include <string>
#include <vector>

#include "ui/editor_page.h"
#include "ui/main_window.h"

namespace vermilion::ui {

void MainWindow::open_command_line(const std::vector<std::string>& paths,
                                   const std::vector<std::string>& messages, bool remember) {
    std::string text;
    for (const std::string& message : messages) {
        if (!text.empty()) {
            text += "; ";
        }
        text += message;
    }
    if (paths.empty()) {
        if (!text.empty()) {
            status_.show_message(text);
        }
        return;
    }
    // The files open one after the other; the opening and the checking show their own
    // lines, so what was refused waits until the queue is empty.
    if (!text.empty()) {
        add_pending_message(text);
    }
    close_blank_on_open_ = true;
    opener_.open_paths(paths, remember);
}

void MainWindow::add_pending_message(const std::string& text) {
    if (!pending_messages_.empty()) {
        pending_messages_ += "; ";
    }
    pending_messages_ += text;
}

// The first file that opens replaces the blank document of the start, if it is still untouched.
void MainWindow::before_file_opens() {
    if (close_blank_on_open_) {
        close_blank_on_open_ = false;
        close_blank_document();
    }
}

// The blank document goes on waiting for a file that is late.
void MainWindow::on_open_queue_idle() {
    if (!opener_.waiting()) {
        close_blank_on_open_ = false;
    }
    end_reopen();
    messages_due_ = true;
    show_pending_messages();
}

// A load ends after the queue and shows its own line ("Opened ..."), so what was refused waits
// until no page is loading; refresh() calls this again after every change of the tabs. The end of
// a load refreshes the window before it shows its line, so the text is shown from the main loop,
// after that line.
void MainWindow::show_pending_messages() {
    if (!messages_due_ || pending_messages_.empty() || messages_timer_.pending()) {
        return;
    }
    for (const DocumentRecord& record : list_.records()) {
        const EditorPage* page = tabs_.editor(record.id); // borrowed
        if (page != nullptr && page->loading()) {
            return;
        }
    }
    messages_timer_.start(0, [this] {
        messages_due_ = false;
        status_.show_message(pending_messages_);
        pending_messages_.clear();
    });
}

} // namespace vermilion::ui
