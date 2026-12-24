// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the change banner on a real display (they skip without one): its label and three
// buttons in order, the third shown only with a label, the clicks, and hiding.

#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <string>
#include <utility>

#include "ui/change_banner.h"

namespace {

using vermilion::ui::ChangeBanner;

bool g_display = false;

class ChangeBannerTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() { g_display = gtk_init_check(); }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
    }
};

// The child of the banner's box at `index` (0 is the label, then the buttons as they stand), or
// null.
GtkWidget* child(const ChangeBanner& banner, int index) {
    GtkWidget* at = gtk_widget_get_first_child(banner.widget()); // borrowed
    for (int i = 0; at != nullptr && i < index; ++i) {
        at = gtk_widget_get_next_sibling(at);
    }
    return at;
}

// The button for a merge (0), which stands first, or one of the other three (1 to 3).
GtkWidget* button(const ChangeBanner& banner, int index) {
    return child(banner, index + 1);
}

std::string button_label(GtkWidget* button) {
    const char* text = gtk_button_get_label(GTK_BUTTON(button)); // borrowed
    return text != nullptr ? std::string(text) : std::string();
}

bool shown(GtkWidget* widget) {
    return gtk_widget_get_visible(widget) != FALSE;
}

void click(GtkWidget* button) {
    g_signal_emit_by_name(button, "clicked");
}

struct Clicks {
    int primary = 0;
    int secondary = 0;
    int third = 0;
};

ChangeBanner::Callbacks counting(Clicks& clicks) {
    return ChangeBanner::Callbacks{[&clicks] { ++clicks.primary; },
                                   [&clicks] { ++clicks.secondary; },
                                   [&clicks] { ++clicks.third; }};
}

TEST_F(ChangeBannerTest, ALabelAndFourButtonsTheOnesForAMergeAndTheThirdHidden) {
    ChangeBanner banner(ChangeBanner::Callbacks{});
    EXPECT_FALSE(banner.visible());
    ASSERT_NE(button(banner, 3), nullptr);
    EXPECT_EQ(button(banner, 4), nullptr);
    ASSERT_TRUE(GTK_IS_LABEL(child(banner, 0)));
    for (int index = 0; index <= 3; ++index) {
        ASSERT_TRUE(GTK_IS_BUTTON(button(banner, index))) << index;
    }
    EXPECT_FALSE(shown(button(banner, 0)));
    EXPECT_TRUE(shown(button(banner, 1)));
    EXPECT_TRUE(shown(button(banner, 2)));
    EXPECT_FALSE(shown(button(banner, 3)));
}

TEST_F(ChangeBannerTest, ThreeLabelsShowThreeButtonsInOrder) {
    ChangeBanner banner(ChangeBanner::Callbacks{});
    banner.show("a.txt changed on disk.", "Reload", "Keep mine", "Show diff");
    EXPECT_TRUE(banner.visible());
    EXPECT_EQ(banner.text(), "a.txt changed on disk.");
    EXPECT_STREQ(gtk_label_get_text(GTK_LABEL(child(banner, 0))), "a.txt changed on disk.");
    EXPECT_EQ(button_label(button(banner, 1)), "Reload");
    EXPECT_EQ(button_label(button(banner, 2)), "Keep mine");
    EXPECT_EQ(button_label(button(banner, 3)), "Show diff");
    EXPECT_TRUE(shown(button(banner, 1)));
    EXPECT_TRUE(shown(button(banner, 2)));
    EXPECT_TRUE(shown(button(banner, 3)));
}

TEST_F(ChangeBannerTest, AnEmptyThirdLabelHidesTheThirdButton) {
    ChangeBanner banner(ChangeBanner::Callbacks{});
    banner.show("big.txt changed on disk.", "Reload", "Ignore", "");
    EXPECT_TRUE(banner.visible());
    EXPECT_EQ(button_label(button(banner, 2)), "Ignore");
    EXPECT_TRUE(shown(button(banner, 1)));
    EXPECT_TRUE(shown(button(banner, 2)));
    EXPECT_FALSE(shown(button(banner, 3)));
}

TEST_F(ChangeBannerTest, ShowingAgainReplacesTheThirdButton) {
    ChangeBanner banner(ChangeBanner::Callbacks{});
    banner.show("one", "Reload", "Keep mine", "Show diff");
    banner.show("two", "Reload", "Ignore", "");
    EXPECT_EQ(banner.text(), "two");
    EXPECT_EQ(button_label(button(banner, 2)), "Ignore");
    EXPECT_FALSE(shown(button(banner, 3)));
    banner.show("three", "Reload", "Keep mine", "Show diff");
    EXPECT_EQ(button_label(button(banner, 3)), "Show diff");
    EXPECT_TRUE(shown(button(banner, 3)));
}

TEST_F(ChangeBannerTest, EachButtonCallsItsOwnCallback) {
    Clicks clicks;
    ChangeBanner banner(counting(clicks));
    banner.show("text", "Reload", "Keep mine", "Show diff");
    click(button(banner, 3));
    EXPECT_EQ(clicks.third, 1);
    EXPECT_EQ(clicks.primary, 0);
    EXPECT_EQ(clicks.secondary, 0);
    click(button(banner, 1));
    EXPECT_EQ(clicks.primary, 1);
    click(button(banner, 2));
    EXPECT_EQ(clicks.secondary, 1);
    EXPECT_EQ(clicks.third, 1);
    EXPECT_TRUE(banner.visible()) << "the owner hides the banner, not a click";
}

TEST_F(ChangeBannerTest, TheButtonForAMergeIsShownWithItsLabelOnly) {
    int merges = 0;
    Clicks clicks;
    ChangeBanner::Callbacks callbacks = counting(clicks);
    callbacks.merge = [&merges] { ++merges; };
    ChangeBanner banner(std::move(callbacks));
    banner.show("text", "Reload", "Keep mine", "Show diff", "Merge");
    EXPECT_TRUE(shown(button(banner, 0)));
    EXPECT_EQ(button_label(button(banner, 0)), "Merge");
    click(button(banner, 0));
    EXPECT_EQ(merges, 1);
    EXPECT_EQ(clicks.primary + clicks.secondary + clicks.third, 0);
    banner.show("text", "Reload", "Keep mine", "Show diff");
    EXPECT_FALSE(shown(button(banner, 0)));
}

TEST_F(ChangeBannerTest, AButtonWithoutACallbackDoesNothing) {
    ChangeBanner banner(ChangeBanner::Callbacks{});
    banner.show("text", "Reload", "Keep mine", "Show diff");
    for (int index = 0; index <= 3; ++index) {
        click(button(banner, index));
    }
    EXPECT_TRUE(banner.visible());
}

TEST_F(ChangeBannerTest, HideHidesTheBannerAndClearsItsText) {
    ChangeBanner banner(ChangeBanner::Callbacks{});
    banner.show("text", "Reload", "Keep mine", "Show diff");
    banner.hide();
    EXPECT_FALSE(banner.visible());
    EXPECT_EQ(banner.text(), "");
    EXPECT_STREQ(gtk_label_get_text(GTK_LABEL(child(banner, 0))), "");
}

} // namespace
