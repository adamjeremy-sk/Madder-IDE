// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Recovery copies by their ids: the names of their files, their headers, and which of the names in
// the folder are copies or leftovers.

#include "core/recovery_store.h"

#include <glib.h>

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/recovery_folder.h"
#include "core/translate.h"

namespace vermilion {

namespace {

bool is_id_char(char c) {
    if (c >= 'a' && c <= 'z') {
        return true;
    }
    if (c >= '0' && c <= '9') {
        return true;
    }
    return c == '-';
}

bool ends_with(std::string_view text, std::string_view suffix) {
    if (suffix.size() > text.size()) {
        return false;
    }
    return text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool starts_with(std::string_view text, std::string_view prefix) {
    if (prefix.size() > text.size()) {
        return false;
    }
    return text.compare(0, prefix.size(), prefix) == 0;
}

std::string join_path(const std::string& folder, const std::string& name) {
    g_autofree char* path = g_build_filename(folder.c_str(), name.c_str(), nullptr);
    return path;
}

// The name of the copy with this id.
std::string file_name(std::string_view id) {
    return std::string(id) + std::string(kRecoverySuffix);
}

// The beginning of the copy `name` in the folder at `path`: at most `max_bytes` of it.
Result<RecoveryPrefix> read_prefix(const std::string& path, const std::string& name,
                                   std::uint64_t max_bytes) {
    Result<std::optional<RecoveryFolder>> folder = RecoveryFolder::open(path);
    if (!folder.is_ok()) {
        return Result<RecoveryPrefix>::err(folder.error());
    }
    if (!folder.value()) {
        return Result<RecoveryPrefix>::err(Error{tr("open: no folder")});
    }
    return folder.value()->read(name, max_bytes, kRecoveryMaxFileBytes);
}

} // namespace

const char* recovery_program_name(RecoveryProgram program) {
    if (program == RecoveryProgram::Light) {
        return "light";
    }
    return "ide";
}

std::string recovery_root(const std::string& state_dir) {
    g_autofree char* path = g_build_filename(state_dir.c_str(), "vermilion", "recovery", nullptr);
    return path;
}

std::string default_recovery_root() {
    return recovery_root(g_get_user_state_dir());
}

std::string new_recovery_id() {
    g_autofree char* id = g_uuid_string_random();
    return id;
}

bool valid_recovery_id(std::string_view id) {
    if (id.empty() || id.size() > kRecoveryMaxIdBytes) {
        return false;
    }
    for (char c : id) {
        if (!is_id_char(c)) {
            return false;
        }
    }
    return true;
}

RecoveryStore::RecoveryStore(std::string root, RecoveryProgram program) {
    if (!root.empty() && g_path_is_absolute(root.c_str())) {
        folder_ = join_path(root, recovery_program_name(program));
    }
}

std::string RecoveryStore::path_of(std::string_view id) const {
    if (folder_.empty() || !valid_recovery_id(id)) {
        return std::string();
    }
    return join_path(folder_, file_name(id));
}

Status RecoveryStore::write(std::string_view id, RecoveryHeader header,
                            std::string_view text) const {
    if (path_of(id).empty()) {
        return Status::err(Error{tr("no folder or invalid id")});
    }
    header.length = text.size();
    std::optional<std::string> head = encode_header(header);
    if (!head.has_value()) {
        return Status::err(Error{tr("header cannot be written")});
    }
    Result<RecoveryFolder> folder = RecoveryFolder::make(folder_);
    if (!folder.is_ok()) {
        return Status::err(folder.error());
    }
    return folder.value().write(file_name(id), kRecoveryTempPrefix, *head, text);
}

Result<std::vector<std::string>> RecoveryStore::list() const {
    using Ids = Result<std::vector<std::string>>;
    if (folder_.empty()) {
        return Ids::err(Error{tr("no folder")});
    }
    Result<std::optional<RecoveryFolder>> folder = RecoveryFolder::open(folder_);
    if (!folder.is_ok()) {
        return Ids::err(folder.error());
    }
    std::vector<std::string> ids;
    if (!folder.value()) {
        return Ids::ok(std::move(ids));
    }
    Result<std::vector<RecoveryEntry>> listed = folder.value()->entries();
    if (!listed.is_ok()) {
        return Ids::err(listed.error());
    }
    for (const RecoveryEntry& entry : listed.value()) {
        const std::string_view name = entry.name;
        if (!entry.regular || !ends_with(name, kRecoverySuffix)) {
            continue;
        }
        const std::string_view id = name.substr(0, name.size() - kRecoverySuffix.size());
        if (valid_recovery_id(id)) {
            ids.push_back(std::string(id));
        }
    }
    std::sort(ids.begin(), ids.end());
    return Ids::ok(std::move(ids));
}

Result<RecoveryParse> RecoveryStore::read_header(std::string_view id) const {
    if (path_of(id).empty()) {
        return Result<RecoveryParse>::err(Error{tr("no folder or invalid id")});
    }
    Result<RecoveryPrefix> prefix = read_prefix(folder_, file_name(id), kRecoveryMaxHeaderBytes);
    if (!prefix.is_ok()) {
        return Result<RecoveryParse>::err(prefix.error());
    }
    return parse_header(prefix.value().bytes, prefix.value().size);
}

Result<RecoveryCopy> RecoveryStore::read(std::string_view id) const {
    if (path_of(id).empty()) {
        return Result<RecoveryCopy>::err(Error{tr("no folder or invalid id")});
    }
    Result<RecoveryPrefix> prefix = read_prefix(folder_, file_name(id), kRecoveryMaxFileBytes);
    if (!prefix.is_ok()) {
        return Result<RecoveryCopy>::err(prefix.error());
    }
    std::string bytes = std::move(prefix.value().bytes);
    Result<RecoveryParse> parsed = parse_header(bytes, prefix.value().size);
    if (!parsed.is_ok()) {
        return Result<RecoveryCopy>::err(parsed.error());
    }
    bytes.erase(0, parsed.value().body_offset);
    RecoveryCopy copy;
    copy.header = parsed.value().header;
    copy.text = std::move(bytes);
    return Result<RecoveryCopy>::ok(std::move(copy));
}

Status RecoveryStore::remove(std::string_view id) const {
    if (path_of(id).empty()) {
        return Status::err(Error{tr("no folder or invalid id")});
    }
    Result<std::optional<RecoveryFolder>> folder = RecoveryFolder::open(folder_);
    if (!folder.is_ok()) {
        return Status::err(folder.error());
    }
    return folder.value() ? folder.value()->remove(file_name(id)) : ok_status();
}

std::size_t RecoveryStore::remove_leftovers() const {
    if (folder_.empty()) {
        return 0;
    }
    Result<std::optional<RecoveryFolder>> folder = RecoveryFolder::open(folder_);
    if (!folder.is_ok() || !folder.value()) {
        return 0;
    }
    Result<std::vector<RecoveryEntry>> listed = folder.value()->entries();
    if (!listed.is_ok()) {
        return 0;
    }
    std::size_t deleted = 0;
    for (const RecoveryEntry& entry : listed.value()) {
        if (entry.directory || !starts_with(entry.name, kRecoveryTempPrefix)) {
            continue;
        }
        if (folder.value()->remove(entry.name).is_ok()) {
            ++deleted;
        }
    }
    return deleted;
}

} // namespace vermilion
