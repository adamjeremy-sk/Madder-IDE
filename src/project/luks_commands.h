// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// cryptsetup's command lines for an encrypted project's container: made, its recovery key added,
// its password changed, and its password reset with the recovery key. Each names the cost and acts
// on the descriptor Vermilion checked, never on a path, and none ever holds a key.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace vermilion {

// The cost of a key slot: argon2id with this much memory, in KiB, this many passes and lanes.
struct ContainerCost {
    std::int64_t memory_kib = 0;
    std::int64_t time = 0;
    std::int64_t parallel = 0;
};

// Vermilion's own cost, 1 GiB, 4 passes and 4 lanes, the same as the header check's floor
// (kLuksFloor). Only the tests pass a cheaper one, with a floor to match.
inline constexpr ContainerCost kContainerCost{1048576, 4, 4};

// The key slots: the password in one, the recovery key in the other.
inline constexpr int kPasswordSlot = 0;
inline constexpr int kRecoverySlot = 1;

// The descriptors cryptsetup is given, by their numbers in its own process: the container file,
// the key that opens a key slot (for luksFormat, the only key), and the key a command adds. Every
// key comes through a pipe of its own; the standard input stays empty, since luksKillSlot takes an
// empty key read from it as no key at all and removes the slot without proof.
inline constexpr int kLuksContainerFd = 3;
inline constexpr int kLuksKeyFd = 4;
inline constexpr int kLuksNewKeyFd = 5;

// The arguments after the program's name; the same text for the same values, with no shell.

// luksFormat of the container as Vermilion makes it (LUKS2, aes-xts-plain64 with a 512-bit key,
// SHA-256, 4096-byte sectors, 16 KiB of metadata per copy, the data at 16 MiB), with `uuid` and no
// label, the password in slot 0 at `cost`, read from kLuksKeyFd.
std::vector<std::string> luks_format_arguments(const std::string& uuid, const ContainerCost& cost);

// luksAddKey of the key read from kLuksNewKeyFd into slot `slot` at `cost`, allowed by the key
// read from kLuksKeyFd: the recovery key into kRecoverySlot (allowed by the password), or a new
// password into kPasswordSlot (allowed by the recovery key, in a reset).
std::vector<std::string> luks_add_key_arguments(int slot, const ContainerCost& cost);

// luksChangeKey of kPasswordSlot: the old password read from kLuksKeyFd, the new one from
// kLuksNewKeyFd, at `cost`. Another slot's key does not count as the old password.
std::vector<std::string> luks_change_password_arguments(const ContainerCost& cost);

// luksKillSlot of kPasswordSlot, proved by a key of a slot that stays (the recovery key) read from
// kLuksKeyFd: the first half of a reset.
std::vector<std::string> luks_kill_password_arguments();

} // namespace vermilion
