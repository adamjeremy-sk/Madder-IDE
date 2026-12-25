// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the udisks client against the fake udisks on a private bus: each call's arguments and
// options, the answers, properties and lookups read, udisks' errors sorted, no udisks at all,
// calls from a worker thread while the main thread runs its loop, and the fake's loops going as
// the lab found the real ones do.

#include <fcntl.h>
#include <gio/gio.h>
#include <gtest/gtest.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "fake_udisks.h"
#include "project/luks_tool.h"
#include "project/udisks_client.h"
#include "project_test_util.h"

namespace {

using fake_udisks::bytes_of;
using fake_udisks::FakeUdisks;
using fake_udisks::kBlocks;
using fake_udisks::kPassphrase;
using vermilion::UdisksClient;
using vermilion::UdisksFailure;
using vermilion::UdisksResult;

const std::string kLoop = kBlocks + "loop0";
const std::string kClear = kBlocks + "dm_2d0";
const std::string kNoAsk = "{'auth.no_user_interaction': <true>}";
const std::string kFailed = "org.freedesktop.UDisks2.Error.Failed";
const std::string kUuid = "0f3a7c1e-5b2d-4c8e-9a1f-3d6b8e2c4a70";

// The value of `result`, or a failure of the test and an empty value.
template <typename T>
T value_of(const UdisksResult<T>& result) {
    EXPECT_TRUE(result.is_ok()) << result.error().reason;
    return result.is_ok() ? result.value() : T();
}

class UdisksClientTest : public project_test::FolderTest {
protected:
    void SetUp() override {
        FolderTest::SetUp();
        fake_ = std::make_unique<FakeUdisks>();
        GDBusConnection* bus = fake_->connect();
        ASSERT_NE(bus, nullptr);
        client_.emplace(bus);
        g_object_unref(bus);
        make_file("c.madder", "a container");
        fd_ = ::open(at("c.madder").c_str(), O_RDWR | O_CLOEXEC);
        ASSERT_GE(fd_, 0);
    }

    void TearDown() override {
        ::close(fd_);
        client_.reset();
        fake_.reset();
        FolderTest::TearDown();
    }

    // Attaches c.madder and unlocks it: loop0 and dm_2d0.
    void open_container() {
        EXPECT_EQ(value_of(client_->loop_setup(fd_)), kLoop);
        EXPECT_EQ(value_of(client_->unlock(kLoop, kPassphrase)), kClear);
    }

