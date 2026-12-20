// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// cryptsetup's command lines for a container, built as argument lists.

#include "project/luks_commands.h"

#include <initializer_list>

#include "project/luks_header.h"

namespace vermilion {

namespace {

std::string fd_path(int fd) {
    return "/dev/fd/" + std::to_string(fd);
}

std::string key_file() {
    return "--key-file=" + fd_path(kLuksKeyFd);
}

// The action, no questions asked, and the cost of the key slot it writes, always named.
std::vector<std::string> writing(const char* action, const ContainerCost& cost) {
    return {action,
            "--batch-mode",
            "--pbkdf",
            "argon2id",
            "--pbkdf-memory",
            std::to_string(cost.memory_kib),
            "--pbkdf-force-iterations",
            std::to_string(cost.time),
            "--pbkdf-parallel",
            std::to_string(cost.parallel)};
}

std::vector<std::string> with(std::vector<std::string> arguments,
                              std::initializer_list<std::string> more) {
    arguments.insert(arguments.end(), more);
    return arguments;
}

} // namespace

std::vector<std::string> luks_format_arguments(const std::string& uuid, const ContainerCost& cost) {
    // The key slots' area so that the data starts at exactly 16 MiB: 16352k.
    return with(writing("luksFormat", cost),
                {"--type", "luks2", "--cipher", "aes-xts-plain64", "--key-size", "512", "--hash",
                 "sha256", "--sector-size", "4096", "--luks2-metadata-size", "16k",
                 "--luks2-keyslots-size", std::to_string(kLuksKeyslotsBytes / 1024) + "k", "--uuid",
                 uuid, key_file(), fd_path(kLuksContainerFd)});
}

std::vector<std::string> luks_add_key_arguments(int slot, const ContainerCost& cost) {
    return with(writing("luksAddKey", cost), {"--new-key-slot", std::to_string(slot), key_file(),
                                              fd_path(kLuksContainerFd), fd_path(kLuksNewKeyFd)});
}

std::vector<std::string> luks_change_password_arguments(const ContainerCost& cost) {
    return with(writing("luksChangeKey", cost),
                {"--key-slot", std::to_string(kPasswordSlot), key_file(), fd_path(kLuksContainerFd),
                 fd_path(kLuksNewKeyFd)});
}

std::vector<std::string> luks_kill_password_arguments() {
    return {"luksKillSlot", "--batch-mode", key_file(), fd_path(kLuksContainerFd),
            std::to_string(kPasswordSlot)};
}

} // namespace vermilion
