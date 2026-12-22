// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The X11 idle source's helper: the guard's own program started again with a hidden option, which
// alone talks to the IDE's X display, so that what the display sends can end only the helper.

#pragma once

#include <string>

namespace vermilion {

// The hidden option (never in --help): `vermilion-guard --x11-input-helper DISPLAY`.
inline constexpr const char* kX11HelperOption = "--x11-input-helper";

// The helper's only descriptor besides /dev/null: the write end of a pipe to the guard.
inline constexpr int kX11HelperFd = 3;

// What the helper writes down the pipe: its first byte says whether it started (Started) or why
// not; after Started, one Input byte for each wakeup in which input came.
inline constexpr char kX11HelperStarted = 'S';
inline constexpr char kX11HelperNoDisplay = 'D'; // XOpenDisplay failed
inline constexpr char kX11HelperNoXInput = 'X';  // no XInput 2
inline constexpr char kX11HelperRefused = 'R';   // the selection of the raw events refused
inline constexpr char kX11HelperInput = 'I';

// The refusal for a first byte other than Started, in a plain sentence; null for Started. Pure.
const char* x11_helper_refusal(char first);

// The helper's whole run, in its own process: `display` checked again (is_local_x11_display()),
// kX11HelperFd checked to be a pipe, no core dump; then the display opened with Xlib's own lookup
// of its authorization, XInput 2.0 or later checked and the four raw events selected on the root
// window of every master device (as X11IdleSource describes), the first byte written; then until
// the display's connection or the pipe ends: poll on both, at most kX11EventsPerWakeup events read
// at each wakeup, each judged by is_x11_raw_input() and never fetched, and one Input byte written
// when one was input (none when the pipe is full: the guard has one not yet read). Xlib's default
// handlers stay: a lost display or one that sends what Xlib cannot read ends this process, which
// the guard sees as the source stopping. Its exit status: 0 when the pipe ended, 2 for a misuse
// (a name it refuses, no pipe), 1 otherwise.
int run_x11_helper(const std::string& display);

} // namespace vermilion
