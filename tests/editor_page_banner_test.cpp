// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the change banner of an editor page on a real display (they skip without one): what an
// offer shows, which answer each button runs, a new offer and hide_banner(); and the tabs telling
// the window that a document's file is back.

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <system_error>

#include "core/document_list.h"
#include "test_resource.h"
#include "ui/banner_offer.h"
#include "ui/document_tabs.h"
#include "ui/editor_page.h"

namespace {

namespace fs = std::filesystem;
using vermilion::DocumentId;
using vermilion::DocumentList;
using vermilion::ui::BannerOffer;
using vermilion::ui::DocumentTabs;
using vermilion::ui::EditorPage;

bool g_display = false;

// The test's own cache folder, as in the look tests: the scheme file is written there.
std::string& cache_root() {
    static std::string root;
    return root;
}

struct Answers {
    int primary = 0;
    int secondary = 0;
    int third = 0;
};

// Every test needs GTK on a real display; without one (a build server) they are skipped.
class PageBannerTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        gchar* made = g_dir_make_tmp("vermilion-banner-XXXXXX", nullptr);
        std::unique_ptr<gchar, decltype(&g_free)> folder(made, &g_free);
        if (folder) {
            cache_root() = folder.get();
            g_setenv("XDG_CACHE_HOME", cache_root().c_str(), TRUE);
        }
        g_display = gtk_init_check();
        if (g_display) {
            gtk_source_init();
            test_resource::register_once();
        }
    }

    static void TearDownTestSuite() {
        std::error_code error;
        fs::remove_all(cache_root(), error);
    }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
    }

    static EditorPage::Callbacks quiet_callbacks() {
        return EditorPage::Callbacks{
            [] {},       [](int) {},
            [](bool) {}, [] {},
            [](int) {},  [](vermilion::ui::DocumentLoader::Outcome, const std::string&) {},
            [](int) {},  [](vermilion::ui::DocumentSaver::Outcome, const std::string&) {},
            [] {}};
    }

    // An offer with three labels whose answers count into `answers`.
    static BannerOffer counting(Answers& answers, const std::string& text) {
        BannerOffer offer;
        offer.text = text;
        offer.primary = "Reload";
        offer.secondary = "Keep mine";
        offer.third = "Show diff";
        offer.on_primary = [&answers] { ++answers.primary; };
        offer.on_secondary = [&answers] { ++answers.secondary; };
        offer.on_third = [&answers] { ++answers.third; };
        return offer;
    }

    // The banner's box is the page's first child; in it the label, then the button for a merge (0)
    // and the other three (1 to 3).
    static GtkWidget* banner_button(const EditorPage& page, int index) {
        GtkWidget* banner = gtk_widget_get_first_child(page.widget()); // borrowed
        GtkWidget* at = banner != nullptr ? gtk_widget_get_first_child(banner) : nullptr;
        for (int i = 0; at != nullptr && i <= index; ++i) {
            at = gtk_widget_get_next_sibling(at);
        }
        return at;
    }

    static std::string button_label(GtkWidget* button) {
        const char* text = gtk_button_get_label(GTK_BUTTON(button)); // borrowed
        return text != nullptr ? std::string(text) : std::string();
    }

    static bool shown(GtkWidget* widget) { return gtk_widget_get_visible(widget) != FALSE; }

    static void click(GtkWidget* button) { g_signal_emit_by_name(button, "clicked"); }
};

TEST_F(PageBannerTest, TheOfferShowsItsTextAndItsThreeButtons) {
    EditorPage page(quiet_callbacks());
    Answers answers;
    page.show_banner(counting(answers, "a.txt changed on disk."));
    EXPECT_TRUE(page.banner_visible());
    EXPECT_EQ(page.banner_text(), "a.txt changed on disk.");
    ASSERT_NE(banner_button(page, 3), nullptr);
    EXPECT_EQ(button_label(banner_button(page, 1)), "Reload");
    EXPECT_EQ(button_label(banner_button(page, 2)), "Keep mine");
    EXPECT_EQ(button_label(banner_button(page, 3)), "Show diff");
    EXPECT_TRUE(shown(banner_button(page, 3)));
    EXPECT_FALSE(shown(banner_button(page, 0)));
}

TEST_F(PageBannerTest, AMergeHasAButtonBeforeTheOthers) {
    EditorPage page(quiet_callbacks());
    Answers answers;
    int merges = 0;
    BannerOffer offer = counting(answers, "a.txt changed on disk.");
    offer.merge = "Merge";
    offer.on_merge = [&merges] { ++merges; };
    page.show_banner(std::move(offer));
    EXPECT_TRUE(shown(banner_button(page, 0)));
    EXPECT_EQ(button_label(banner_button(page, 0)), "Merge");
    click(banner_button(page, 0));
    EXPECT_EQ(merges, 1);
    EXPECT_EQ(answers.primary + answers.secondary + answers.third, 0);
    page.show_banner(counting(answers, "a.txt changed on disk."));
    EXPECT_FALSE(shown(banner_button(page, 0)));
    click(banner_button(page, 0));
    page.hide_banner();
    click(banner_button(page, 0));
    EXPECT_EQ(merges, 1);
}

