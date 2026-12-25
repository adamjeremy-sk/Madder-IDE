// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The LUKS2 header of an encrypted project's .madder file: both copies read from the open file and
// held to the exact shape Vermilion's own cryptsetup command line makes, before cryptsetup or
// udisks reads a byte of it.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/result.h"

namespace vermilion {

// The layout Vermilion makes: two header copies of 16 KiB each (4 KiB of binary fields, then 12 KiB
// of JSON text), then the key slots' area, then the encrypted data from 16 MiB on.
inline constexpr std::size_t kLuksCopyBytes = 16384;
inline constexpr std::size_t kLuksBinaryBytes = 4096;
inline constexpr std::size_t kLuksHeaderBytes = 2 * kLuksCopyBytes;
// The JSON area of one copy: its text ended by a NUL byte and followed by NUL bytes only.
inline constexpr std::size_t kLuksJsonBytes = kLuksCopyBytes - kLuksBinaryBytes;
inline constexpr std::uint64_t kLuksDataOffset = 16777216;
inline constexpr std::uint64_t kLuksKeyslotsBytes = kLuksDataOffset - kLuksHeaderBytes;

// The least cost a key slot may have: argon2id with at least this much memory, in KiB, and at
// least this many passes.
struct LuksFloor {
    std::int64_t memory_kib = 0;
    std::int64_t time = 0;
};

// Vermilion's own cost, 1 GiB and 4 passes: a container weaker than the ones it makes is refused.
// Only the tests pass a lower floor, to match the cheap cost they make containers with.
inline constexpr LuksFloor kLuksFloor{1048576, 4};

// The key slots a header must hold, no more and no fewer.
enum class LuksSlots {
    Password,     // slot 0 alone: right after luksFormat, before the recovery key is added
    Both,         // slots 0 (the password) and 1 (the recovery key): every opening
    RecoveryOnly, // slot 1 alone: in the middle of a reset with the recovery key
};

// A header that passed the check.
struct LuksHeader {
    std::string uuid;       // the container's UUID: 36 characters, lower case
    std::string digits;     // its first 8 characters, which name the file
    std::vector<int> slots; // its key slots, in ascending order
    // The SHA-256 of the 32 KiB that were checked, in 64 lower-case hexadecimal digits (as
    // luks_fingerprint() gives it). Two equal fingerprints mean the same bytes.
    std::string fingerprint;
    // The SHA-256, in 64 lower-case hexadecimal digits, of the digest of the volume key and its
    // salt (digests "0": its salt's 32 bytes, then its digest's): the value that names the
    // container on the list (is_known_container()). Only a container with this volume key can
    // carry it and still open.
    std::string key_digest;
    // The copies' sequence number (seqid): cryptsetup writes both copies with the next one at
    // every change, so of two headers of one container the higher is the newer.
    std::uint64_t sequence = 0;
};

// What one header copy names: its UUID field's text (up to its first NUL byte), the
// LuksHeader::key_digest of its JSON area (empty when that area gives none), and its seqid.
struct LuksCopyNames {
    std::string uuid;
    std::string key_digest;
    std::uint64_t sequence = 0;
};

// The reasons of a refusal, each the REASON of "Could not open PATH: REASON".
// Both copies are well formed and pass their checksums, but hold different fields.
// A write that was cut short (a crash inside cryptsetup) can leave them so. The open then writes
// the container's header backup over them (settle_header()), so this is seen only without one of
// its own, and a backup of the file is the way back.
inline constexpr const char* kLuksCopiesDifferReason =
    "its header's two copies differ; a backup of the file is the way back";

// "its key slot N is weaker than Vermilion's own": a key derivation other than argon2id, or
// argon2id under the floor.
std::string luks_weaker_reason(int slot);

// "it was not made by Vermilion or is damaged (WHAT)", WHAT a few plain words that say what was
// found ("a token", "a LUKS label"), never the header's own bytes.
std::string luks_not_ours_reason(std::string_view what);

// Checks the first kLuksHeaderBytes of `bytes` (the start of a .madder file; anything after them is
// not looked at). It passes only when all of this holds, and the error's message is the REASON of
// the first that does not:
// - the first copy at 0 and the second at 16384 have the magic of their place, version 2, size
//   16384, the offset of their place and the checksum algorithm "sha256", and each passes its own
//   checksum; a copy that does not is luks_not_ours_reason;
// - the two copies are byte for byte equal, but for the four fields that differ by design (magic,
//   salt, offset, checksum), else kLuksCopiesDifferReason;
// - no LUKS label, no subsystem, nothing in the padding, and a UUID of 36 lower-case characters
//   (8-4-4-4-12 hexadecimal digits) followed by NUL bytes only;
// - the JSON area (check_luks_json(), luks_json.h) holds exactly the metadata of Vermilion's
//   command line with the key slots `expect` names, each argon2id with at least `floor`'s memory
//   and passes (else luks_weaker_reason).
// Reads nothing else and changes nothing.
Result<LuksHeader> check_luks_header(std::string_view bytes, const LuksFloor& floor,
                                     LuksSlots expect);

// The names of each copy in the first kLuksHeaderBytes of `bytes` that passes its own checksum
// and the fields of its place, the first test of check_luks_header() and no other: none, one or
// both, the first copy first. For a header the check refuses: the open writes a backup into the
// container only while every copy left readable names the backup's UUID and volume key, and none
// is newer than the backup.
std::vector<LuksCopyNames> sound_luks_copies(std::string_view bytes);

// Reads the first kLuksHeaderBytes of the open file `fd` with pread() alone, so the descriptor's
// offset never moves, and checks them (check_luks_header). `path` is for the messages only. Errors:
// "Could not read PATH: REASON" when the read fails (the system's reason), and "Could not open
// PATH: REASON" for a file shorter than the header (luks_not_ours_reason) or a header the check
// refuses (its reason).
Result<LuksHeader> read_luks_header(int fd, const std::string& path, const LuksFloor& floor,
                                    LuksSlots expect);

// The fingerprint of the first kLuksHeaderBytes of `bytes` (all of them when fewer): their SHA-256
// in 64 lower-case hexadecimal digits.
std::string luks_fingerprint(std::string_view bytes);

} // namespace vermilion
