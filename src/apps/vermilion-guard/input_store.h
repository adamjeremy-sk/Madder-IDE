// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The last input of each of the person's sessions, kept in the runtime folder, so that a guard
// that restarts within a boot counts from it and not from the start of its idle sources.

#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>

#include "core/result.h"

namespace vermilion {

// The store: RUNTIME/vermilion-guard/last-input, its folder mode 0700 and itself mode 0600.
inline constexpr const char* kInputStoreFolder = "vermilion-guard";
inline constexpr const char* kInputStoreName = "last-input";
// The store is written at most once in this time.
inline constexpr int kInputStoreMs = 10 * 1000;
// The most bytes of the store read, and the most sessions kept in it.
inline constexpr std::size_t kInputStoreLimit = 64 * 1024;
inline constexpr std::size_t kInputStoreSessions = 64;

// The last inputs by the id of their logind session, in microseconds of the monotonic clock,
// which goes on across a restart of the guard but starts again at each boot.
using LastInputs = std::map<std::string, std::int64_t>;

// Whether `id` may name a session in the store: 1 to 32 ASCII letters and digits, as logind's
// ids are ("3", "c2"). Pure.
bool is_input_store_session(std::string_view id);

// The store's text: one line "ID MICROSECONDS" per session, by id, at most kInputStoreSessions
// of them, none with an id that is_input_store_session() refuses. Pure.
std::string input_store_text(const LastInputs& inputs);

// The sessions of `text`: each line as input_store_text() writes it with a time above 0; any
// other line is passed over. Pure.
LastInputs parse_input_store(std::string_view text);

// Reads the store in `runtime_dir`: nothing when it, or its folder, is missing, a link, not of
// its kind, or more than kInputStoreLimit bytes. Neither link is followed.
LastInputs read_input_store(const std::string& runtime_dir);

// Writes `inputs` as the store in `runtime_dir`: the folder made with mode 0700 where nothing has
// its name, and opened without following a link; the store written as a file of mode 0600 through
// a temporary file renamed onto its name (write_folder_file()), so a link there is replaced and
// never written through. An error reads "Could not write PATH: REASON".
Status write_input_store(const std::string& runtime_dir, const LastInputs& inputs);

} // namespace vermilion
