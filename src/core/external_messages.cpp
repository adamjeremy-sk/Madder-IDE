// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Builds the texts shown when a file changes on disk.

#include "core/external_messages.h"

#include "core/open_messages.h"
#include "core/save_messages.h"
#include "core/translate.h"

namespace vermilion {

namespace {

// A text for a number of places, which the title may be in too.
std::string counted(const char* text, const std::string& title, std::size_t count) {
    return fill(text, {{"title", title}, {"count", std::to_string(count)}});
}

} // namespace

std::string reloaded_message(const std::string& title) {
    return fill(tr("Reloaded “{title}” (changed on disk)"), {{"title", title}});
}

std::string reloaded_encoding_message(const std::string& title, const std::string& label) {
    return fill(tr("Reloaded “{title}” (changed on disk); the encoding is now {encoding}"),
                {{"title", title}, {"encoding", label}});
}

std::string deleted_message(const std::string& title) {
    return fill(tr("“{title}” was deleted or moved on disk"), {{"title", title}});
}

std::string banner_text(BannerKind kind, const std::string& title) {
    const char* text = "";
    switch (kind) {
    case BannerKind::Changed:
        text = tr("“{title}” changed on disk.");
        break;
    case BannerKind::ChangedLarge:
        text = tr("“{title}” changed on disk. It is large, so it was not reloaded.");
        break;
    case BannerKind::Returned:
        text = tr("“{title}” is back on disk after it was deleted or moved.");
        break;
    case BannerKind::NotAsSaved:
        text = tr("“{title}” was saved, but the file holds something else.");
        break;
    case BannerKind::None:
        break;
    }
    return fill(text, {{"title", title}});
}

BannerButtons banner_buttons(BannerKind kind) {
    switch (kind) {
    case BannerKind::Changed:
        return BannerButtons{tr("Reload"), tr("Keep mine"), tr("Show diff"), tr("Merge"), ""};
    case BannerKind::Returned:
        return BannerButtons{tr("Reload"), tr("Keep mine"), tr("Show diff"), "", ""};
    case BannerKind::ChangedLarge:
        return BannerButtons{tr("Reload"), tr("Ignore"), "", "", ""};
    case BannerKind::NotAsSaved:
        return BannerButtons{tr("Reload"), "", tr("Show diff"), "", tr("Save Again")};
    case BannerKind::None:
        break;
    }
    return BannerButtons{};
}

std::string merged_message(const std::string& title, std::size_t taken, std::size_t places) {
    if (taken == 0 && places == 0) {
        return fill(tr("“{title}” already holds every change made on disk."), {{"title", title}});
    }
    const std::string merged =
        taken == 0 ? fill(tr("Merged “{title}”: nothing taken from disk"), {{"title", title}})
                   : counted(tr_count("Merged “{title}”: {count} change taken from disk",
                                      "Merged “{title}”: {count} changes taken from disk", taken),
                             title, taken);
    if (places == 0) {
        return merged + ".";
    }
    const std::string kept = counted(
        tr_count("your lines kept in {count} place", "your lines kept in {count} places", places),
        title, places);
    // Translators: "Merged “main.c”: 3 changes taken from disk; your lines kept in 2 places."
    return fill(tr("{merged}; {kept}."), {{"merged", merged}, {"kept", kept}});
}

std::string undecided_text(const std::string& title, std::size_t places, bool some_decided) {
    if (some_decided) {
        return counted(tr_count("“{title}” was merged. One place is still undecided.",
                                "“{title}” was merged. {count} places are still undecided.",
                                places),
                       title, places);
    }
    return counted(
        tr_count("“{title}” was merged. In {count} place you and the file changed the same lines.",
                 "“{title}” was merged. In {count} places you and the file changed the same lines.",
                 places),
        title, places);
}

OpenQuestion undecided_question(const std::string& title, std::size_t places) {
    OpenQuestion question;
    question.message = counted(tr_count("Save “{title}” with {count} place undecided?",
                                        "Save “{title}” with {count} places undecided?", places),
                               title, places);
    question.detail =
        tr_count("Your lines will replace the file's in this place. The file's version will be "
                 "gone.",
                 "Your lines will replace the file's in these places. The file's version will be "
                 "gone.",
                 places);
    return question;
}

std::string undecided_line(std::size_t places) {
    return counted(
        tr_count("{count} place of a merge is undecided: a save writes your lines there.",
                 "{count} places of a merge are undecided: a save writes your lines there.",
                 places),
        std::string(), places);
}

std::string merged_endings_note(LineEnding disk, LineEnding own) {
    return " " + fill(tr("The file has {disk} line endings now; a save writes {own}."),
                      {{"disk", line_ending_label(disk)}, {"own", line_ending_label(own)}});
}

std::string merge_failed_message(const std::string& title, const std::string& reason) {
    return fill(tr("Could not merge “{title}”. {reason}"), {{"title", title}, {"reason", reason}});
}

std::string quit_changed_line() {
    return tr("This file also changed on disk.");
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
        question.message = fill(tr("Save “{title}” before closing?"), {{"title", title}});
        question.detail = tr("The file was deleted or moved on disk. If you don't save, its text "
                             "will be lost.");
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
        question.message = tr("Discard your changes and reload from disk?");
        question.detail =
            fill(tr("Your unsaved changes to “{title}” will be lost."), {{"title", title}});
        question.go = tr("Discard and Reload");
        break;
    case ReloadAsk::LargeFile:
        question.message = fill(tr("Reload “{title}” from disk?"), {{"title", title}});
        question.detail = fill(tr("It is large ({size}), so this may take a moment."),
                               {{"size", size_in_megabytes(disk_size)}});
        question.go = tr("Reload");
        break;
    case ReloadAsk::Nothing:
        break;
    }
    return question;
}

std::string dont_ask_again_label() {
    return tr("Do not ask again");
}

std::string size_in_megabytes(std::uint64_t bytes) {
    const std::uint64_t tenths = (bytes * 10 + 524288) / 1048576;
    // Translators: the mark between 2 and 5 in "2.5 MB".
    const std::string point = tr_in("decimal separator", ".");
    return fill(tr("{number} MB"),
                {{"number", std::to_string(tenths / 10) + point + std::to_string(tenths % 10)}});
}

std::string reload_busy_message(const std::string& title) {
    return fill(tr("“{title}” is busy. Try Reload from Disk again in a moment."),
                {{"title", title}});
}

std::string reload_missing_message(const std::string& title) {
    return fill(tr("“{title}” is not on disk, so it was not reloaded."), {{"title", title}});
}

std::string reload_failed_message(const std::string& title) {
    return fill(tr("Could not reload “{title}”."), {{"title", title}});
}

std::string settings_save_failed_message(const std::string& error) {
    return fill(tr("Could not save the settings: {reason}"), {{"reason", error}});
}

std::string not_read_back_message(const std::string& title) {
    return fill(tr("“{title}” was saved, but the file could not be read back."),
                {{"title", title}});
}

std::string reloaded_by_hand_message(const std::string& title) {
    return fill(tr("Reloaded “{title}” from disk"), {{"title", title}});
}

std::string reloaded_by_hand_encoding_message(const std::string& title, const std::string& label) {
    return fill(tr("Reloaded “{title}” from disk; the encoding is now {encoding}"),
                {{"title", title}, {"encoding", label}});
}

} // namespace vermilion
