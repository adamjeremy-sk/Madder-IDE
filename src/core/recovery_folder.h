// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The folder of one program's recovery copies, open, and never a link: its files are listed, read,
// written and deleted through it, not through a path.

#pragma once

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/result.h"
#include "core/translate.h"

namespace vermilion {

// One name in the folder, and whether it is a regular file or a folder (a link is neither).
struct RecoveryEntry {
    std::string name;
    bool regular = false;
    bool directory = false;
};

// The beginning of a file, and the size of the whole file.
struct RecoveryPrefix {
    std::string bytes;
    std::uint64_t size = 0;
};

// The message for a folder on the way that is a link, or no folder.
inline constexpr const char* kRecoveryLinkMessage =
    tr_later("open folder: a link, or not a folder");

// ".../vermilion/recovery/light", open. Both of Vermilion's own folders on that path, "recovery"
// and the program's, must be real folders: a link in the place of either would send the copies of
// unsaved text, and their deletion, somewhere else, so it is refused (LB-12). A link further up is
// followed: a person may keep ~/.local/state elsewhere. Every file is reached from the open folder
// by its name alone, so nothing that changes on the path afterwards matters. A name given to a
// function is one name, without a "/". Error messages are short English texts for the log.
// One object, one thread. Movable, not copyable; the folder is closed when the object goes.
class RecoveryFolder {
public:
    // Opens the folder at `path` (absolute, no "/" at its end), or gives nothing when it, or the
    // folder it is in, is not there. An error when either of the two is a link or no folder, or
    // cannot be opened.
    static Result<std::optional<RecoveryFolder>> open(const std::string& path);

    // The same, but makes what is missing first, the folders above included, with mode 0700.
    static Result<RecoveryFolder> make(const std::string& path);

    // The folder that `names` (one or more) lead to from the open folder `above`, which stays the
    // caller's: each name is made with mode 0700 when nothing has it, and opened from the one
    // before without following a link, so a link at any level is refused, never followed, and
    // nothing is made where it leads. For a folder inside something another person may have made,
    // such as an encrypted project received from someone (M3.2b), where make() would follow a
    // link above its own two folders. Errors as make()'s.
    static Result<RecoveryFolder> make_in(int above, std::initializer_list<const char*> names);

    ~RecoveryFolder();
    RecoveryFolder(RecoveryFolder&& other) noexcept;
    RecoveryFolder& operator=(RecoveryFolder&& other) noexcept;
    RecoveryFolder(const RecoveryFolder&) = delete;
    RecoveryFolder& operator=(const RecoveryFolder&) = delete;

    // Every name in the folder but "." and "..", in no order. A name that cannot be looked at is
    // left out; a folder that cannot be read is an error.
    Result<std::vector<RecoveryEntry>> entries() const;

    // The first `max_bytes` bytes of the file `name` (all of it when it is shorter). It is opened
    // without following a link and without waiting, and looked at once it is open: an error when
    // it is missing or not a regular file ("not a regular file"), holds more than `max_size` bytes
    // ("too large", before anything is read), or ends before the size it had at the open.
    Result<RecoveryPrefix> read(const std::string& name, std::uint64_t max_bytes,
                                std::uint64_t max_size) const;

    // Writes `head` and then `text` as the file `name`, in the place of any file or link of that
    // name: to a new file of mode 0600, named `temp_prefix` and six random letters or digits,
    // which is synced to the disk, closed and then renamed. A failure at any point leaves an
    // earlier file as it was and no new one behind.
    Status write(const std::string& name, std::string_view temp_prefix, std::string_view head,
                 std::string_view text) const;

    // Deletes the file or link `name`, never what a link leads to. Success when it is already gone.
    Status remove(const std::string& name) const;

private:
    explicit RecoveryFolder(int fd) : fd_(fd) {}

    int fd_ = -1; // the open folder, or -1 once moved from
};

} // namespace vermilion
