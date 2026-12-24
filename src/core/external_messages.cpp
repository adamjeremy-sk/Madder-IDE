// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Builds the texts shown when a file changes on disk.

#include "core/external_messages.h"

#include "core/open_messages.h"
#include "core/save_messages.h"

namespace vermilion {

namespace {

// "1 place", "2 places"
std::string places_text(std::size_t places) {
    return std::to_string(places) + (places == 1 ? " place" : " places");
}

} // namespace

std::string reloaded_message(const std::string& title) {
    return "Reloaded " + quoted(title) + " (changed on disk)";
}

std::string reloaded_encoding_message(const std::string& title, const std::string& label) {
    return reloaded_message(title) + "; the encoding is now " + label;
}

std::string deleted_message(const std::string& title) {
    return quoted(title) + " was deleted or moved on disk";
}

std::string banner_text(BannerKind kind, const std::string& title) {
    switch (kind) {
    case BannerKind::Changed:
        return quoted(title) + " changed on disk.";
    case BannerKind::ChangedLarge:
        return quoted(title) + " changed on disk. It is large, so it was not reloaded.";
    case BannerKind::Returned:
        return quoted(title) + " is back on disk after it was deleted or moved.";
    case BannerKind::NotAsSaved:
        return quoted(title) + " was saved, but the file holds something else.";
    case BannerKind::None:
        break;
    }
    return std::string();
}

BannerButtons banner_buttons(BannerKind kind) {
    switch (kind) {
    case BannerKind::Changed:
        return BannerButtons{"Reload", "Keep mine", "Show diff", "Merge", ""};
    case BannerKind::Returned:
        return BannerButtons{"Reload", "Keep mine", "Show diff", "", ""};
    case BannerKind::ChangedLarge:
        return BannerButtons{"Reload", "Ignore", "", "", ""};
    case BannerKind::NotAsSaved:
        return BannerButtons{"Reload", "", "Show diff", "", "Save Again"};
    case BannerKind::None:
        break;
    }
    return BannerButtons{};
}

std::string merged_message(const std::string& title, std::size_t taken, std::size_t places) {
    if (taken == 0 && places == 0) {
        return quoted(title) + " already holds every change made on disk.";
    }
    std::string line = "Merged " + quoted(title) + ": ";
    if (taken == 0) {
        line += "nothing";
    } else {
        line += std::to_string(taken) + (taken == 1 ? " change" : " changes");
    }
    line += " taken from disk";
    if (places > 0) {
        line += "; your lines kept in " + places_text(places);
    }
    return line + ".";
}

std::string undecided_text(const std::string& title, std::size_t places, bool some_decided) {
    if (some_decided) {
        return quoted(title) + " was merged. " +
               (places == 1 ? "One place is" : places_text(places) + " are") + " still undecided.";
    }
    return quoted(title) + " was merged. In " + places_text(places) +
           " you and the file changed the same lines.";
}

OpenQuestion undecided_question(const std::string& title, std::size_t places) {
    OpenQuestion question;
    question.message = "Save " + quoted(title) + " with " + places_text(places) + " undecided?";
    question.detail = places == 1 ? "Your lines will replace the file's in this place. The file's "
                                    "version will be gone."
                                  : "Your lines will replace the file's in these places. The "
                                    "file's version will be gone.";
    return question;
}

std::string undecided_line(std::size_t places) {
    return places_text(places) + (places == 1 ? " of a merge is" : " of a merge are") +
           " undecided: a save writes your lines there.";
}

std::string merged_endings_note(LineEnding disk, LineEnding own) {
    return std::string(" The file has ") + line_ending_label(disk) +
           " line endings now; a save writes " + line_ending_label(own) + ".";
}

std::string merge_failed_message(const std::string& title, const std::string& reason) {
    return "Could not merge " + quoted(title) + ". " + reason;
}

std::string quit_changed_line() {
    return "This file also changed on disk.";
}

OpenQuestion close_question_for(const std::string& title, CloseCase kind, std::size_t undecided) {
    OpenQuestion question = close_question(title);
    switch (kind) {
    case CloseCase::Edited:
        break;
    case CloseCase::EditedFileChanged:
        question.detail += "\n" + quit_changed_line();
        break;
    case CloseCase::FileGone:
        question.message = "Save " + quoted(title) + " before closing?";
        question.detail = "The file was deleted or moved on disk. If you don't save, its text "
                          "will be lost.";
        break;
    }
    if (undecided > 0 && kind != CloseCase::FileGone) {
        question.detail += "\n" + undecided_line(undecided);
    }
    return question;
}

ReloadQuestion reload_question(const std::string& title, ReloadAsk kind, std::uint64_t disk_size) {
    ReloadQuestion question;
    switch (kind) {
    case ReloadAsk::DiscardChanges:
        question.message = "Discard your changes and reload from disk?";
        question.detail = "Your unsaved changes to " + quoted(title) + " will be lost.";
        question.go = "Discard and Reload";
        break;
    case ReloadAsk::LargeFile:
        question.message = "Reload " + quoted(title) + " from disk?";
        question.detail = "It is large (" + size_in_megabytes(disk_size) +
                          "), so this may take a "
                          "moment.";
        question.go = "Reload";
        break;
    case ReloadAsk::Nothing:
        break;
    }
    return question;
}

std::string dont_ask_again_label() {
    return "Do not ask again";
}

std::string size_in_megabytes(std::uint64_t bytes) {
    const std::uint64_t tenths = (bytes * 10 + 524288) / 1048576;
    return std::to_string(tenths / 10) + "." + std::to_string(tenths % 10) + " MB";
}

std::string reload_busy_message(const std::string& title) {
    return quoted(title) + " is busy. Try Reload from Disk again in a moment.";
}

std::string reload_missing_message(const std::string& title) {
    return quoted(title) + " is not on disk, so it was not reloaded.";
}

std::string reload_failed_message(const std::string& title) {
    return "Could not reload " + quoted(title) + ".";
}

std::string settings_save_failed_message(const std::string& error) {
    return "Could not save the settings: " + error;
}

std::string not_read_back_message(const std::string& title) {
    return quoted(title) + " was saved, but the file could not be read back.";
}

std::string reloaded_by_hand_message(const std::string& title) {
    return "Reloaded " + quoted(title) + " from disk";
}

std::string reloaded_by_hand_encoding_message(const std::string& title, const std::string& label) {
    return reloaded_by_hand_message(title) + "; the encoding is now " + label;
}

} // namespace vermilion
