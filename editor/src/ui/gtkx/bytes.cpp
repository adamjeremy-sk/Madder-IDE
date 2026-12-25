// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Implementation of share_bytes: the GBytes' free function drops its reference to the string.

#include "ui/gtkx/bytes.h"

#include <utility>

namespace vermilion::gtkx {

namespace {

// Runs when the GBytes' last reference goes: the string's reference that it held goes with it.
void release(gpointer holder) {
    delete static_cast<std::shared_ptr<const std::string>*>(holder);
}

} // namespace

GBytes* share_bytes(std::shared_ptr<const std::string> text) {
    if (!text) {
        return g_bytes_new(nullptr, 0);
    }
    auto* holder = new std::shared_ptr<const std::string>(std::move(text));
    return g_bytes_new_with_free_func((*holder)->data(), (*holder)->size(), &release, holder);
}

} // namespace vermilion::gtkx
