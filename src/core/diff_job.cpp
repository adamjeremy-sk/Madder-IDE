// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The comparison job: the file reading of the snapshot, the problems in order, the pane texts.

#include "core/diff_job.h"

#include <fcntl.h>
#include <glib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <numeric>
#include <utility>
#include <vector>

#include "core/changed_words.h"
#include "core/diff_messages.h"
#include "core/text_lines.h"
#include "core/translate.h"

namespace vermilion {

namespace {

// True only when the question holds a callable and it says true.
bool ask(const std::function<bool()>& cancelled) {
    return static_cast<bool>(cancelled) && cancelled();
}

// Closes its descriptor when it leaves the scope, so every return closes the file.
struct Descriptor {
    int fd = -1;
    Descriptor() = default;
    ~Descriptor() {
        if (fd >= 0) {
            ::close(fd);
        }
    }
    Descriptor(const Descriptor&) = delete;
    Descriptor& operator=(const Descriptor&) = delete;
};

// The bytes of one file, or its read problem, or a cancel.
struct FileRead {
    bool cancelled = false;
    ReadProblem problem = ReadProblem::None;
    std::string reason;
    std::string bytes;
};

enum class ReadOutcome {
    Done,
    Failed,    // read failed; `error` holds the errno it gave
    Cancelled, // the question said true
};

// Reads up to `cap` bytes into `bytes`, asking the question after every read that gave bytes.
ReadOutcome read_capped(int fd, std::size_t cap, std::string& bytes, int& error,
                        const std::function<bool()>& cancelled) {
    std::vector<char> buffer(kDiffReadBlock);
    while (bytes.size() < cap) {
        const std::size_t want = std::min(buffer.size(), cap - bytes.size());
        ssize_t n = -1;
        while (true) {
            n = ::read(fd, buffer.data(), want);
            if (n >= 0 || errno != EINTR) {
                break;
            }
        }
        if (n < 0) {
            error = errno;
            return ReadOutcome::Failed;
        }
        if (n == 0) {
            return ReadOutcome::Done;
        }
        bytes.append(buffer.data(), static_cast<std::size_t>(n));
        if (ask(cancelled)) {
            return ReadOutcome::Cancelled;
        }
    }
    return ReadOutcome::Done;
}

FileRead read_file(const std::string& path, const std::function<bool()>& cancelled) {
    FileRead out;
    Descriptor descriptor;
    while (true) {
        descriptor.fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOCTTY | O_NONBLOCK);
        if (descriptor.fd >= 0 || errno != EINTR) {
            break;
        }
    }
    if (descriptor.fd < 0) {
        if (errno == ENOENT || errno == ENOTDIR) {
            out.problem = ReadProblem::Missing;
        } else {
            out.problem = ReadProblem::Failed;
            out.reason = g_strerror(errno);
        }
        return out;
    }
    struct stat st;
    if (::fstat(descriptor.fd, &st) != 0) {
        out.problem = ReadProblem::Failed;
        out.reason = g_strerror(errno);
        return out;
    }
    if (S_ISDIR(st.st_mode)) {
        out.problem = ReadProblem::Failed;
        out.reason = g_strerror(EISDIR);
        return out;
    }
    if (!S_ISREG(st.st_mode)) {
        out.problem = ReadProblem::Failed;
        out.reason = std::string(tr(kNotRegularFile));
        return out;
    }
    const std::size_t cap = static_cast<std::size_t>(kDiffMaxBytes) + 1;
    off_t size = st.st_size;
    if (size < 0) {
        size = 0;
    }
    out.bytes.reserve(std::min(cap, static_cast<std::size_t>(size)));
    int error = 0;
    const ReadOutcome outcome = read_capped(descriptor.fd, cap, out.bytes, error, cancelled);
    if (outcome == ReadOutcome::Failed) {
        out.problem = ReadProblem::Failed;
        out.reason = g_strerror(error);
    } else if (outcome == ReadOutcome::Cancelled) {
        out.cancelled = true;
    }
    return out;
}

// Fills `side` from one source; false when the question said true.
bool take_side(const SideSource& source, std::uint64_t long_line_limit,
               const std::function<bool()>& cancelled, SnapshotSide& side) {
    side.name = source.name;
    side.place = source.place;
    if (source.kind == SourceKind::Text) {
        side.side =
            side_from_text(source.text, source.format, source.mixed_line_endings, long_line_limit);
        return true;
    }
    FileRead file = read_file(source.path, cancelled);
    if (file.cancelled) {
        return false;
    }
    side.read = file.problem;
    side.reason = std::move(file.reason);
    if (file.problem == ReadProblem::None) {
        side.side = side_from_file(file.bytes, long_line_limit);
    }
    return true;
}

// The first problem of one side as a message; empty when the side compares.
std::string side_problem(const SnapshotSide& side, std::uint64_t long_line_limit) {
    if (side.read == ReadProblem::Missing) {
        return missing_message(side.name);
    }
    if (side.read == ReadProblem::Failed) {
        return read_error_message(side.name, side.reason);
    }
    return side_problem_message(side.side, side.name, long_line_limit);
}

// The pane of one side: its rows joined by LF, fillers empty, a Marker row its fold's text, any
// other row this side's line without its final LF, appended in place.
std::string pane_text(const DiffLayout& layout, const DiffSide& side, bool left_side) {
    const std::vector<std::size_t> starts = line_starts(side.text);
    std::string out;
    out.reserve(side.text.size() + layout.rows.size() * 2);
    std::size_t fold = 0;
    for (std::size_t r = 0; r < layout.rows.size(); ++r) {
        if (r != 0) {
            out.push_back('\n');
        }
        const DiffRow& row = layout.rows[r];
        if (row.kind == RowKind::Marker) {
            out += fold_marker_text(layout.folds[fold].end - layout.folds[fold].begin);
            ++fold;
            continue;
        }
        const std::size_t line = left_side ? row.left : row.right;
        if (line == kDiffNoLine) {
            continue;
        }
        const std::size_t begin = starts[line];
        std::size_t end = starts[line + 1];
        if (end > begin && side.text[end - 1] == '\n') {
            --end;
        }
        out.append(side.text, begin, end - begin);
    }
    return out;
}

// The words that differ in the rows that stand for each other.
void mark_words(DiffReport& report, std::string_view left, std::string_view right,
                const std::function<bool()>& cancelled) {
    MyersWork work{kWordSteps, 0, cancelled};
    const std::vector<std::size_t> left_starts = line_starts(left);
    const std::vector<std::size_t> right_starts = line_starts(right);
    const auto line = [](std::string_view text, const std::vector<std::size_t>& starts,
                         std::size_t at) {
        std::string_view found = lines_of(text, starts, at, at + 1);
        if (!found.empty() && found.back() == '\n') {
            found.remove_suffix(1);
        }
        return found;
    };
    std::size_t compared = 0;
    for (const DiffChange& change : report.layout.changes) {
        for (std::size_t r = change.row_begin; r < change.row_end; ++r) {
            const DiffRow& row = report.layout.rows[r];
            if (row.kind != RowKind::Changed) {
                continue;
            }
            if ((cancelled && cancelled()) || ++compared > kMostRowMarks ||
                report.left_marks.size() >= kMostRowMarks ||
                report.right_marks.size() >= kMostRowMarks) {
                return;
            }
            const ChangedWords words = changed_words(line(left, left_starts, row.left),
                                                     line(right, right_starts, row.right), work);
            for (const WordSpan& span : words.left) {
                report.left_marks.push_back(RowMark{r, span.begin, span.end});
            }
            for (const WordSpan& span : words.right) {
                report.right_marks.push_back(RowMark{r, span.begin, span.end});
            }
        }
    }
}

// The snapshot that comes back when the job is stopped: only `cancelled` is set.
DiffSnapshot stopped() {
    DiffSnapshot snapshot;
    snapshot.cancelled = true;
    return snapshot;
}

// True when `text` is not empty and its last character is not an LF.
bool no_trailing_lf(std::string_view text) {
    return !text.empty() && text.back() != '\n';
}

} // namespace

