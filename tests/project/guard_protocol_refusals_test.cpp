// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the refusals of the guard's parsers: containers, IDEs, calls and signals that break the
// rules, each refused with the words that name what is wrong.

#include <gio/gio.h>
#include <gtest/gtest.h>

#include <functional>
#include <string>

#include "guard_test_values.h"
#include "project/guard_protocol.h"

namespace vermilion {
namespace {

using guard_test::RegisterFds;
using guard_test::sample_call;
using guard_test::sample_container;
using guard_test::sample_ide;

// A GuardContainer changed by `change`, and the REASON check_guard_container() gives (empty: none).
struct ContainerRow {
    std::function<void(GuardContainer&)> change;
    const char* reason;
};

TEST(GuardProtocolTest, RefusesContainersThatBreakItsRules) {
    const ContainerRow rows[] = {
        {[](GuardContainer&) {}, ""},
        {[](GuardContainer& c) { c.file = "/" + std::string(4095, 'a'); }, ""},
        {[](GuardContainer& c) { c.fs_uuid.clear(); }, ""},
        {[](GuardContainer& c) { c.file = "/" + std::string(4096, 'a'); }, "its file"},
        {[](GuardContainer& c) { c.file.clear(); }, "its file"},
        {[](GuardContainer& c) { c.file = "Projects/0f3a7c1e.madder"; }, "its file"},
        {[](GuardContainer& c) { c.file = std::string("/a\0b", 4); }, "its file"},
        {[](GuardContainer& c) { c.mount = "media/ada/0f3a7c1e"; }, "its mount"},
        {[](GuardContainer& c) { c.mount = "/" + std::string(4096, 'm'); }, "its mount"},
        {[](GuardContainer& c) { c.digits = "0F3A7C1E"; }, "its digits are not"},
        {[](GuardContainer& c) { c.digits = "0f3a7c1"; }, "its digits are not"},
        {[](GuardContainer& c) { c.digits = "0f3a7c1e0"; }, "its digits are not"},
        {[](GuardContainer& c) { c.digits = "../0f3a7"; }, "its digits are not"},
        {[](GuardContainer& c) { c.fs_uuid = "0F3A7C1E-5B2D-4C1A-9E3F-1234567890AB"; },
         "its fs_uuid"},
        {[](GuardContainer& c) { c.fs_uuid = "../../.bashrc"; }, "its fs_uuid"},
        {[](GuardContainer& c) { c.file = "/home/ada//0f3a7c1e.madder"; },
         "its file is not canonical"},
        {[](GuardContainer& c) { c.file = "/home/ada/./0f3a7c1e.madder"; },
         "its file is not canonical"},
        {[](GuardContainer& c) { c.file = "/home/x/../ada/0f3a7c1e.madder"; },
         "its file is not canonical"},
        {[](GuardContainer& c) { c.mount = "/media/ada/0f3a7c1e/"; }, "its mount is not canonical"},
        {[](GuardContainer& c) { c.mount = "/media/ada/0f3a7c1e/.."; },
         "its mount is not canonical"},
        {[](GuardContainer& c) { c.mount = "/media/ada/..0f3a7c1e"; }, ""},
    };
    for (const ContainerRow& row : rows) {
        GuardContainer container = sample_container();
        row.change(container);
        const Status checked = check_guard_container(container);
        GuardCall call = sample_call(GuardMethod::ContainerOpened);
        call.container = container;
        const GuardVariant arguments = guard_call_arguments(call);
        const Result<GuardCall> parsed =
            parse_guard_call("ContainerOpened", arguments.get(), nullptr);
        if (*row.reason == '\0') {
            EXPECT_TRUE(checked) << checked.error().message;
            EXPECT_TRUE(parsed);
            continue;
        }
        ASSERT_FALSE(checked) << row.reason;
        EXPECT_EQ(checked.error().message.rfind(
                      std::string("Refused the guard's call ContainerOpened: ") + row.reason, 0),
                  0u)
            << checked.error().message;
        ASSERT_FALSE(parsed) << row.reason;
        EXPECT_EQ(parsed.error().message, checked.error().message);
        EXPECT_EQ(checked.error().message.find("0f3a7c1e.madder"), std::string::npos);
    }
    GuardContainer bad = sample_container();
    bad.loop = "block_devices/loop0";
    EXPECT_EQ(check_guard_container(bad).error().message,
              "Refused the guard's call ContainerOpened: its loop is not an object path");
}

TEST(GuardProtocolTest, RefusesIdesThatBreakItsRules) {
    const std::pair<std::function<void(GuardIde&)>, const char*> rows[] = {
        {[](GuardIde& ide) { ide.pid = 0; }, "its pid is 0"},
        {[](GuardIde& ide) { ide.display = std::string(257, 'x'); },
         "its display is not text of at most 256 bytes"},
        {[](GuardIde& ide) { ide.desktop = "GNOME\xff"; },
         "its desktop is not text of at most 256 bytes"},
        {[](GuardIde& ide) { ide.version = std::string("0.4\0", 4); },
         "its version is not text of at most 256 bytes"},
        {[](GuardIde& ide) { ide.maps = std::string(kGuardMapsLimit + 1, '\n'); },
         "its maps are longer than 1 MiB"},
        {[](GuardIde& ide) { ide.config_dir = ".config"; },
         "its config_dir is not an absolute path of at most 4096 bytes without a NUL"},
        {[](GuardIde& ide) { ide.data_dir.clear(); },
         "its data_dir is not an absolute path of at most 4096 bytes without a NUL"},
        {[](GuardIde& ide) { ide.cache_dir = "/" + std::string(4096, 'c'); },
         "its cache_dir is not an absolute path of at most 4096 bytes without a NUL"},
        {[](GuardIde& ide) { ide.state_dir = std::string("/s\0t", 4); },
         "its state_dir is not an absolute path of at most 4096 bytes without a NUL"},
    };
    for (const auto& [change, reason] : rows) {
        GuardIde ide = sample_ide();
        change(ide);
        const Status checked = check_guard_ide(ide);
        ASSERT_FALSE(checked) << reason;
        EXPECT_EQ(checked.error().message,
                  std::string("Refused the guard's call Register: ") + reason);
        if (std::string(reason).find("_dir ") != std::string::npos) {
            // A folder goes as it is, so the guard refuses it too.
            GuardCall call = sample_call(GuardMethod::Register);
            call.ide = ide;
            const GuardVariant arguments = guard_call_arguments(call);
            const RegisterFds register_fds;
            g_autoptr(GUnixFDList) fds = register_fds.list();
            EXPECT_EQ(parse_guard_call("Register", arguments.get(), fds).error().message,
                      checked.error().message);
        }
    }
    GuardIde ide = sample_ide();
    ide.maps = std::string(kGuardMapsLimit, '\n');
    EXPECT_TRUE(check_guard_ide(ide));
    // The builder makes the texts fit and cuts the maps, so what it builds is never refused.
    GuardCall call = sample_call(GuardMethod::Register);
    call.ide.display = std::string(257, 'x');
    call.ide.desktop = "GNOME\xff";
    call.ide.maps = std::string(kGuardMapsLimit + 1, '\n');
    const GuardVariant arguments = guard_call_arguments(call);
    const RegisterFds register_fds;
    g_autoptr(GUnixFDList) fds = register_fds.list();
    const Result<GuardCall> parsed = parse_guard_call("Register", arguments.get(), fds);
    ASSERT_TRUE(parsed) << parsed.error().message;
    EXPECT_EQ(parsed.value().ide.display, std::string(256, 'x'));
    EXPECT_EQ(parsed.value().ide.desktop, "GNOME\xef\xbf\xbd");
    EXPECT_EQ(parsed.value().ide.maps.size(), kGuardMapsLimit);
}

// Arguments made by `make` (floating) for `method`, and the REASON the parser gives.
struct ShapeRow {
    const char* method;
    std::function<GVariant*()> make;
    const char* reason;
};

GVariant* ide_without(const char* key, GVariant* instead = nullptr) {
    const GuardVariant made = guard_call_arguments(sample_call(GuardMethod::Register));
    g_autoptr(GVariant) dictionary = g_variant_get_child_value(made.get(), 0);
    GVariantBuilder builder;
    g_variant_builder_init(&builder, G_VARIANT_TYPE_VARDICT);
    GVariantIter iter;
    g_variant_iter_init(&iter, dictionary);
    const char* name = nullptr;
    GVariant* value = nullptr;
    while (g_variant_iter_next(&iter, "{&sv}", &name, &value)) {
        if (std::string(name) != key) {
            g_variant_builder_add(&builder, "{sv}", name, value);
        } else if (instead != nullptr) {
            g_variant_builder_add(&builder, "{sv}", name, instead);
        }
        g_variant_unref(value);
    }
    return g_variant_new("(a{sv})", &builder);
}

GVariant* container_with(const char* key, GVariant* value) {
    const GuardVariant made = guard_call_arguments(sample_call(GuardMethod::ContainerOpened));
    g_autoptr(GVariant) dictionary = g_variant_get_child_value(made.get(), 1);
    GVariantBuilder builder;
    g_variant_builder_init(&builder, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&builder, "{sv}", key, value); // the first of a key counts
    GVariantIter iter;
    g_variant_iter_init(&iter, dictionary);
    GVariant* entry = nullptr;
    while ((entry = g_variant_iter_next_value(&iter)) != nullptr) {
        g_variant_builder_add_value(&builder, entry);
        g_variant_unref(entry);
    }
    return g_variant_new("(sa{sv})", "ide-1", &builder);
}

TEST(GuardProtocolTest, RefusesArgumentsOfAnotherShape) {
    const std::string long_id(257, 'i');
    const ShapeRow rows[] = {
        {"Frobnicate", [] { return g_variant_new("()"); }, ""},
        {"Activity", [] { return g_variant_new("(u)", 1u); }, "its arguments are not of type (s)"},
        {"Activity", [] { return static_cast<GVariant*>(nullptr); },
         "its arguments are not of type (s)"},
        {"Ping", [] { return g_variant_new("(s)", "ide-1"); }, "its arguments are not of type ()"},
        {"SetWork", [] { return g_variant_new("(ss)", "ide-1", "yes"); },
         "its arguments are not of type (sb)"},
        {"Activity", [] { return g_variant_new("(s)", ""); },
         "its id is empty or longer than 256 bytes"},
        {"Unregister", [&] { return g_variant_new("(s)", long_id.c_str()); },
         "its id is empty or longer than 256 bytes"},
        {"ContainerClosed", [] { return g_variant_new("(ss)", "ide-1", "0F3A7C1E"); },
         "its digits are not a container's digits"},
        {"Register", [] { return ide_without("pid"); }, "its key pid is missing or not of type u"},
        {"Register", [] { return ide_without("pid", g_variant_new_string("4242")); },
         "its key pid is missing or not of type u"},
        {"Register", [] { return ide_without("display", g_variant_new_uint32(0)); },
         "its key display is missing or not of type s"},
        {"Register", [] { return ide_without("maps", g_variant_new_string("")); },
         "its key maps is missing or not of type ay"},
        {"Register", [] { return ide_without("wayland_display"); },
         "its key wayland_display is missing or not of type s"},
        {"Register", [] { return ide_without("state_dir"); },
         "its key state_dir is missing or not of type ay"},
        {"Register", [] { return ide_without("config_dir", g_variant_new_string("/c")); },
         "its key config_dir is missing or not of type ay"},
        {"ContainerOpened", [] { return container_with("loop", g_variant_new_string("/x")); },
         "its key loop is missing or not of type o"},
        {"ContainerOpened", [] { return container_with("device", g_variant_new_uint32(1)); },
         "its key device is missing or not of type t"},
        {"ContainerOpened", [] { return container_with("file", g_variant_new_bytestring("/a")); },
         "its file is not an absolute path of at most 4096 bytes without a NUL"},
        {"ContainerOpened", [] { return container_with("mount", g_variant_new_string("/m")); },
         "its key mount is missing or not of type ay"},
    };
    for (const ShapeRow& row : rows) {
        GVariant* made = row.make();
        const GuardVariant arguments(made != nullptr ? g_variant_ref_sink(made) : nullptr);
        const Result<GuardCall> parsed = parse_guard_call(row.method, arguments.get(), nullptr);
        ASSERT_FALSE(parsed) << row.method << ": " << row.reason;
        const std::string expected =
            *row.reason == '\0'
                ? "Refused a call to the guard: it is not one of the guard's methods"
                : std::string("Refused the guard's call ") + row.method + ": " + row.reason;
        EXPECT_EQ(parsed.error().message, expected);
    }
    // A key it does not know is passed over.
    const GuardVariant more(g_variant_ref_sink(ide_without("later", g_variant_new_string("x"))));
    EXPECT_EQ(parse_guard_call("Register", more.get(), nullptr).error().message,
              "Refused the guard's call Register: it carries 0 descriptors, not 2");
}

// `dictionary` (an a{sv}) with `fillers` entries of no key the guard knows put before its own.
GVariant* padded(GVariant* dictionary, std::size_t fillers, std::size_t filler_size = 1) {
    GVariantBuilder builder;
    g_variant_builder_init(&builder, G_VARIANT_TYPE_VARDICT);
    const std::string bytes(filler_size, 'x');
    for (std::size_t i = 0; i < fillers; ++i) {
        g_variant_builder_add(&builder, "{sv}", ("filler" + std::to_string(i)).c_str(),
                              g_variant_new_bytestring(bytes.c_str()));
    }
    GVariantIter iter;
    g_variant_iter_init(&iter, dictionary);
    const char* key = nullptr;
    GVariant* value = nullptr;
    while (g_variant_iter_next(&iter, "{&sv}", &key, &value)) {
        g_variant_builder_add(&builder, "{sv}", key, value);
        g_variant_unref(value);
    }
    return g_variant_builder_end(&builder);
}

TEST(GuardProtocolTest, RefusesTooManyEntriesOrTooLargeArgumentsBeforeLookingAnythingUp) {
    const RegisterFds register_fds;
    const GuardVariant ide = guard_call_arguments(sample_call(GuardMethod::Register));
    const GuardVariant container = guard_call_arguments(sample_call(GuardMethod::ContainerOpened));
    g_autoptr(GVariant) ide_dict = g_variant_get_child_value(ide.get(), 0);
    g_autoptr(GVariant) container_dict = g_variant_get_child_value(container.get(), 1);
    const std::size_t ide_keys = g_variant_n_children(ide_dict);
    const std::size_t container_keys = g_variant_n_children(container_dict);
    // The refusal's words, or "accepted".
    const auto words = [](const vermilion::Result<vermilion::GuardCall>& parsed) {
        return parsed ? std::string("accepted") : parsed.error().message;
    };
    const auto register_with = [&](GVariant* dictionary) {
        g_autoptr(GUnixFDList) fds = register_fds.list();
        const GuardVariant arguments(g_variant_ref_sink(g_variant_new_tuple(&dictionary, 1)));
        return words(parse_guard_call("Register", arguments.get(), fds));
    };
    const auto opened_with = [&](GVariant* dictionary) {
        GVariant* items[] = {
            g_variant_new_string(sample_call(GuardMethod::ContainerOpened).id.c_str()), dictionary};
        const GuardVariant arguments(g_variant_ref_sink(g_variant_new_tuple(items, 2)));
        return words(parse_guard_call("ContainerOpened", arguments.get(), nullptr));
    };
    const std::string many = std::string("it has more than ") +
                             std::to_string(vermilion::kGuardDictionaryEntries) + " entries";
    EXPECT_EQ(register_with(padded(ide_dict, vermilion::kGuardDictionaryEntries - ide_keys)),
              "accepted");
    EXPECT_EQ(register_with(padded(ide_dict, vermilion::kGuardDictionaryEntries - ide_keys + 1)),
              "Refused the guard's call Register: " + many);
    const std::size_t room = vermilion::kGuardDictionaryEntries - container_keys;
    EXPECT_EQ(opened_with(padded(container_dict, room)), "accepted");
    EXPECT_EQ(opened_with(padded(container_dict, room + 1)),
              "Refused the guard's call ContainerOpened: " + many);
    // Twenty thousand entries, the keys last: refused at once, never walked key by key.
    GVariant* huge = g_variant_ref_sink(padded(ide_dict, 20000));
    const gint64 before = g_get_monotonic_time();
    const auto refused = register_with(huge);
    EXPECT_LT(g_get_monotonic_time() - before, 50 * 1000);
    EXPECT_EQ(refused, "Refused the guard's call Register: " + many);
    g_variant_unref(huge);
    EXPECT_EQ(register_with(padded(ide_dict, 1, vermilion::kGuardArgumentsLimit)),
              "Refused the guard's call Register: its arguments are too large");
}

TEST(GuardProtocolTest, RefusesSignalsThatBreakItsRules) {
    const std::string long_text(257, 't');
    const ShapeRow rows[] = {
        {"Frobnicated", [] { return g_variant_new("(s)", "ide-1"); }, ""},
        {"Countdown", [] { return g_variant_new("(s)", "ide-1"); },
         "its arguments are not of type (suas)"},
        {"Cover", [] { return static_cast<GVariant*>(nullptr); },
         "its arguments are not of type (s)"},
        {"Cover", [] { return g_variant_new("(s)", ""); },
         "its id is empty or longer than 256 bytes"},
        {"Countdown",
         [&] {
             const char* names[] = {"make", long_text.c_str(), nullptr};
             return g_variant_new("(su^as)", "ide-1", 30u, names);
         },
         "a program's name is not text of at most 256 bytes"},
        {"LockNow", [] { return g_variant_new("(ssu)", "ide-1", "nap", 1u); },
         "its reason is not one the IDE knows"},
        {"LockNow", [] { return g_variant_new("(ssu)", "ide-1", "Idle", 1u); },
         "its reason is not one the IDE knows"},
        {"Locked", [] { return g_variant_new("(ssbs)", "ide-1", "0f3a7c1", TRUE, ""); },
         "its digits are not a container's digits"},
        {"Locked",
         [&] { return g_variant_new("(ssbs)", "ide-1", "0f3a7c1e", FALSE, long_text.c_str()); },
         "its message is not text of at most 256 bytes"},
    };
    for (const ShapeRow& row : rows) {
        GVariant* made = row.make();
        const GuardVariant arguments(made != nullptr ? g_variant_ref_sink(made) : nullptr);
        const Result<GuardSignal> parsed = parse_guard_signal(row.method, arguments.get());
        ASSERT_FALSE(parsed) << row.method << ": " << row.reason;
        const std::string expected =
            *row.reason == '\0'
                ? "Refused a signal of the guard: it is not one of the guard's signals"
                : std::string("Refused the guard's signal ") + row.method + ": " + row.reason;
        EXPECT_EQ(parsed.error().message, expected);
    }
}

// Register's key kde_idle_notice: true only when the IDE says true; left out or of another type,
// false, and the registration is not refused for it.
TEST(GuardProtocolTest, ReadsTheKdeIdleNoticeAsTrueOnlyWhenItSaysSo) {
    GuardCall call = sample_call(GuardMethod::Register);
    call.ide.kde_idle_notice = true;
    const GuardVariant told = guard_call_arguments(call);
    const std::pair<GVariant*, bool> rows[] = {
        {g_variant_ref(told.get()), true},
        {ide_without("kde_idle_notice", g_variant_new_boolean(FALSE)), false},
        {ide_without("kde_idle_notice"), false},
        {ide_without("kde_idle_notice", g_variant_new_string("true")), false},
    };
    for (const auto& [made, notice] : rows) {
        const GuardVariant arguments(g_variant_ref_sink(made));
        const RegisterFds register_fds;
        g_autoptr(GUnixFDList) fds = register_fds.list();
        const Result<GuardCall> parsed = parse_guard_call("Register", arguments.get(), fds);
        ASSERT_TRUE(parsed) << parsed.error().message;
        EXPECT_EQ(parsed.value().ide.kde_idle_notice, notice);
    }
}

} // namespace
} // namespace vermilion
