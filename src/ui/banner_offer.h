// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What a change banner says and what its buttons do: the offer that a document's page shows.

#pragma once

#include <functional>
#include <string>

namespace vermilion::ui {

// The text of a banner, its button labels and their answers. The banner shows its first two
// buttons always, the third only when `third` is not empty ("Show diff"), and before them a
// button for `merge` when that is not empty ("Merge"). An answer may be
// empty: its button then does nothing.
struct BannerOffer {
    std::string text;
    std::string primary;   // the first button, the main answer: "Reload"
    std::string secondary; // the second: "Keep mine" or "Ignore"
    std::string third;     // the third: "Show diff", or empty for none
    std::function<void()> on_primary;
    std::function<void()> on_secondary;
    std::function<void()> on_third;
    std::string merge = {}; // "Merge", or empty for none
    std::function<void()> on_merge = {};
};

} // namespace vermilion::ui
