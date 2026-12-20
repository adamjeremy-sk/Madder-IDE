// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The checks the LUKS2 header's fuzz target runs on each input, shared with the test that replays
// its seeds and the inputs it has found.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace vermilion {

// Runs one input through check_luks_header three ways: as it is; with both copies' checksums made
// anew, so that a change gets past them; and with the first copy written over the second as well
// (but for the fields that differ by design) and resealed, so that a change to the first copy
// reaches the JSON check. Each way, at both Vermilion's floor and a cheap one, under
// LuksSlots::Both (the third way under every LuksSlots), it checks what must always hold:
// - a refusal's message is one of the check's own reasons, which never quote the header's bytes;
// - a header passes under one LuksSlots at most, and then its UUID is_container_uuid, its digits
//   are container_digits() and its key slots are the ones expected;
// - the floor decides nothing but whether a key slot is weaker: a header that passes at
//   Vermilion's floor passes at the cheap one, and one refused there for another reason is refused
//   at the cheap one for the same reason.
// As it is and resealed, it also goes through sound_luks_copies(): two copies at most, and both,
// naming its UUID and volume key, for a header that passes.
// Returns an empty string when everything holds, else a short line saying what did not.
std::string luks_fuzz_one(const std::uint8_t* data, std::size_t size);

} // namespace vermilion
