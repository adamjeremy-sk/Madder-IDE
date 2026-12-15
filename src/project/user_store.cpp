// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// user.vpf, its last good copy and a damaged one set aside: the order the files are written in, and
// whose file is used.

#include "project/user_store.h"

#include <optional>
#include <string>

#include "project/user_seal.h"

namespace vermilion {

namespace {

// Whether `bytes` are sealed with `token`.
bool is_own(const std::string& bytes, const std::string& token) {
    const std::optional<FileSeal> seal = find_seal(bytes);
    return seal && is_sealed_by(*seal, token);
}

// Offers the last good copy in `load`: .user.vpf.bak, when it is sealed with `token` and passes its
// list.
void offer_last_good(const ProjectFolder& folder, const std::string& token, UserLoad& load) {
    const FolderBytes copy = folder.read(kUserBackupName, kUserLimits.max_bytes);
    if (copy.state != FolderRead::Read || !is_own(copy.bytes, token)) {
        return;
    }
    const Result<UserFile> parsed = parse_user_file(copy.bytes, folder.path_of(kUserBackupName));
    if (!parsed.is_ok()) {
        return;
    }
    load.last_good = parsed.value();
    load.last_good->token = token;
    load.last_good_us = copy.mtime_us;
}

// Writes the personal file `name`: .gitignore first, then the old one kept as user.vpf.bad, or a
// folder that has the name moved aside.
Status write_personal_file(const ProjectFolder& folder, const char* name, const std::string& text,
                           bool keep_old) {
    const Status ignore = ensure_ignore_file(folder);
    if (!ignore.is_ok()) {
        return ignore;
    }
    if (keep_old) {
        return folder.replace(name, text, kUserBadName);
    }
    if (folder.holds_folder(name)) {
        const Status aside = folder.set_aside(name, kUserBadName);
        if (!aside.is_ok()) {
            return aside;
        }
    }
    return folder.write(name, text, FolderWrite::Personal);
}

// Keeps the byte-for-byte copy of a good file, when the folder is writable and the copy differs.
Status keep_copy(const ProjectFolder& folder, const std::string& bytes) {
    if (!folder.writable()) {
        return ok_status();
    }
    const FolderBytes current = folder.read(kUserBackupName, kUserLimits.max_bytes);
    if (current.state == FolderRead::Read && current.bytes == bytes) {
        return ok_status();
    }
    return write_personal_file(folder, kUserBackupName, bytes, false);
}

// Makes the text of a file, writes it as user.vpf, reads it back, and gives the text written.
Result<std::string> write_user_file(const ProjectFolder& folder, const UserFile& file,
                                    bool keep_old) {
    const std::string path = folder.path_of(kUserFileName);
    const Result<std::string> text = user_file_text(file);
    if (!text.is_ok()) {
        return Result<std::string>::err(folder_write_error(path, text.error().message));
    }
    const Status written = write_personal_file(folder, kUserFileName, text.value(), keep_old);
    if (!written.is_ok()) {
        return Result<std::string>::err(written.error());
    }
    const FolderBytes back = folder.read(kUserFileName, kUserLimits.max_bytes);
    if (back.state != FolderRead::Read || back.bytes != text.value()) {
        return Result<std::string>::err(folder_write_error(path, kNotKeptReason));
    }
    return Result<std::string>::ok(text.value());
}

} // namespace

Status ensure_ignore_file(const ProjectFolder& folder) {
    if (folder.holds(kIgnoreFileName)) {
        return ok_status();
    }
    const Status written = folder.write(kIgnoreFileName, kIgnoreFileText, FolderWrite::NewOnly);
    return folder.holds(kIgnoreFileName) ? ok_status() : written;
}

UserLoad load_user(const ProjectFolder& folder, const std::string& token) {
    UserLoad load;
    const FolderBytes read = folder.read(kUserFileName, kUserLimits.max_bytes);
    if (read.state == FolderRead::Missing) {
        return load;
    }
    if (read.state == FolderRead::Refused) {
        load.state = UserState::Damaged;
        load.message = read.message;
        offer_last_good(folder, token, load);
        return load;
    }
    const Result<UserFile> parsed = parse_user_file(read.bytes, folder.path_of(kUserFileName));
    if (!parsed.is_ok()) {
        load.state = UserState::Damaged;
        load.message = parsed.error().message;
        offer_last_good(folder, token, load);
        return load;
    }
    if (!is_own(read.bytes, token)) {
        load.state = UserState::Elsewhere;
        offer_last_good(folder, token, load);
        return load;
    }
    load.state = UserState::Loaded;
    load.file = parsed.value();
    load.file.token = token;
    const Status kept = keep_copy(folder, read.bytes);
    if (!kept.is_ok()) {
        load.backup_problem = kept.error().message;
    }
    return load;
}

UserSettled settle_user(const ProjectFolder& folder, const UserLoad& load, LastGoodAnswer answer,
                        const std::string& token) {
    UserSettled settled;
    if (load.state == UserState::Loaded) {
        settled.file = load.file;
        return settled;
    }
    if (load.state != UserState::Fresh && answer == LastGoodAnswer::UseCopy && load.last_good) {
        settled.file = *load.last_good;
    }
    settled.file.token = token;
    if (load.state == UserState::Fresh || !folder.writable()) {
        return settled;
    }
    const Result<std::string> written = write_user_file(folder, settled.file, true);
    if (!written.is_ok()) {
        settled.problem = written.error().message;
    }
    return settled;
}

Status save_user(const ProjectFolder& folder, const UserFile& file) {
    const Result<std::string> text = write_user_file(folder, file, false);
    if (!text.is_ok()) {
        return Status::err(text.error());
    }
    return write_personal_file(folder, kUserBackupName, text.value(), false);
}

} // namespace vermilion
