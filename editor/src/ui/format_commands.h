// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The status bar's Encoding and Line Ending menus: reopen in an encoding, or change the format.

#pragma once

#include <gtk/gtk.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "core/document_list.h"
#include "core/settings_keys.h"
#include "ui/document_tabs.h"

namespace vermilion::ui {

class FormatCommands {
public:
    struct Callbacks {
        std::function<void()> changed;                   // the format of a document changed
        std::function<void(const std::string&)> message; // a line for the status bar
        // Saves a document (File > Save); done gets true once it is saved.
        std::function<void(DocumentId, std::function<void(bool)>)> save;
    };

    // parent, list and tabs are borrowed and must outlive this object.
    FormatCommands(GtkWindow* parent, DocumentList& list, DocumentTabs& tabs, Callbacks callbacks);

    FormatCommands(const FormatCommands&) = delete;
    FormatCommands& operator=(const FormatCommands&) = delete;

    // Encoding > Reopen as: reloads the file in that encoding. A file over the large-file limit
    // asks first, as opening it does (large_file_question in core/open_messages.h): Reopen Anyway
    // or Cancel (F12). Then a document with unsaved changes asks: Save and Reopen, Discard Changes
    // and Reopen, or Cancel. Ids as in core/text_format.h.
    void reopen_as(DocumentId id, const std::string& encoding_id);

    // The size, in megabytes of 1,048,576 bytes, above which Reopen as asks first
    // (over_large_file_limit in core/text_scan.h); until the first call it is
    // settings::kLargeFileLimitDefault. The settings give it (ui/appearance_host.h).
    void set_large_file_limit(std::uint64_t limit_mb) { large_file_limit_ = limit_mb; }

    // How a question is put: its message, its detail, its buttons (the last is Cancel) and what to
    // do with the index of the chosen button. Without one, a dialog over the parent asks (ask in
    // ui/close_dialog.h).
    using Asker = std::function<void(const std::string&, const std::string&,
                                     const std::vector<std::string>&, std::function<void(int)>)>;

    // For the tests: every question goes to `asker` instead of a dialog.
    void set_asker(Asker asker) { asker_ = std::move(asker); }

    // Encoding > Save as: the next save writes that encoding (and byte-order mark).
    void save_with_encoding(DocumentId id, const std::string& encoding_id);

    // Line Ending menu: the next save writes that line ending on every line.
    void set_line_ending(DocumentId id, const std::string& line_ending_id);

private:
    void reopen_checked(DocumentId id, const TextFormat& chosen);
    void put_question(const std::string& message, const std::string& detail,
                      const std::vector<std::string>& buttons, std::function<void(int)> on_answer);

    GtkWindow* parent_; // borrowed
    DocumentList& list_;
    DocumentTabs& tabs_;
    Callbacks callbacks_;
    std::uint64_t large_file_limit_ = static_cast<std::uint64_t>(settings::kLargeFileLimitDefault);
    Asker asker_; // set_asker(); empty: a dialog
};

} // namespace vermilion::ui
