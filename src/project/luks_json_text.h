// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The JSON area of a LUKS2 header read as text: held to what cryptsetup writes, so that json-glib
// here and cryptsetup's own parser cannot read different values from it, then parsed.

#pragma once

#include <json-glib/json-glib.h>

#include <memory>
#include <string_view>

#include "project/luks_header.h"

namespace vermilion {

struct LuksJsonFree {
    void operator()(JsonNode* node) const { json_node_unref(node); }
};

// A JSON area's tree, its root an object.
using LuksJson = std::unique_ptr<JsonNode, LuksJsonFree>;

// Whether `text` (without the NUL bytes) is one JSON object, with nothing after it, as cryptsetup
// writes it: strings of printable ASCII without escapes, whole numbers without sign or leading
// zero up to 2147483647, objects and arrays nested at most 4 deep, no white space and no literal.
// Names given twice are left to parse_luks_json().
bool is_plain_luks_json(std::string_view text);

// The tree of the JSON area `area`. Null, for any of these:
// - `area` is not kLuksJsonBytes long, has no NUL byte, or has anything but NUL after the first;
// - its text has white space, a byte outside printable ASCII, an escape, a literal (true, false,
//   null), a number with a sign, a fraction, an exponent, a leading zero or a value over
//   2147483647, or objects and arrays nested more than 4 deep. cryptsetup writes none of these,
//   and json-glib reads some of them otherwise than cryptsetup's parser (04 as 4, 010 as 8, a
//   number too large for 64 bits as -1, single quotes as double);
// - it is not one JSON object with nothing after it (cryptsetup reads the first value and
//   wants only NUL bytes after it; json-glib reads "{}{}" as one object), or an object in it
//   holds a name twice (json-glib keeps the last one, so the first could tell another parser
//   something else).
// json-glib sees only text that passed the rest, so it never fails, which is where it leaks.
LuksJson parse_luks_json(std::string_view area);

} // namespace vermilion
