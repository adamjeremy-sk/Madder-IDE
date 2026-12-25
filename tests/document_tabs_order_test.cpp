// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests that the document list keeps the order of the tabs when a tab is dragged, on a real
// display (they skip without one): the tabs of the last quit are kept in that order.

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#include "core/document_list.h"
#include "test_resource.h"
#include "ui/document_tabs.h"

namespace {

namespace fs = std::filesystem;
using vermilion::DocumentId;
using vermilion::DocumentList;
using vermilion::ui::DocumentTabs;
using Ids = std::vector<DocumentId>;

bool g_display = false;

// The test's own cache folder, as in the look tests: the scheme file is written there.
std::string& cache_root() {
    static std::string root;
    return root;
}

class TabsOrderTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        gchar* made = g_dir_make_tmp("vermilion-order-XXXXXX", nullptr);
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
        tabs = std::make_unique<DocumentTabs>(
            list, DocumentTabs::Callbacks{
                      [] {}, [](DocumentId) {}, [](const std::string&) {},
                      [](const std::string&, const std::string&) {},
                      [](DocumentId, vermilion::ui::DocumentSaver::Outcome, const std::string&) {},
                      [](DocumentId) {}, [](DocumentId) {}});
    }

    // The notebook is the only child of the tabs' box (borrowed).
    GtkNotebook* notebook() const {
        return GTK_NOTEBOOK(gtk_widget_get_first_child(tabs->widget()));
    }

    // Moves the tab at `from` to `to`, as a drag does.
    void drag(int from, int to) {
        gtk_notebook_reorder_child(notebook(), gtk_notebook_get_nth_page(notebook(), from), to);
    }

    Ids ids() const {
        Ids result;
        for (const vermilion::DocumentRecord& record : list.records()) {
            result.push_back(record.id);
        }
        return result;
    }

    DocumentList list;
    std::unique_ptr<DocumentTabs> tabs; // after list, which it uses
};

TEST_F(TabsOrderTest, TheDocumentListFollowsADraggedTab) {
    tabs->add_untitled();
    tabs->add_untitled();
    tabs->add_untitled();
    const Ids made = ids();
    ASSERT_EQ(3u, made.size());
    drag(2, 0);
    EXPECT_EQ((Ids{made[2], made[0], made[1]}), ids());
    drag(0, 2);
    EXPECT_EQ(made, ids());
    drag(0, 1);
    EXPECT_EQ((Ids{made[1], made[0], made[2]}), ids());
    EXPECT_EQ(std::optional<DocumentId>(made[2]), list.active());
}

// The mark of the last tab (LB-41): a style class on the notebook's tab, and a line in the tooltip.
TEST_F(TabsOrderTest, OnlyTheLastTabCarriesTheMark) {
    tabs->add_untitled();
    tabs->add_untitled();
    const DocumentId first = list.records()[0].id;
    const DocumentId second = list.records()[1].id;
    const auto marked = [this](DocumentId id) {
        GtkWidget* label = tabs->editor(id)->tab();
        const char* tooltip = gtk_widget_get_tooltip_text(label);
        const bool told =
            std::string(tooltip).find("\nLast tab: Rearview Diff compares with this one") !=
            std::string::npos;
        const bool drawn =
            gtk_widget_has_css_class(gtk_widget_get_parent(label), "vm-last-tab") != FALSE;
        EXPECT_EQ(told, drawn);
        return drawn;
    };
    EXPECT_FALSE(marked(first));
    tabs->set_last_tab(first);
    EXPECT_TRUE(marked(first));
    tabs->set_last_tab(second);
    EXPECT_FALSE(marked(first));
    EXPECT_TRUE(marked(second));
    tabs->refresh_tab(second);
    EXPECT_TRUE(marked(second));
    tabs->close(second);
    tabs->set_last_tab(std::nullopt);
    EXPECT_FALSE(marked(first));
}

} // namespace
