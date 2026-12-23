// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the guard's messages: their types against the interface, read back as they were built,
// Register's descriptors taken as copies, the answers, and texts made fit.

#include "project/guard_protocol.h"

#include <fcntl.h>
#include <gio/gio.h>
#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <climits>
#include <string>

#include "guard_test_values.h"

namespace vermilion {
namespace {

using guard_test::fd_list;
using guard_test::open_descriptors;
using guard_test::RegisterFds;
using guard_test::sample_call;
using guard_test::sample_container;

std::string printed(GVariant* value) {
    g_autofree char* text = g_variant_print(value, TRUE);
    return text;
}

GuardSignal sample_signal(GuardSignalKind kind) {
    GuardSignal signal;
    signal.kind = kind;
    signal.id = "ide-1";
    signal.seconds = 30;
    signal.programs = {"make", "thunar"};
    signal.reason = GuardLockReason::WorkLimit;
    signal.serial = 9;
    signal.digits = "0f3a7c1e";
    signal.locked = true;
    signal.message = "a program Vermilion cannot see is still using a file in it";
    return signal;
}

constexpr GuardMethod kMethods[] = {
    GuardMethod::Register, GuardMethod::ContainerOpened, GuardMethod::ContainerClosed,
    GuardMethod::Activity, GuardMethod::SetWork,         GuardMethod::Answer,
    GuardMethod::Ping,     GuardMethod::Unregister};
constexpr GuardSignalKind kSignals[] = {
    GuardSignalKind::Countdown, GuardSignalKind::CountdownCancelled, GuardSignalKind::LockNow,
    GuardSignalKind::Locked, GuardSignalKind::Cover};

// "(" and the types of `args` joined, and ")".
std::string signature(GDBusArgInfo** args) {
    std::string type = "(";
    for (; args != nullptr && *args != nullptr; ++args) {
        type += (*args)->signature;
    }
    return type + ")";
}

TEST(GuardProtocolTest, MessagesHaveTheTypesOfTheInterface) {
    g_autoptr(GError) error = nullptr;
    GDBusNodeInfo* node = g_dbus_node_info_new_for_xml(kGuardIntrospection, &error);
    ASSERT_NE(node, nullptr) << error->message;
    GDBusInterfaceInfo* interface = g_dbus_node_info_lookup_interface(node, kGuardInterface);
    ASSERT_NE(interface, nullptr);
    for (const GuardMethod method : kMethods) {
        GDBusMethodInfo* info =
            g_dbus_interface_info_lookup_method(interface, guard_method_name(method));
        ASSERT_NE(info, nullptr) << guard_method_name(method);
        const GuardVariant arguments = guard_call_arguments(sample_call(method));
        EXPECT_EQ(g_variant_get_type_string(arguments.get()), signature(info->in_args))
            << guard_method_name(method);
    }
    for (const GuardSignalKind kind : kSignals) {
        GDBusSignalInfo* info =
            g_dbus_interface_info_lookup_signal(interface, guard_signal_name(kind));
        ASSERT_NE(info, nullptr) << guard_signal_name(kind);
        const GuardVariant arguments = guard_signal_arguments(sample_signal(kind));
        EXPECT_EQ(g_variant_get_type_string(arguments.get()), signature(info->args));
    }
    const auto out = [&](const char* name) {
        return signature(g_dbus_interface_info_lookup_method(interface, name)->out_args);
    };
    EXPECT_EQ(g_variant_get_type_string(guard_register_answer("ide-1").get()), out("Register"));
    EXPECT_EQ(g_variant_get_type_string(guard_ping_answer().get()), out("Ping"));
    EXPECT_EQ(g_dbus_interface_info_lookup_method(interface, "Frobnicate"), nullptr);
    g_dbus_node_info_unref(node);
}

TEST(GuardProtocolTest, CallsAreReadBackAsTheyWereBuilt) {
    const RegisterFds register_fds;
    for (const GuardMethod method : kMethods) {
        const GuardCall sample = sample_call(method);
        const GuardVariant arguments = guard_call_arguments(sample);
        g_autoptr(GUnixFDList) fds =
            method == GuardMethod::Register ? register_fds.list() : nullptr;
        const Result<GuardCall> parsed =
            parse_guard_call(guard_method_name(method), arguments.get(), fds);
        ASSERT_TRUE(parsed) << parsed.error().message;
        EXPECT_EQ(parsed.value().method, method);
        EXPECT_EQ(parsed.value().id, sample.id);
        EXPECT_EQ(printed(guard_call_arguments(parsed.value()).get()), printed(arguments.get()));
    }
    const GuardVariant opened = guard_call_arguments(sample_call(GuardMethod::ContainerOpened));
    const GuardContainer read =
        parse_guard_call("ContainerOpened", opened.get(), nullptr).value().container;
    EXPECT_EQ(read.file, sample_container().file);
    EXPECT_EQ(read.inode, sample_container().inode);
    EXPECT_EQ(read.filesystem, sample_container().filesystem);
    EXPECT_EQ(read.fs_uuid, sample_container().fs_uuid);
}

TEST(GuardProtocolTest, RegisterTakesCopiesOfTheCrashPipeAndTheExecutable) {
    const RegisterFds register_fds;
    const int read_end = register_fds.read_end.get();
    const int write_end = register_fds.write_end.get();
    const int exe = register_fds.exe.get();
    const GuardFd file(::open("/proc/self/exe", O_RDONLY | O_CLOEXEC));
    // A named FIFO, as one inside a drive would be: fstat() calls it a FIFO, yet it is refused.
    g_autofree char* folder = g_dir_make_tmp("vermilion-guard-XXXXXX", nullptr);
    ASSERT_NE(folder, nullptr);
    const std::string fifo = std::string(folder) + "/fifo";
    ASSERT_EQ(::mkfifo(fifo.c_str(), 0600), 0);
    const GuardFd named(::open(fifo.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC));
    ASSERT_EQ(::unlink(fifo.c_str()), 0);
    ASSERT_EQ(::rmdir(folder), 0);
    ASSERT_GE(named.get(), 0);
    const GuardVariant arguments = guard_call_arguments(sample_call(GuardMethod::Register));
    struct Row {
        std::vector<int> fds;
        bool null_list;
        const char* reason;
    };
    const Row rows[] = {
        {{}, true, "it carries 0 descriptors, not 2"},
        {{}, false, "it carries 0 descriptors, not 2"},
        {{read_end}, false, "it carries 1 descriptors, not 2"},
        {{read_end, exe, exe}, false, "it carries 3 descriptors, not 2"},
        {{file.get(), exe}, false, "its first descriptor is not the read end of a pipe"},
        {{write_end, exe}, false, "its first descriptor is not the read end of a pipe"},
        {{named.get(), exe}, false, "its first descriptor is not the read end of a pipe"},
    };
    const int before = open_descriptors();
    for (const Row& row : rows) {
        GUnixFDList* fds = row.null_list ? nullptr : g_unix_fd_list_new();
        for (const int fd : row.fds) {
            g_unix_fd_list_append(fds, fd, nullptr);
        }
        const Result<GuardCall> parsed = parse_guard_call("Register", arguments.get(), fds);
        ASSERT_FALSE(parsed);
        EXPECT_EQ(parsed.error().message,
                  std::string("Refused the guard's call Register: ") + row.reason);
        g_clear_object(&fds);
        EXPECT_EQ(open_descriptors(), before) << row.reason;
    }
    struct stat pipe_st {
    }, exe_st{}, got{};
    ASSERT_EQ(::fstat(read_end, &pipe_st), 0);
    ASSERT_EQ(::fstat(exe, &exe_st), 0);
    {
        g_autoptr(GUnixFDList) fds = register_fds.list();
        const Result<GuardCall> parsed = parse_guard_call("Register", arguments.get(), fds);
        ASSERT_TRUE(parsed) << parsed.error().message;
        ASSERT_EQ(::fstat(parsed.value().crash_pipe.get(), &got), 0);
        EXPECT_EQ(got.st_ino, pipe_st.st_ino);
        ASSERT_EQ(::fstat(parsed.value().executable.get(), &got), 0);
        EXPECT_EQ(got.st_ino, exe_st.st_ino);
        EXPECT_NE(parsed.value().crash_pipe.get(), read_end); // a copy of its own
    }
    EXPECT_EQ(open_descriptors(), before);
    g_autoptr(GUnixFDList) one = fd_list({read_end});
    const GuardVariant closed = guard_call_arguments(sample_call(GuardMethod::ContainerClosed));
    EXPECT_EQ(parse_guard_call("ContainerClosed", closed.get(), one).error().message,
              "Refused the guard's call ContainerClosed: it carries descriptors");
}

TEST(GuardProtocolTest, ADescriptorThatCannotBeCopiedIsRefusedInItsOwnWords) {
    const RegisterFds register_fds;
    const GuardVariant arguments = guard_call_arguments(sample_call(GuardMethod::Register));
    const std::string refused = std::string("Refused the guard's call Register: its descriptors "
                                            "could not be copied: ") +
                                g_strerror(EBADF);
    // INT_MAX is no descriptor's number (the kernel's limit stays below it), so a copy of it
    // fails as a copy fails when no number is left. The list never closes it: the test takes its
    // descriptors back and closes the real one itself.
    const int before = open_descriptors();
    for (const int real : {register_fds.exe.get(), register_fds.read_end.get()}) {
        const bool first = real == register_fds.exe.get();
        int list[] = {first ? INT_MAX : ::dup(real), first ? ::dup(real) : INT_MAX};
        GUnixFDList* fds = g_unix_fd_list_new_from_array(list, 2);
        const Result<GuardCall> parsed = parse_guard_call("Register", arguments.get(), fds);
        EXPECT_EQ(parsed ? std::string() : parsed.error().message, refused);
        g_autofree gint* taken = g_unix_fd_list_steal_fds(fds, nullptr);
        ::close(taken[first ? 1 : 0]);
        g_object_unref(fds);
    }
    EXPECT_EQ(open_descriptors(), before);
}

TEST(GuardProtocolTest, SignalsAreReadBackAsTheyWereBuilt) {
    for (const GuardSignalKind kind : kSignals) {
        const GuardVariant arguments = guard_signal_arguments(sample_signal(kind));
        const Result<GuardSignal> parsed =
            parse_guard_signal(guard_signal_name(kind), arguments.get());
        ASSERT_TRUE(parsed) << parsed.error().message;
        EXPECT_EQ(parsed.value().kind, kind);
        EXPECT_EQ(printed(guard_signal_arguments(parsed.value()).get()), printed(arguments.get()));
    }
    const char* words[] = {"idle", "sleep", "shutdown", "logout", "work-limit"};
    for (int i = 0; i < 5; ++i) {
        GuardSignal signal = sample_signal(GuardSignalKind::LockNow);
        signal.reason = static_cast<GuardLockReason>(i);
        EXPECT_STREQ(guard_lock_reason_name(signal.reason), words[i]);
        const GuardVariant arguments = guard_signal_arguments(signal);
        EXPECT_EQ(parse_guard_signal("LockNow", arguments.get()).value().reason, signal.reason);
    }
    GuardSignal countdown = sample_signal(GuardSignalKind::Countdown);
    countdown.programs = {std::string("bad\xff\0name", 9), std::string(300, 'p')};
    const GuardVariant arguments = guard_signal_arguments(countdown);
    const GuardSignal read = parse_guard_signal("Countdown", arguments.get()).value();
    EXPECT_EQ(read.programs[0], "bad\xef\xbf\xbd\xef\xbf\xbdname");
    EXPECT_EQ(read.programs[1], std::string(kGuardTextLimit, 'p'));
}

TEST(GuardProtocolTest, ReadsTheAnswersOfRegisterAndPing) {
    EXPECT_EQ(parse_register_answer(guard_register_answer("ide-7").get()).value(), "ide-7");
    EXPECT_EQ(parse_ping_answer(guard_ping_answer().get()).value(), kGuardProtocolVersion);
    const GuardVariant empty(g_variant_ref_sink(g_variant_new("(s)", "")));
    const GuardVariant number(g_variant_ref_sink(g_variant_new("(u)", 1u)));
    const GuardVariant text(g_variant_ref_sink(g_variant_new("(s)", "1")));
    EXPECT_EQ(parse_register_answer(empty.get()).error().message,
              "Refused the guard's answer to Register: its id is empty or longer than 256 bytes");
    EXPECT_EQ(parse_register_answer(number.get()).error().message,
              "Refused the guard's answer to Register: it is not of type (s)");
    EXPECT_EQ(parse_register_answer(nullptr).error().message,
              "Refused the guard's answer to Register: it is not of type (s)");
    EXPECT_EQ(parse_ping_answer(text.get()).error().message,
              "Refused the guard's answer to Ping: it is not of type (u)");
}

TEST(GuardProtocolTest, MakesTextValidUtf8OfAtMost256Bytes) {
    const std::pair<std::string, std::string> rows[] = {
        {"", ""},
        {"make", "make"},
        {std::string("a\0b\xff", 4), "a\xef\xbf\xbd"
                                     "b\xef\xbf\xbd"},
        {std::string(300, 'a'), std::string(256, 'a')},
        {std::string(254, 'a') + "\xc3\xa9", std::string(254, 'a') + "\xc3\xa9"},
        {std::string(255, 'a') + "\xc3\xa9", std::string(255, 'a')},
        {std::string(254, 'a') + "\xe2\x82\xac", std::string(254, 'a')},
    };
    for (const auto& [in, out] : rows) {
        EXPECT_EQ(guard_text(in), out);
        EXPECT_TRUE(is_guard_text(guard_text(in)));
    }
    EXPECT_TRUE(is_guard_text(std::string(256, 'a')));
    EXPECT_FALSE(is_guard_text(std::string(257, 'a')));
    EXPECT_FALSE(is_guard_text("\xff"));
    EXPECT_FALSE(is_guard_text(std::string("a\0", 2)));
}

} // namespace
} // namespace vermilion
