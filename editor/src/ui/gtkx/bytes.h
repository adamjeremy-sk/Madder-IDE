// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// GBytes that share the memory of a std::string instead of copying it.

#pragma once

#include <glib.h>

#include <memory>
#include <string>

namespace vermilion::gtkx {

// A new GBytes over the bytes of `text`, without a copy. The GBytes holds a reference to the
// string until its own last reference goes, so the string lives as long as anything reads it.
// The caller owns the returned reference (g_bytes_unref). A null `text` gives an empty GBytes.
GBytes* share_bytes(std::shared_ptr<const std::string> text);

} // namespace vermilion::gtkx
