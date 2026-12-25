// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The name of an encrypted project's container: its LUKS UUID, made from random bytes, and the
// file named by the UUID's first eight digits, so that the project's own name never shows outside.

#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "core/hash_key.h"
#include "project/result.h"

namespace madder {

// The end of a container file's name, after its eight digits.
inline constexpr std::string_view kContainerSuffix = ".madder";

// The digits of the UUID that name the file.
inline constexpr std::size_t kContainerDigits = 8;

// The REASON of "Could not make PATH: REASON" when no source gave random bytes.
inline constexpr const char* kNoRandomReason = "the system gave no random bytes";

// A new UUID for a container: 16 bytes from the first of `sources` that gives them, the kernel's
// before the device's, made a version 4 UUID (RFC 9562) and written in 36 lower-case characters,
// 8-4-4-4-12 hexadecimal digits. When both sources fail, an error with kNoRandomReason: there is no
// weaker source, so a container is never made with a name someone could guess.
Result<std::string> make_container_uuid(const vermilion::KeySources& sources);

// Whether `text` is a UUID as the header check accepts it: 36 characters, 8-4-4-4-12 lower-case
// hexadecimal digits joined by dashes, and nothing else. Its version is not looked at.
bool is_container_uuid(std::string_view text);

// The first kContainerDigits characters of `uuid`; empty when it is not is_container_uuid.
std::string container_digits(std::string_view uuid);

// Whether `digits` are a container's digits as container_digits() gives them: kContainerDigits
// lower-case hexadecimal digits, and nothing else.
bool is_container_digits(std::string_view digits);

// The UUID of the file system inside the container whose LUKS UUID is `luks_uuid`
// (is_container_uuid): the first 16 bytes of SHA-256 of "madder-fs " and the LUKS UUID, made a
// version 4 UUID and written as make_container_uuid() writes one. The making gives the file system
// this UUID, so the guard can name gvfs's notes of it from the project list alone, once the drive
// is locked; it is never the LUKS UUID itself, which would give two devices one name in
// /dev/disk/by-uuid. Empty when `luks_uuid` is not is_container_uuid.
std::string container_fs_uuid(std::string_view luks_uuid);

// The name of the container file for `digits` (container_digits): the digits and kContainerSuffix.
std::string container_file_name(std::string_view digits);

// Whether `name` is a container file's name: kContainerDigits lower-case hexadecimal digits, then
// kContainerSuffix, and nothing else (no folder, no other ending, no capitals).
bool is_container_file_name(std::string_view name);

// The name the container file `file_name` (container_file_name()) has while it is made: hidden,
// ".NAME.part", which is_container_file_name() refuses, so a make stopped halfway (a crash, a power
// cut) never leaves a file under a container's name (review 2, finding 6).
std::string container_part_name(std::string_view file_name);

// Whether `name` is exactly container_part_name() of a container file's name.
bool is_container_part_name(std::string_view name);

} // namespace madder
