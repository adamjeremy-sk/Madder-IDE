// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The checks the XML fuzz target runs on each input, shared with the test that replays the seeds
// and the inputs the fuzzer has found.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace vermilion {

// Runs one input through the project files' XML and checks what must always hold:
// - read_xml, within user.vpf's limits (1 MiB, depth 32, 50,000 nodes), either refuses it with a
//   message that is valid UTF-8 without control characters, or gives a tree;
// - that tree is checked against a sample allowlist in both modes, and any failure message is
//   valid UTF-8 without control characters too;
// - write_xml writes the tree (a tree the reader made is never refused);
// - the written text reads back into the same tree (xml_same), and writing that tree again gives
//   the same bytes;
// - read as project.vpf and as user.vpf, it is refused with a message that is fit to show as above,
//   or gives a file that holds only what its rules allow and that comes back the same once it is
//   written and read.
// Returns an empty string when everything holds, else a short line saying what did not.
std::string xml_fuzz_one(const std::uint8_t* data, std::size_t size);

} // namespace vermilion
