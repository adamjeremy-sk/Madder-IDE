// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The banner's Merge: reads the changed file, works out what to take from it on a worker thread and
// hands the edits to the document's page.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/diff_job.h"
#include "core/diff_messages.h"
#include "core/diff_source.h"
#include "core/external_messages.h"
#include "core/text_merge.h"
#include "core/translate.h"
#include "ui/external_change_controller.h"

namespace vermilion::ui {

namespace {

// A merge goes into the text in so many pieces at most: its Undo then takes about a tenth of a
// second.
constexpr std::size_t kMostEdits = 200;

// How long the file must stay as it was read.
constexpr unsigned kSettleMs = 50;

} // namespace

// What the worker found: why nothing can be merged, or the edits and the file's text.
struct ExternalChangeController::Merged {
    std::string problem;
    GatheredEdits edits;
    std::size_t taken = 0;
    std::vector<DiffPlace> places;
    bool new_endings = false; // the file's line endings are other ones than before
    FileText theirs;
};

// The file is read first, while the document can still be edited: a network share may take its
// time, or never answer. `base` is what the document knows of its file now, and the read counts
// only while that is so: a save in the meantime has made the two versions one.
void ExternalChangeController::on_banner_merge(DocumentId id) {
    const DocumentRecord* record = list_.find(id);
    if (record == nullptr || running_.count(id) != 0) {
        return;
    }
    const std::shared_ptr<const std::string> base = host_.merge_base(id);
    if (base == nullptr) {
        return;
    }
    running_.insert(id);
    gpointer ticket = guard_.ticket();
    probes_[id] = std::make_unique<FileProbe>(
        record->path,
        FileProbe::Callbacks{[](int) {},
                             [this, id, base, ticket](const FileProbe::Result& result) {
                                 if (gtkx::AsyncGuard<ExternalChangeController>::take(ticket) ==
                                     nullptr) {
                                     return;
                                 }
                                 const FileProbe::Result read = result; // the probe goes
                                 const std::shared_ptr<const std::string> known = base;
                                 probes_.erase(id);
                                 on_merge_read(id, known, read);
                             }},
        FileProbe::kProgressMs, std::function<void()>(), kDiffMaxBytes, kSettleMs);
}

// The banner stays, unless the document has none to show any more.
void ExternalChangeController::refuse_merge(DocumentId id, const std::string& reason) {
    const DocumentRecord* record = list_.find(id);
    if (record != nullptr) {
        host_.message(merge_failed_message(record->title, reason));
    }
    finish(id);
}

void ExternalChangeController::on_merge_read(DocumentId id,
                                             const std::shared_ptr<const std::string>& base,
                                             const FileProbe::Result& read) {
    if (list_.find(id) == nullptr || !host_.page_state(id)) {
        running_.erase(id);
        wanted_.erase(id);
        return;
    }
    if (read.too_large) {
        refuse_merge(id, tr("The file is over 10 MB now."));
        return;
    }
    if (!read.ok || read.scan.bytes == nullptr) {
        refuse_merge(id, tr("The file cannot be read."));
        return;
    }
    if (read.changed) { // half of a new version would take lines away that the rest brings back
        wanted_.insert(id);
        refuse_merge(id, tr("The file is being written. Try again in a moment."));
        return;
    }
    if (host_.merge_base(id) != base) {
        wanted_.insert(id); // the banner may have nothing to say any more
        refuse_merge(id, tr("The document was saved or loaded meanwhile."));
        return;
    }
    const std::optional<MergeTexts> texts = host_.begin_merge(id);
    if (!texts) {
        refuse_merge(id, tr("Try again in a moment."));
        return;
    }
    if (read.scan.format.encoding != texts->base.format.encoding) {
        host_.give_up_merge(id);
        refuse_merge(id, fill(tr("The file's encoding changed to {encoding}."),
                              {{"encoding", encoding_label(read.scan.format)}}));
        return;
    }
    merges_.run<Merged>(
        [texts = *texts, bytes = read.scan.bytes, limit = long_line_limit_](
            const CancelCheck& stop) { return work_merge(texts, *bytes, limit, stop); },
        [this, id, stamp = file_stamp(read.scan)](Merged merged) { on_merged(id, stamp, merged); },
        BackgroundPriority::Normal);
}

// On the worker thread. The person has both texts of the document open, so no line of theirs is
// too long; the file is held to the limits of the diff window.
ExternalChangeController::Merged
ExternalChangeController::work_merge(const MergeTexts& texts, const std::string& bytes,
                                     std::uint64_t long_line_limit, const CancelCheck& cancelled) {
    Merged merged;
    constexpr std::uint64_t kAnyLength = std::numeric_limits<std::uint64_t>::max();
    DiffSide theirs = side_from_file(bytes, long_line_limit);
    const DiffSide base = side_from_text(*texts.base.text, TextFormat{}, false, kAnyLength);
    const DiffSide mine = side_from_text(*texts.mine, TextFormat{}, false, kAnyLength);
    if (theirs.problem != SideProblem::None) {
        merged.problem = side_problem_message(theirs, tr(kDiskName), long_line_limit);
        return merged;
    }
    if (base.problem != SideProblem::None || mine.problem != SideProblem::None) {
        merged.problem = side_problem_message(mine.problem != SideProblem::None ? mine : base,
                                              tr(kEditorName), kAnyLength);
        return merged;
    }
    const MergePlan plan =
        plan_merge(base.text, mine.text, theirs.text, DiffLimits{}, cancelled, texts.open);
    merged.edits =
        gather_edits(*texts.mine, edits_in_characters(*texts.mine, plan.edits), kMostEdits);
    merged.taken = plan.taken;
    merged.places = plan.places;
    merged.new_endings = theirs.text.find('\n') != std::string::npos &&
                         theirs.format.line_ending != texts.base.format.line_ending;
    merged.theirs.format = theirs.format;
    merged.theirs.text = std::make_shared<const std::string>(std::move(theirs.text));
    return merged;
}

void ExternalChangeController::on_merged(DocumentId id, const FileStamp& stamp,
                                         const Merged& merged) {
    const DocumentRecord* record = list_.find(id);
    if (record == nullptr || !host_.page_state(id)) {
        running_.erase(id);
        wanted_.erase(id);
        return;
    }
    if (!merged.problem.empty()) {
        host_.give_up_merge(id);
        refuse_merge(id, merged.problem);
        return;
    }
    if (!host_.end_merge(id, merged.edits, stamp, merged.theirs, merged.places)) {
        refuse_merge(id, tr("The text was changed meanwhile. Try again."));
        return;
    }
    merged_places_.erase(id);
    settle_banner(id);
    std::string message = merged_message(record->title, merged.taken, merged.places.size());
    if (merged.new_endings && merged.theirs.format.line_ending != record->format.line_ending) {
        message +=
            merged_endings_note(merged.theirs.format.line_ending, record->format.line_ending);
    }
    host_.message(message);
    if (!merged.places.empty()) {
        host_.show_diff(id);
    }
    finish(id);
}

} // namespace vermilion::ui
