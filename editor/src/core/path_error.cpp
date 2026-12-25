// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The errors about a path.

#include "core/path_error.h"

#include <string>

#include "core/translate.h"

namespace vermilion {

namespace {

const char* read_text() {
    return tr("Could not read {path}: {reason}");
}

const char* write_text() {
    return tr("Could not write {path}: {reason}");
}

} // namespace

Error read_error(const std::string& path, const std::string& reason) {
    return Error{fill(read_text(), {{"path", path}, {"reason", reason}})};
}

Error write_error(const std::string& path, const std::string& reason) {
    return Error{fill(write_text(), {{"path", path}, {"reason", reason}})};
}

// A translation may put the reason anywhere, so the message is held against the words before and
// behind it.
std::string path_error_reason(const std::string& path, const std::string& message) {
    const std::string mark(1, '\0');
    for (const char* text : {read_text(), write_text()}) {
        const std::string whole = fill(text, {{"path", path}, {"reason", mark}});
        const std::size_t at = whole.rfind(mark);
        const std::string before = whole.substr(0, at);
        const std::string behind = at == std::string::npos ? "" : whole.substr(at + 1);
        if (at != std::string::npos && message.size() >= before.size() + behind.size() &&
            message.compare(0, before.size(), before) == 0 &&
            message.compare(message.size() - behind.size(), behind.size(), behind) == 0) {
            return message.substr(before.size(), message.size() - before.size() - behind.size());
        }
    }
    return message;
}

} // namespace vermilion