    std::unique_ptr<FakeUdisks> fake_;
    std::optional<UdisksClient> client_;
    int fd_ = -1;
};

TEST_F(UdisksClientTest, EachCallGoesWithItsArgumentsAndNeverLetsPolkitAsk) {
    open_container();
    EXPECT_EQ(value_of(client_->id_uuid(kClear)), "");
    EXPECT_TRUE(client_->format_ext4(kClear, "0f3a7c1e", kUuid).is_ok());
    EXPECT_EQ(value_of(client_->id_uuid(kClear)), kUuid);
    EXPECT_TRUE(client_->set_label(kClear, "0f3a7c1e").is_ok());
    EXPECT_EQ(value_of(client_->mount(kClear)),
              "/run/media/" + std::string(g_get_user_name()) + "/0f3a7c1e");
    EXPECT_TRUE(client_->set_autoclear(kLoop, true).is_ok());
    EXPECT_TRUE(client_->resize_encrypted(kLoop, 0, kPassphrase).is_ok());
    EXPECT_TRUE(client_->resize_filesystem(kClear, 1073741824).is_ok());
    EXPECT_TRUE(client_->unmount(kClear).is_ok());
    EXPECT_TRUE(client_->lock(kLoop).is_ok());
    // With Autoclear the loop went at Lock: its object stays, empty, and refuses Delete.
    EXPECT_EQ(value_of(client_->backing_file(kLoop)), "");
    EXPECT_EQ(client_->delete_loop(kLoop).error().failure, UdisksFailure::NotAuthorized);
    const std::vector<std::vector<std::string>> expected = {
        {"/org/freedesktop/UDisks2/Manager", "Manager.LoopSetup",
         "(0, {'auth.no_user_interaction': <true>, 'no-part-scan': <true>})"},
        {kLoop, "Encrypted.Unlock", "('" + kPassphrase + "', " + kNoAsk + ")"},
        {kClear, "Block.Format",
         "('ext4', {'auth.no_user_interaction': <true>, 'take-ownership': <true>, "
         "'label': <'0f3a7c1e'>, 'uuid': <'" +
             kUuid + "'>})"},
        {kClear, "Filesystem.SetLabel", "('0f3a7c1e', " + kNoAsk + ")"},
        {kClear, "Filesystem.Mount", "(" + kNoAsk + ",)"},
        {kLoop, "Loop.SetAutoclear", "(true, " + kNoAsk + ")"},
        {kLoop, "Encrypted.Resize",
         "(0, {'auth.no_user_interaction': <true>, 'passphrase': <'" + kPassphrase + "'>})"},
        {kClear, "Filesystem.Resize", "(1073741824, " + kNoAsk + ")"},
        {kClear, "Filesystem.Unmount", "(" + kNoAsk + ",)"},
        {kLoop, "Encrypted.Lock", "(" + kNoAsk + ",)"},
        {kLoop, "Loop.Delete", "(" + kNoAsk + ",)"},
    };
    const std::vector<fake_udisks::Call> calls = fake_->calls();
    ASSERT_EQ(calls.size(), expected.size());
    for (std::size_t i = 0; i < calls.size(); ++i) {
        EXPECT_EQ(calls[i].object, expected[i][0]);
        EXPECT_EQ(calls[i].method, expected[i][1]);
        EXPECT_EQ(calls[i].arguments, expected[i][2]);
        EXPECT_TRUE(calls[i].no_interaction) << calls[i].method;
        EXPECT_FALSE(calls[i].interactive) << calls[i].method;
    }
    EXPECT_FALSE(fake_->has(kClear));
}

// udisks 2.12 attaches a file for an administrator alone: the call that it refuses is made once
// more, and the desktop may then ask for the password. No other call may.
TEST_F(UdisksClientTest, OnlyAnAttachThatAPasswordWouldAllowMayAskForIt) {
    const std::string can_obtain = "org.freedesktop.UDisks2.Error.NotAuthorizedCanObtain";
    fake_->fail_next("Manager.LoopSetup", can_obtain, "x");
    EXPECT_EQ(value_of(client_->loop_setup(fd_)), kLoop);
    fake_->fail_next("Encrypted.Unlock", can_obtain, "x");
    EXPECT_EQ(client_->unlock(kLoop, kPassphrase).error().failure, UdisksFailure::NotAuthorized);
    const std::vector<fake_udisks::Call> calls = fake_->calls();
    ASSERT_EQ(calls.size(), 3u);
    EXPECT_TRUE(calls[0].no_interaction);
    EXPECT_FALSE(calls[1].no_interaction);
    EXPECT_EQ(calls[1].method, "Manager.LoopSetup");
    EXPECT_EQ(calls[1].arguments, "(0, {'no-part-scan': <true>})");
    EXPECT_TRUE(calls[2].no_interaction);
}

TEST_F(UdisksClientTest, AnAttachThatIsRefusedOutrightIsNotAskedAgain) {
    for (const char* name : {"NotAuthorized", "NotAuthorizedDismissed", "Failed"}) {
        fake_->fail_next("Manager.LoopSetup", std::string("org.freedesktop.UDisks2.Error.") + name,
                         "x");
        EXPECT_FALSE(client_->loop_setup(fd_).is_ok()) << name;
    }
    EXPECT_EQ(fake_->calls().size(), 3u);
}

// As GLib 2.80 printed a call's argument with G_DBUS_DEBUG set to each value (gdbus call, checked
// on the night of fix A8).
TEST(DbusDebug, TheValuesThatPrintAMessageAreTold) {
    for (const char* prints : {"message", "MESSAGE", "payload", "all", "call:message",
                               "call,payload", "all,message", "all,payload"}) {
        EXPECT_TRUE(vermilion::dbus_debug_prints_messages(prints)) << prints;
    }
    for (const char* quiet :
         {"call", "signal,return,emission", "all,message,payload", "help", "", "messages"}) {
        EXPECT_FALSE(vermilion::dbus_debug_prints_messages(quiet)) << quiet;
    }
    EXPECT_FALSE(vermilion::dbus_debug_prints_messages(nullptr));
}

TEST_F(UdisksClientTest, TheFakeDetachesLoopsAsTheLabFoundUdisksDoes) {
    // Autoclear set while nothing holds the loop open: it goes at once, and Unlock fails.
    ASSERT_EQ(value_of(client_->loop_setup(fd_)), kLoop);
    ASSERT_TRUE(client_->set_autoclear(kLoop, true).is_ok());
    EXPECT_EQ(value_of(client_->backing_file(kLoop)), "");
    EXPECT_EQ(client_->unlock(kLoop, kPassphrase).error().failure, UdisksFailure::Other);
    // Delete while unlocked only marks it; it goes at Lock.
    const std::string loop = value_of(client_->loop_setup(fd_));
    ASSERT_TRUE(client_->unlock(loop, kPassphrase).is_ok());
    ASSERT_TRUE(client_->delete_loop(loop).is_ok());
    EXPECT_EQ(value_of(client_->backing_file(loop)), at("c.madder"));
    ASSERT_TRUE(client_->lock(loop).is_ok());
    EXPECT_EQ(value_of(client_->backing_file(loop)), "");
    // Without Autoclear the loop stays after Lock until Delete.
    const std::string kept = value_of(client_->loop_setup(fd_));
    ASSERT_TRUE(client_->unlock(kept, kPassphrase).is_ok());
    ASSERT_TRUE(client_->lock(kept).is_ok());
    EXPECT_EQ(value_of(client_->backing_file(kept)), at("c.madder"));
    ASSERT_TRUE(client_->delete_loop(kept).is_ok());
    EXPECT_FALSE(fake_->has(kept));
}

TEST_F(UdisksClientTest, PropertiesAndLookupsAreRead) {
    open_container();
    const std::string point = "/media/someone/0f3a7c1e";
    fake_udisks::Script script;
    script.mount_point = point;
    fake_->set_script(script);
    EXPECT_EQ(value_of(client_->mount(kClear)), point);
    struct stat ours = {};
    struct stat theirs = {};
    ASSERT_EQ(::fstat(fd_, &ours), 0);
    ASSERT_EQ(::fstat(fake_->received_fd(), &theirs), 0);
    EXPECT_EQ(theirs.st_ino, ours.st_ino);
    EXPECT_EQ(theirs.st_dev, ours.st_dev);
    EXPECT_EQ(value_of(client_->id_type(kClear)), "ext4");
    EXPECT_EQ(value_of(client_->id_type(kLoop)), "crypto_LUKS");
    EXPECT_EQ(value_of(client_->device_number(kClear)), makedev(252, 0));
    EXPECT_EQ(value_of(client_->device(kClear)), "/dev/dm-0");
    EXPECT_EQ(value_of(client_->backing_file(kLoop)), at("c.madder"));
    EXPECT_EQ(value_of(client_->mount_points(kClear)), std::vector<std::string>{point});
    const std::string again = fake_->add_loop(bytes_of(at("c.madder")));
    fake_->add_loop(bytes_of(at("c.madder") + ".old")); // another file, named alike
    fake_->add_loop(at("c.madder"));                    // without its NUL: not one path
    EXPECT_EQ(value_of(client_->loops_with_backing_file(at("c.madder"))),
              (std::vector<std::string>{kLoop, again}));
    EXPECT_TRUE(value_of(client_->loops_with_backing_file(at("none.madder"))).empty());
    EXPECT_EQ(value_of(client_->cleartext_of(kLoop)), kClear);
    EXPECT_EQ(value_of(client_->cleartext_of(again)), std::nullopt);
    // The fake refuses to lock a mounted device, as udisks does (Failed, the device "busy").
    const vermilion::UdisksStatus locked = client_->lock(kLoop);
    EXPECT_EQ(locked.error().failure, UdisksFailure::Busy);
    EXPECT_EQ(locked.error().reason, vermilion::kUdisksBusyReason);
    ASSERT_TRUE(client_->unmount(kClear).is_ok());
    ASSERT_TRUE(client_->lock(kLoop).is_ok());
    EXPECT_EQ(value_of(client_->cleartext_of(kLoop)), std::nullopt);
}

TEST_F(UdisksClientTest, ByteStringsMustEndInTheirOneNul) {
    open_container();
    const std::vector<std::pair<std::string, std::optional<std::string>>> cases = {
        {bytes_of("/home/a/c.madder"), "/home/a/c.madder"},
        {bytes_of(""), ""},
        {"", std::nullopt},
        {"/home/a/c.madder", std::nullopt},
        {std::string("/home/a\0/c.madder\0", 15), std::nullopt},
    };
    for (const auto& [bytes, path] : cases) {
        const auto array = [&] {
            return g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, bytes.data(), bytes.size(), 1);
        };
        fake_->set_property(kLoop, "Loop", "BackingFile", array());
        fake_->set_property(kClear, "Block", "Device", array());
        GVariant* points[] = {array()};
        fake_->set_property(kClear, "Filesystem", "MountPoints",
                            g_variant_new_array(G_VARIANT_TYPE_BYTESTRING, points, 1));
        const auto backing = client_->backing_file(kLoop);
        const auto device = client_->device(kClear);
        const auto mounted = client_->mount_points(kClear);
        EXPECT_EQ(backing.is_ok(), path.has_value()) << bytes;
        EXPECT_EQ(device.is_ok(), path.has_value()) << bytes;
        EXPECT_EQ(mounted.is_ok(), path.has_value()) << bytes;
        if (path) {
            EXPECT_EQ(backing.value(), *path);
            EXPECT_EQ(device.value(), *path);
            EXPECT_EQ(mounted.value(), std::vector<std::string>{*path});
            EXPECT_EQ(value_of(client_->loops_with_backing_file(*path)),
                      std::vector<std::string>{kLoop});
        } else {
            EXPECT_EQ(backing.error().reason, vermilion::kUdisksAnswerReason);
            EXPECT_EQ(device.error().reason, vermilion::kUdisksAnswerReason);
            EXPECT_EQ(mounted.error().reason, vermilion::kUdisksAnswerReason);
            EXPECT_TRUE(value_of(client_->loops_with_backing_file("/home/a/c.madder")).empty());
        }
    }
    fake_->set_property(kClear, "Block", "IdType", g_variant_new_uint32(4));
    EXPECT_EQ(client_->id_type(kClear).error().reason, vermilion::kUdisksAnswerReason);
}

