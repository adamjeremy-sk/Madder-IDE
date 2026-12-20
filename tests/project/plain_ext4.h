// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A plain ext4 superblock for the tests of the open: what an attacker writes into a container's
// data area, as far as the kernel checks it before mounting.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "project/container_checks.h"

namespace project_test {

// Writes `value` little-endian into `size` bytes of `bytes` at `at`.
inline void put_le(std::string& bytes, std::size_t at, std::uint32_t value, std::size_t size) {
    for (std::size_t i = 0; i < size; ++i) {
        bytes[at + i] = static_cast<char>((value >> (8 * i)) & 0xff);
    }
}

// The superblock mkfs.ext4 writes, in the fields the kernel checks: magic, 4 KiB blocks, revision
// 1, 8192 inodes and 32768 blocks per group; the rest filler.
inline std::string plain_ext4_superblock() {
    std::string bytes(vermilion::kSuperblockBytes, '\x5a');
    put_le(bytes, 56, 0xEF53, 2);
    put_le(bytes, 24, 2, 4);
    put_le(bytes, 76, 1, 4);
    put_le(bytes, 40, 8192, 4);
    put_le(bytes, 32, 32768, 4);
    return bytes;
}

} // namespace project_test