TEST_F(PageBannerTest, EachButtonRunsItsOwnAnswer) {
    EditorPage page(quiet_callbacks());
    Answers answers;
    page.show_banner(counting(answers, "text"));
    click(banner_button(page, 3));
    EXPECT_EQ(answers.third, 1);
    EXPECT_EQ(answers.primary + answers.secondary, 0);
    click(banner_button(page, 1));
    EXPECT_EQ(answers.primary, 1);
    click(banner_button(page, 2));
    EXPECT_EQ(answers.secondary, 1);
    EXPECT_EQ(answers.third, 1);
}

TEST_F(PageBannerTest, AnOfferWithoutAThirdLabelShowsNoThirdButton) {
    EditorPage page(quiet_callbacks());
    Answers answers;
    BannerOffer offer = counting(answers, "big.txt changed on disk.");
    offer.secondary = "Ignore";
    offer.third.clear();
    offer.on_third = nullptr;
    page.show_banner(std::move(offer));
    EXPECT_EQ(button_label(banner_button(page, 2)), "Ignore");
    EXPECT_FALSE(shown(banner_button(page, 3)));
}

TEST_F(PageBannerTest, ANewOfferReplacesTheAnswers) {
    EditorPage page(quiet_callbacks());
    Answers first;
    Answers second;
    page.show_banner(counting(first, "one"));
    page.show_banner(counting(second, "two"));
    EXPECT_EQ(page.banner_text(), "two");
    click(banner_button(page, 1));
    click(banner_button(page, 2));
    click(banner_button(page, 3));
    EXPECT_EQ(first.primary + first.secondary + first.third, 0);
    EXPECT_EQ(second.primary, 1);
    EXPECT_EQ(second.secondary, 1);
    EXPECT_EQ(second.third, 1);
}

TEST_F(PageBannerTest, HideBannerDropsTheAnswers) {
    EditorPage page(quiet_callbacks());
    Answers answers;
    page.show_banner(counting(answers, "text"));
    page.hide_banner();
    EXPECT_FALSE(page.banner_visible());
    EXPECT_EQ(page.banner_text(), "");
    click(banner_button(page, 1));
    click(banner_button(page, 2));
    click(banner_button(page, 3));
    EXPECT_EQ(answers.primary + answers.secondary + answers.third, 0);
}

TEST_F(PageBannerTest, AnAnswerMayHideTheBanner) {
    EditorPage page(quiet_callbacks());
    int ran = 0;
    BannerOffer offer;
    offer.text = "text";
    offer.primary = "Reload";
    offer.secondary = "Keep mine";
    offer.third = "Show diff";
    offer.on_third = [&page, &ran] {
        page.hide_banner();
        ++ran;
    };
    page.show_banner(std::move(offer));
    click(banner_button(page, 3));
    EXPECT_EQ(ran, 1);
    EXPECT_FALSE(page.banner_visible());
}

// A button that was pressed has the keyboard, and goes with the banner.
TEST_F(PageBannerTest, TheKeyboardGoesBackToTheText) {
    EditorPage page(quiet_callbacks());
    Answers answers;
    page.show_banner(counting(answers, "text"));
    GtkWidget* window = gtk_window_new(); // toplevel; destroyed below
    gtk_window_set_child(GTK_WINDOW(window), page.widget());
    gtk_widget_grab_focus(banner_button(page, 2));
    ASSERT_NE(gtk_window_get_focus(GTK_WINDOW(window)), page.view());
    page.hide_banner();
    EXPECT_EQ(gtk_window_get_focus(GTK_WINDOW(window)), page.view());
    gtk_window_set_child(GTK_WINDOW(window), nullptr);
    gtk_window_destroy(GTK_WINDOW(window));
}

TEST_F(PageBannerTest, TheTabsTellTheWindowThatAFileIsBack) {
    DocumentList list;
    int changes = 0;
    DocumentTabs tabs(
        list, DocumentTabs::Callbacks{
                  [&changes] { ++changes; }, [](DocumentId) {}, [](const std::string&) {},
                  [](const std::string&, const std::string&) {},
                  [](DocumentId, vermilion::ui::DocumentSaver::Outcome, const std::string&) {},
                  [](DocumentId) {}, [](DocumentId) {}});
    tabs.add_untitled();
    const std::optional<DocumentId> id = list.active();
    ASSERT_TRUE(id.has_value());
    changes = 0;
    tabs.note_back_on_disk(*id);
    EXPECT_EQ(changes, 1);
    tabs.note_back_on_disk(*id + 100);
    EXPECT_EQ(changes, 1) << "an unknown document changes nothing";
}

} // namespace