TEST_F(UdisksClientTest, UdisksErrorsAreSortedAndNeverRepeatThePassword) {
    struct Case {
        std::string name;
        std::string message;
        UdisksFailure failure;
        std::string reason;
    };
    const std::string udisks = "org.freedesktop.UDisks2.Error.";
    const std::string busy = "Error locking /dev/dm-0 (/dev/loop0): Failed to deactivate device: "
                             "Device or resource busy";
    const std::string unlock = "udisks' Unlock failed";
    const std::vector<Case> cases = {
        {kFailed, "Error unlocking /dev/loop0: Failed to activate device: Incorrect passphrase.",
         UdisksFailure::WrongPassword, vermilion::kLuksWrongKeyReason},
        {kFailed, "No key available to unlock device /dev/loop0", UdisksFailure::WrongPassword,
         vermilion::kLuksWrongKeyReason},
        {udisks + "NotAuthorized", "Not authorized to perform operation",
         UdisksFailure::NotAuthorized, vermilion::kUdisksNotAuthorizedReason},
        {udisks + "NotAuthorizedCanObtain", "Not authorized to perform operation",
         UdisksFailure::NotAuthorized, vermilion::kUdisksNotAuthorizedReason},
        {udisks + "NotAuthorizedDismissed", "Dismissed", UdisksFailure::NotAuthorized,
         vermilion::kUdisksDismissedReason},
        {udisks + "DeviceBusy", "Error unmounting /dev/dm-0: target is busy", UdisksFailure::Busy,
         vermilion::kUdisksBusyReason},
        {"org.freedesktop.DBus.Error.NameHasNoOwner", "No owner", UdisksFailure::NoUdisks,
         vermilion::kNoUdisksReason},
        {"org.freedesktop.DBus.Error.Spawn.ServiceNotFound", "Not found", UdisksFailure::NoUdisks,
         vermilion::kNoUdisksReason},
        {kFailed, busy, UdisksFailure::Other, unlock + ": " + busy},
        {udisks + "Cancelled", "Incorrect passphrase", UdisksFailure::Other,
         unlock + ": Incorrect passphrase"},
        {kFailed, "a\tb\nc \xc3\xa9" + std::string(250, 'x'), UdisksFailure::Other,
         unlock + ": a?b?c ??" + std::string(192, 'x')},
        {kFailed, "Error: '" + kPassphrase + "' is wrong", UdisksFailure::Other, unlock},
    };
    ASSERT_TRUE(client_->loop_setup(fd_).is_ok());
    for (const Case& c : cases) {
        fake_->fail_next("Encrypted.Unlock", c.name, c.message);
        const UdisksResult<std::string> unlocked = client_->unlock(kLoop, kPassphrase);
        ASSERT_FALSE(unlocked.is_ok()) << c.name;
        EXPECT_EQ(unlocked.error().failure, c.failure) << c.name << ": " << c.message;
        EXPECT_EQ(unlocked.error().reason, c.reason) << c.name;
    }
    // The fake's own answer to a wrong passphrase.
    const UdisksResult<std::string> wrong = client_->unlock(kLoop, "a wrong passphrase here");
    EXPECT_EQ(wrong.error().failure, UdisksFailure::WrongPassword);
}