DiffSnapshot read_sides(const DiffRequest& request, const std::function<bool()>& cancelled) {
    if (ask(cancelled)) {
        return stopped();
    }
    DiffSnapshot snapshot;
    if (!take_side(request.left, request.long_line_limit, cancelled, snapshot.left)) {
        return stopped();
    }
    if (ask(cancelled)) {
        return stopped();
    }
    if (!take_side(request.right, request.long_line_limit, cancelled, snapshot.right)) {
        return stopped();
    }
    snapshot.places_of = request.places_of;
    snapshot.places = request.places;
    snapshot.long_line_limit = request.long_line_limit;
    snapshot.limits = request.limits;
    return snapshot;
}

bool places_hold(const DiffSnapshot& snapshot) {
    return snapshot.places_of != nullptr && *snapshot.places_of == snapshot.left.side.text;
}

DiffReport compare_sides(const DiffSnapshot& snapshot, const std::function<bool()>& cancelled) {
    if (snapshot.cancelled) {
        return DiffReport{};
    }
    std::string message = side_problem(snapshot.left, snapshot.long_line_limit);
    if (message.empty()) {
        message = side_problem(snapshot.right, snapshot.long_line_limit);
    }
    if (!message.empty()) {
        DiffReport report;
        report.kind = ReportKind::Problem;
        report.message = std::move(message);
        return report;
    }
    const DiffResult result =
        diff_around(snapshot.left.side.text, snapshot.right.side.text,
                    places_hold(snapshot) ? snapshot.places : std::vector<DiffPlace>{},
                    snapshot.limits, cancelled);
    if (result.status == DiffStatus::Cancelled) {
        return DiffReport{};
    }
    DiffReport report;
    report.formats = formats_text(snapshot.left.side, snapshot.right.side, snapshot.left.place,
                                  snapshot.right.place);
    report.layout = diff_layout(result.blocks);
    report.left_text = pane_text(report.layout, snapshot.left.side, true);
    report.right_text = pane_text(report.layout, snapshot.right.side, false);
    report.left_place = snapshot.left.place;
    report.right_place = snapshot.right.place;
    if (result.identical) {
        report.kind = ReportKind::Identical;
        report.message = identical_message();
    } else {
        report.kind = ReportKind::Different;
        const bool left_open = no_trailing_lf(snapshot.left.side.text);
        if (left_open != no_trailing_lf(snapshot.right.side.text)) {
            report.newline_note =
                no_newline_note(left_open ? snapshot.left.name : snapshot.right.name);
        }
        report.message = change_status(report, changes_to_visit(report.layout).front());
        mark_words(report, snapshot.left.side.text, snapshot.right.side.text, cancelled);
    }
    return report;
}

std::vector<std::size_t> changes_to_visit(const DiffLayout& layout) {
    std::vector<std::size_t> open;
    for (std::size_t i = 0; i < layout.changes.size(); ++i) {
        if (layout.changes[i].place != kNoPlace) {
            open.push_back(i);
        }
    }
    if (open.empty()) {
        open.resize(layout.changes.size());
        std::iota(open.begin(), open.end(), std::size_t{0});
    }
    return open;
}

std::string change_status(const DiffReport& report, std::size_t index) {
    std::string text = change_text(report.layout, index, report.left_place, report.right_place);
    if (!text.empty() && !report.newline_note.empty() &&
        index == report.layout.changes.size() - 1) {
        text += ". ";
        text += report.newline_note;
    }
    return text;
}

} // namespace vermilion
