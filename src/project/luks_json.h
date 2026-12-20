// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The JSON area of a LUKS2 header held to the exact metadata that Vermilion's cryptsetup command
// line writes: its sections, its key slots and their cost, its digest.

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/result.h"
#include "project/luks_header.h"

namespace vermilion {

// What a key slot of Vermilion's holds: 64-byte keys (512 bits), split into 4000 stripes, in an
// area of this size somewhere in the key slots' area, aligned to 4096 bytes.
inline constexpr std::int64_t kLuksKeyBytes = 64;
inline constexpr std::int64_t kLuksStripes = 4000;
inline constexpr std::uint64_t kLuksSlotAreaBytes = 258048;

// The most memory (KiB) and passes argon2id may name: twice Vermilion's own cost (1 GiB, 4), so
// that a received container cannot keep udisks, which runs as root and tries both key slots, busy
// for minutes or take 4 GiB of memory (review 2, finding 9).
inline constexpr std::int64_t kLuksMaxMemoryKib = 2097152;
inline constexpr std::int64_t kLuksMaxTime = 8;

// The iterations of the digest of the volume key: PBKDF2's least, which cryptsetup always writes
// when its benchmark is skipped, as --pbkdf-force-iterations does (24.04, 26.04, 26.10). Any other
// number is not Vermilion's, and a large one would make every Unlock run for minutes.
inline constexpr std::int64_t kLuksDigestIterations = 1000;

// The key slots of the JSON area `area` (all of kLuksJsonBytes), in ascending order. Refused, with
// the REASON as the error's message (luks_header.h):
// - an area parse_luks_json() refuses: "a JSON area that is not plain JSON";
// - a top that holds anything but keyslots, tokens, segments, digests and config, a token, a
//   config other than json_size "12288" and keyslots_size "16744448", a segment other than one
//   aes-xts-plain64 segment "0" at "16777216" with 4096-byte sectors, and a digest other than one
//   pbkdf2 sha256 digest "0" of segment "0" and of exactly the key slots there are, with
//   kLuksDigestIterations;
// - key slots other than the ones `expect` names, a key slot with anything but Vermilion's shape
//   (no priority, aes-xts-plain64, 512-bit keys, the luks1 split with sha256, an area that lies in
//   the key slots' area apart from the other's), and argon2id with cpus outside 1 to 4, memory
//   over kLuksMaxMemoryKib or passes over kLuksMaxTime;
// - a key slot whose key derivation is not argon2id or is under `floor` (luks_weaker_reason).
// Every number cryptsetup writes as a string must be a string, and every other one a number.
Result<std::vector<int>> check_luks_json(std::string_view area, const LuksFloor& floor,
                                         LuksSlots expect);

// LuksHeader::key_digest of the JSON area `area`, which check_luks_json() accepted: the SHA-256 of
// digest "0"'s salt and digest, each as its 32 bytes, in 64 lower-case hexadecimal digits. Empty
// for an area it refuses.
std::string luks_key_digest(std::string_view area);

} // namespace vermilion
