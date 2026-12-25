// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the name the windows show and their titles (ui/window_title.h); no display. ctest runs
// each test in a process of its own, so the first one sees no name set.

#include <glib.h>
#include <gtest/gtest.h>

#include <string>

#include "test_app.h"
#include "ui/window_title.h"

namespace {

using vermilion::ui::shown_name;
using vermilion::ui::window_title;

TEST(WindowTitle, WithNoNameSetTheWindowsShowTheLightEditorsName) {
    ASSERT_EQ(g_get_application_name(), nullptr);
    EXPECT_STREQ(shown_name(), "Vermilion Editor");
    EXPECT_EQ(window_title("Help"), "Vermilion Editor Help");
    EXPECT_EQ(window_title(""), "Vermilion Editor");
}

TEST(WindowTitle, TheNameThatIsSetIsShown) {
    test_app::name_program();
    EXPECT_STREQ(shown_name(), test_app::kProgramName);
    EXPECT_EQ(window_title("Compare"), std::string(test_app::kProgramName) + " Compare");
    EXPECT_EQ(window_title(""), std::string(test_app::kProgramName));
}

} // namespace
