// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// LUKS2 headers built in code for the header check's tests: the JSON text cryptsetup 2.7.0 writes
// for Vermilion's command line, both copies around it with their checksums, and the edits that turn
// an honest header into the ones the check must refuse.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace luks_fixture {

// Salts in base64 as cryptsetup writes them (32 bytes each), taken from a real header.
inline const std::string kSlotSalt0 = "+A6v9lzIdg0tH30z0xnUjq0ydNKRWTpSWbKJVIUVRn0=";
inline const std::string kSlotSalt1 = "2UqbQpCKiXcH0C1jdRp/HjU5/qpl8uDerTXnMeKGBKA=";
inline const std::string kDigestSalt = "WtLSwBiVl1dEWaCTJKC6f5AYHbYfNrPLActMtLiGZ5A=";
inline const std::string kDigest = "A6H5eabOhE8e4CYU0abq5jmvFY5AqBQd/1iyklTwjms=";
inline const std::string kUuid = "bd93179a-8cb3-4187-bf0b-6bdd37e38c85";

// Offsets of the binary fields the tests change (LUKS2 on-disk format).
inline constexpr std::size_t kVersionAt = 6;
inline constexpr std::size_t kHeaderSizeAt = 8;
inline constexpr std::size_t kSeqidAt = 16;
inline constexpr std::size_t kLabelAt = 24;
inline constexpr std::size_t kChecksumAlgorithmAt = 72;
inline constexpr std::size_t kSaltAt = 104;
inline constexpr std::size_t kUuidAt = 168;
inline constexpr std::size_t kSubsystemAt = 208;
inline constexpr std::size_t kHeaderOffsetAt = 256;
inline constexpr std::size_t kPaddingAt = 264;
inline constexpr std::size_t kChecksumAt = 448;
inline constexpr std::size_t kJsonAt = 4096;

// A key slot as Vermilion's command line makes it, at Vermilion's own cost.
struct Slot {
    int id = 0;
    std::uint64_t area_offset = 32768;
    std::int64_t time = 4;
    std::int64_t memory = 1048576;
    std::int64_t cpus = 4;
    std::string salt = kSlotSalt0;
};

// What differs from one container to the next, and between the states cryptsetup leaves.
struct Header {
    std::vector<Slot> slots;       // in the order the JSON lists them
    std::vector<int> digest_slots; // in the order the digest lists them
    std::int64_t digest_iterations = 1000;
    std::string digest_salt = kDigestSalt;
    std::string digest = kDigest;
    std::string uuid = kUuid;
    std::uint64_t seqid = 4;
    std::string first_salt = std::string(64, '\x11');  // the binary salt of the first copy
    std::string second_salt = std::string(64, '\x22'); // and of the second
};

// An honest header holding the key slots `ids` (each in its own area, in that order), as
// luksFormat and luksAddKey leave it.
Header honest(const std::vector<int>& ids = {0, 1});

// The JSON text cryptsetup 2.7.0 writes for `header`.
std::string json_text(const Header& header);

// The JSON text of `header`'s key slot `id` alone, from its "{" to its "}".
std::string slot_text(const Header& header, int id);

// Both copies of `header` with the JSON area `json` (followed by NUL bytes), each with its
// checksum: 32768 bytes.
std::string header_bytes(const Header& header, const std::string& json);
std::string header_bytes(const Header& header);

// `bytes` with each copy's checksum made anew, over the copy with its checksum field zeroed.
std::string resealed(std::string bytes);

// `bytes` with `value` written at `offset` of the copy `copy` (0 or 1), or of both (-1), then
// resealed.
std::string with_field(std::string bytes, std::size_t offset, const std::string& value,
                       int copy = -1);

// `bytes` with the JSON area of the copy `copy` (0 or 1), or of both (-1), holding `area`: its
// text cut to 12 KiB, then NUL bytes up to 12 KiB (none when it is that long); then resealed.
std::string with_json(std::string bytes, const std::string& area, int copy = -1);

// `text` with its one `from` replaced by `to`. A test failure, and `text` unchanged, when `from`
// is not there exactly once.
std::string replaced(const std::string& text, const std::string& from, const std::string& to);

// `value` as 8 big-endian bytes.
std::string big_endian(std::uint64_t value);

} // namespace luks_fixture
