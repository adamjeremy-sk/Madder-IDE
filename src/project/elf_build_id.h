// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The GNU build ID of an ELF program, read from an open file, so that a name map is used only
// with the build of the program it was made from.

#pragma once

#include <cstddef>
#include <string>

#include "core/result.h"

namespace vermilion {

// The most program headers looked at, and the most bytes of notes read, in one file.
inline constexpr std::size_t kElfMaxProgramHeaders = 128;
inline constexpr std::size_t kElfMaxNoteBytes = 64 * 1024;
// The longest build ID taken, in bytes (GNU ld makes 20, a SHA-1).
inline constexpr std::size_t kElfMaxBuildIdBytes = 64;

// The GNU build ID (the note NT_GNU_BUILD_ID, named "GNU") of the ELF file open as `fd`, as
// lower-case hex, read with pread() only, so the file's position does not move. Only a regular
// file of 64-bit little-endian ELF (x86-64 and aarch64) is read. Every offset and size is checked
// against the file's size before anything is read: the program headers (at most 128), then the
// PT_NOTE segments (at most 64 KiB of notes in all), each note's name and description within its
// segment, padded to 4 bytes (8 in a segment aligned to 8). A hostile or truncated file gives an
// error, never a crash or a read beyond these limits. An error is the REASON alone, such as "it
// is not a 64-bit little-endian ELF file" or "it has no build ID", for the caller's message.
Result<std::string> elf_build_id(int fd);

} // namespace vermilion
