// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for gtkx::share_bytes: the GBytes shares the string's memory and keeps the string alive.

#include <gtest/gtest.h>

#include <glib.h>

#include <memory>
#include <string>

#include "ui/gtkx/bytes.h"

namespace {

using vermilion::gtkx::share_bytes;

TEST(GtkxBytes, SharesTheMemoryOfTheString) {
    const auto text = std::make_shared<const std::string>("some bytes\0and more", 19);
    GBytes* bytes = share_bytes(text);
    gsize size = 0;
    const void* data = g_bytes_get_data(bytes, &size);
    EXPECT_EQ(data, static_cast<const void*>(text->data()));
    EXPECT_EQ(size, 19u);
    g_bytes_unref(bytes);
}

TEST(GtkxBytes, KeepsTheStringUntilTheLastReferenceGoes) {
    auto text = std::make_shared<const std::string>("kept");
    const std::weak_ptr<const std::string> watch = text;
    GBytes* bytes = share_bytes(std::move(text));
    EXPECT_FALSE(watch.expired());
    GBytes* second = g_bytes_ref(bytes);
    g_bytes_unref(bytes);
    EXPECT_FALSE(watch.expired());
    gsize size = 0;
    const char* data = static_cast<const char*>(g_bytes_get_data(second, &size));
    EXPECT_EQ(std::string(data, size), "kept");
    g_bytes_unref(second);
    EXPECT_TRUE(watch.expired());
}

TEST(GtkxBytes, NullGivesAnEmptyGBytes) {
    GBytes* bytes = share_bytes(nullptr);
    ASSERT_NE(bytes, nullptr);
    EXPECT_EQ(g_bytes_get_size(bytes), 0u);
    g_bytes_unref(bytes);
}

} // namespace
