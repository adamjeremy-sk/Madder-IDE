// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// cryptsetup run as a program on a container's open descriptor, with every key through a pipe of
// its own, never on its command line or in its environment, and its answer made one of ours.

#pragma once

#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/result.h"
#include "project/luks_commands.h"

namespace vermilion {

// Where cryptsetup is looked for, in order: Ubuntu's place, and the old one. Never on PATH.
inline const std::vector<std::string> kCryptsetupPlaces = {"/usr/sbin/cryptsetup",
                                                           "/sbin/cryptsetup"};

// The REASON of "Could not make PATH: REASON" (or open, and so on) when there is no cryptsetup.
inline constexpr const char* kNoCryptsetupReason = "cryptsetup is not installed";

// The REASON when cryptsetup says that no key slot opens with the key it was given (its exit
// status 2): the old password, the recovery key, or the password while the recovery key is added.
inline constexpr const char* kLuksWrongKeyReason = "the password or recovery key given is wrong";

// What became of a command.
enum class LuksOutcome {
    Done,
    WrongKey, // kLuksWrongKeyReason
    Failed,   // anything else
};

struct LuksRun {
    LuksOutcome outcome = LuksOutcome::Failed;
    // Empty when Done; otherwise the REASON of "Could not ... PATH: REASON" in plain words, with
    // the last line cryptsetup wrote on its error output when it wrote one. Never a key.
    std::string reason;
};

// cryptsetup, found once, and its four commands. Each call runs it and waits for it, so the IDE
// calls these from a worker thread; they touch no main loop and may run on any thread.
class LuksTool {
public:
    // The first of `places` that can be run, never a program on PATH, so no folder of PATH (nor
    // the working folder that an empty element names) can put another cryptsetup in its place and
    // be given the keys. An error with kNoCryptsetupReason when there is none.
    static Result<LuksTool> find(const std::vector<std::string>& places = kCryptsetupPlaces);

    // The program at `program` (the tests give a fake one).
    explicit LuksTool(std::string program) : program_(std::move(program)) {}

    const std::string& program() const { return program_; }

    // luksFormat of the open container `container_fd` (luks_format_arguments) with `password`.
    LuksRun format(int container_fd, const std::string& uuid, std::string_view password,
                   const ContainerCost& cost) const;

    // luksAddKey (luks_add_key_arguments): `new_key` into slot `slot`, allowed by `key`.
    LuksRun add_key(int container_fd, int slot, std::string_view key, std::string_view new_key,
                    const ContainerCost& cost) const;

    // luksChangeKey (luks_change_password_arguments) of the password slot.
    LuksRun change_password(int container_fd, std::string_view old_password,
                            std::string_view new_password, const ContainerCost& cost) const;

    // luksKillSlot (luks_kill_password_arguments) of the password slot, proved by `recovery_key`.
    LuksRun kill_password(int container_fd, std::string_view recovery_key) const;

private:
    // Runs the program with `arguments`, `container_fd` as its descriptor kLuksContainerFd and the
    // `keys`, in order, as kLuksKeyFd and kLuksNewKeyFd. Its standard input is empty, its output
    // thrown away, its core file size limit 1 byte (no core dump of the keys), and LC_ALL=C, so
    // what it says on its error output is in English. Each key is
    // written into its pipe straight from the caller's bytes before the program starts, so no copy
    // of it is made; a key longer than PIPE_BUF is refused, since a pipe holds at least that much
    // with no one reading. Exit status 0 is Done, 2 WrongKey; anything else, a program that cannot
    // be started or one stopped by a signal is Failed.
    LuksRun run(const std::vector<std::string>& arguments, int container_fd,
                std::initializer_list<std::string_view> keys) const;

    std::string program_;
};

} // namespace vermilion