TEST_F(UdisksClientTest, APasswordThatIsNotTextIsRefusedBeforeAnyCall) {
    ASSERT_TRUE(client_->loop_setup(fd_).is_ok());
    for (const std::string& bad :
         {std::string("\xff\xfe is not UTF-8"), std::string("a NUL\0 inside it", 16)}) {
        EXPECT_EQ(client_->unlock(kLoop, bad).error().reason, vermilion::kUdisksTextReason);
        EXPECT_EQ(client_->resize_encrypted(kLoop, 0, bad).error().reason,
                  vermilion::kUdisksTextReason);
    }
    EXPECT_EQ(fake_->calls().size(), 1u);
}

TEST_F(UdisksClientTest, WithoutUdisksEveryCallSaysSo) {
    fake_->drop_name();
    const auto attached = client_->loop_setup(fd_);
    EXPECT_EQ(attached.error().failure, UdisksFailure::NoUdisks);
    EXPECT_EQ(attached.error().reason, vermilion::kNoUdisksReason);
    EXPECT_EQ(client_->id_type(kLoop).error().failure, UdisksFailure::NoUdisks);
    EXPECT_EQ(client_->loops_with_backing_file("/a.madder").error().failure,
              UdisksFailure::NoUdisks);
}

// The system bus is reached at the first of its socket's places that exists, by a connection of
// its own, and never where DBUS_SYSTEM_BUS_ADDRESS says (here the fake's bus).
TEST_F(UdisksClientTest, TheSystemBusIsReachedOnlyAtItsFixedPlaces) {
    const std::string address = fake_->address(); // "unix:path=/tmp/dbus-...,guid=..."
    const std::string socket = address.substr(10, address.find(',') - 10);
    ASSERT_EQ(address.rfind("unix:path=", 0), 0u) << address;
    const char* was = g_getenv("DBUS_SYSTEM_BUS_ADDRESS");
    const std::optional<std::string> saved = was ? std::optional<std::string>(was) : std::nullopt;
    g_setenv("DBUS_SYSTEM_BUS_ADDRESS", address.c_str(), TRUE);
    const UdisksResult<UdisksClient> none = UdisksClient::system({at("run"), at("var/run")});
    UdisksResult<UdisksClient> found = UdisksClient::system({at("run"), socket});
    if (saved) {
        g_setenv("DBUS_SYSTEM_BUS_ADDRESS", saved->c_str(), TRUE);
    } else {
        g_unsetenv("DBUS_SYSTEM_BUS_ADDRESS");
    }
    EXPECT_EQ(none.error().failure, UdisksFailure::NoUdisks);
    EXPECT_EQ(none.error().reason, vermilion::kNoUdisksReason);
    ASSERT_TRUE(found.is_ok());
    EXPECT_EQ(value_of(found.value().loop_setup(fd_)), kLoop);
    EXPECT_EQ(vermilion::kSystemBusSockets,
              (std::vector<std::string>{"/run/dbus/system_bus_socket",
                                        "/var/run/dbus/system_bus_socket"}));
}

TEST_F(UdisksClientTest, AWorkerThreadCallsWhileTheMainThreadRunsItsLoop) {
    GMainLoop* loop = g_main_loop_new(nullptr, FALSE);
    std::atomic<bool> unlocked{false};
    std::thread worker([&] {
        const auto attached = client_->loop_setup(fd_);
        unlocked = attached.is_ok() && client_->unlock(attached.value(), kPassphrase).is_ok();
        g_idle_add(
            [](gpointer data) -> gboolean {
                g_main_loop_quit(static_cast<GMainLoop*>(data));
                return G_SOURCE_REMOVE;
            },
            loop);
    });
    g_main_loop_run(loop);
    worker.join();
    g_main_loop_unref(loop);
    EXPECT_TRUE(unlocked);
    EXPECT_TRUE(fake_->has(kClear));
}

} // namespace
