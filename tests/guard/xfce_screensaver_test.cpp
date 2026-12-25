// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the XFCE screensaver's watch against a fake xfce4-screensaver on a private bus: its
// state asked when it appears, followed while it runs, and not active once it has gone.

#include "apps/madder-guard/xfce_screensaver.h"
#include "private_bus.h"

#include <gio/gio.h>
#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include "test_loop.h"

namespace {

using guard_test::iterate_for;
using guard_test::iterate_until;
using madder::XfceScreenSaverWatch;

constexpr const char* kInterface = R"xml(<node>
  <interface name="org.xfce.ScreenSaver">
    <method name="GetActive"><arg type="b" direction="out"/></method>
    <signal name="ActiveChanged"><arg type="b"/></signal>
  </interface>
  <interface name="org.xfce.Xfconf">
    <method name="GetProperty">
      <arg type="s" direction="in"/><arg type="s" direction="in"/>
      <arg type="v" direction="out"/>
    </method>
  </interface>
</node>)xml";

// What the fake xfconfd says of xfce4-screensaver's /lock/enabled.
enum class LockSetting { On, Off, Unset, NoXfconf };

// A fake xfce4-screensaver: GetActive and ActiveChanged on a private bus, served from the test's
// main loop; it can leave the bus and come back.
class FakeScreenSaver {
public:
    FakeScreenSaver() {
        node_ = g_dbus_node_info_new_for_xml(kInterface, nullptr);
        vtable_.method_call = [](GDBusConnection*, const char*, const char*, const char*,
                                 const char*, GVariant*, GDBusMethodInvocation* invocation,
                                 gpointer self) {
            g_dbus_method_invocation_return_value(
                invocation, g_variant_new("(b)", static_cast<FakeScreenSaver*>(self)->active_));
        };
        xfconf_vtable_.method_call = [](GDBusConnection*, const char*, const char*, const char*,
                                        const char*, GVariant* arguments,
                                        GDBusMethodInvocation* invocation, gpointer self) {
            const char* channel = nullptr;
            const char* property = nullptr;
            g_variant_get(arguments, "(&s&s)", &channel, &property);
            const LockSetting setting = static_cast<FakeScreenSaver*>(self)->lock_;
            if (g_strcmp0(channel, "xfce4-screensaver") != 0 ||
                g_strcmp0(property, "/lock/enabled") != 0 || setting == LockSetting::Unset) {
                g_dbus_method_invocation_return_dbus_error(
                    invocation, "org.xfce.Xfconf.Error.PropertyNotFound", "no such property");
                return;
            }
            g_dbus_method_invocation_return_value(
                invocation,
                g_variant_new("(v)", g_variant_new_boolean(setting == LockSetting::On)));
        };
        bus_ = test_bus::private_bus_up();
        address_ = test_bus::private_bus_address(bus_);
    }

    ~FakeScreenSaver() {
        leave();
        test_bus::private_bus_down(bus_);
        g_dbus_node_info_unref(node_);
    }

    GDBusConnection* connect() const {
        return g_dbus_connection_new_for_address_sync(
            address_.c_str(),
            static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                              G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
            nullptr, nullptr, nullptr);
    }

    // Takes the screensaver's name and serves it, active or not, and xfconfd's (unless NoXfconf)
    // with its lock setting.
    void serve(bool active, LockSetting lock = LockSetting::On) {
        active_ = active;
        lock_ = lock;
        connection_ = connect();
        ASSERT_NE(connection_, nullptr);
        registration_ = g_dbus_connection_register_object(connection_, madder::kXfceScreenSaverPath,
                                                          node_->interfaces[0], &vtable_, this,
                                                          nullptr, nullptr);
        take(madder::kXfceScreenSaverName);
        if (lock != LockSetting::NoXfconf) {
            xfconf_ = g_dbus_connection_register_object(connection_, madder::kXfconfPath,
                                                        node_->interfaces[1], &xfconf_vtable_, this,
                                                        nullptr, nullptr);
            take(madder::kXfconfName);
        }
    }

    void take(const char* name) {
        g_autoptr(GVariant) owned = g_dbus_connection_call_sync(
            connection_, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
            "RequestName", g_variant_new("(su)", name, 4u), G_VARIANT_TYPE("(u)"),
            G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr);
        ASSERT_NE(owned, nullptr) << name;
    }

    // Becomes active or not, and says so as xfce4-screensaver does.
    void set_active(bool active) {
        active_ = active;
        g_dbus_connection_emit_signal(connection_, nullptr, madder::kXfceScreenSaverPath,
                                      madder::kXfceScreenSaverInterface, "ActiveChanged",
                                      g_variant_new("(b)", active), nullptr);
    }

    void leave() {
        if (connection_ != nullptr) {
            g_dbus_connection_unregister_object(connection_, registration_);
            if (xfconf_ != 0) {
                g_dbus_connection_unregister_object(connection_, xfconf_);
                xfconf_ = 0;
            }
            g_dbus_connection_close_sync(connection_, nullptr, nullptr);
            g_clear_object(&connection_);
        }
    }

private:
    test_bus::PrivateBus* bus_ = nullptr;
    std::string address_;
    GDBusNodeInfo* node_ = nullptr;
    GDBusInterfaceVTable vtable_{};
    GDBusConnection* connection_ = nullptr;
    unsigned registration_ = 0;
    GDBusInterfaceVTable xfconf_vtable_{};
    unsigned xfconf_ = 0;
    gboolean active_ = FALSE;
    LockSetting lock_ = LockSetting::On;
};

class XfceScreenSaverTest : public ::testing::Test {
protected:
    void SetUp() override {
        bus_ = fake_.connect();
        ASSERT_NE(bus_, nullptr);
    }

    void TearDown() override {
        watch_.reset();
        g_clear_object(&bus_);
    }

    void start() {
        watch_ = std::make_unique<XfceScreenSaverWatch>(
            bus_, [this](bool active) { told_.push_back(active); }, 1000);
        watch_->start();
    }

    FakeScreenSaver fake_;
    GDBusConnection* bus_ = nullptr;
    std::unique_ptr<XfceScreenSaverWatch> watch_;
    std::vector<bool> told_;
};

TEST_F(XfceScreenSaverTest, FollowsTheScreensaverWhileItRuns) {
    fake_.serve(false);
    start();
    iterate_for(200);
    EXPECT_FALSE(watch_->locked());
    fake_.set_active(true);
    ASSERT_TRUE(iterate_until([this] { return watch_->locked(); }, 5000));
    fake_.set_active(true);
    fake_.set_active(false);
    ASSERT_TRUE(iterate_until([this] { return !watch_->locked(); }, 5000));
    iterate_for(50);
    EXPECT_EQ(told_, (std::vector<bool>{true, false}));
}

TEST_F(XfceScreenSaverTest, AsksWhetherItIsActiveWhenItAppears) {
    start();
    iterate_for(100);
    EXPECT_FALSE(watch_->locked()) << "no screensaver: not active";
    fake_.serve(true);
    ASSERT_TRUE(iterate_until([this] { return watch_->locked(); }, 5000));
    EXPECT_EQ(told_, std::vector<bool>{true});
}

TEST_F(XfceScreenSaverTest, IsNotActiveOnceItHasGoneAndFollowsItsReturn) {
    fake_.serve(true);
    start();
    ASSERT_TRUE(iterate_until([this] { return watch_->locked(); }, 5000));
    fake_.leave();
    ASSERT_TRUE(iterate_until([this] { return !watch_->locked(); }, 5000));
    fake_.serve(true);
    ASSERT_TRUE(iterate_until([this] { return watch_->locked(); }, 5000));
    EXPECT_EQ(told_, (std::vector<bool>{true, false, true}));
}

// xfce4-screensaver also shows from idle with locking off (no locker): active but not locked.
TEST_F(XfceScreenSaverTest, IsLockedOnlyWhenItsLockingIsOn) {
    struct Row {
        LockSetting lock;
        bool locked;
    };
    for (const Row& row : {Row{LockSetting::On, true}, Row{LockSetting::Off, false},
                           Row{LockSetting::Unset, true}, Row{LockSetting::NoXfconf, false}}) {
        watch_.reset();
        told_.clear();
        fake_.leave();
        fake_.serve(false, row.lock);
        start();
        iterate_for(100);
        fake_.set_active(true);
        ASSERT_TRUE(iterate_until([this] { return watch_->active(); }, 5000));
        iterate_for(200); // the setting's answer
        EXPECT_EQ(watch_->locked(), row.locked) << static_cast<int>(row.lock);
        EXPECT_EQ(told_, row.locked ? std::vector<bool>{true} : std::vector<bool>{})
            << static_cast<int>(row.lock);
    }
}

TEST_F(XfceScreenSaverTest, HearsOnlyTheScreensaver) {
    fake_.serve(false);
    start();
    iterate_for(100);
    GDBusConnection* stranger = fake_.connect();
    ASSERT_NE(stranger, nullptr);
    g_dbus_connection_emit_signal(stranger, nullptr, madder::kXfceScreenSaverPath,
                                  madder::kXfceScreenSaverInterface, "ActiveChanged",
                                  g_variant_new("(b)", TRUE), nullptr);
    g_dbus_connection_flush_sync(stranger, nullptr, nullptr);
    iterate_for(200);
    EXPECT_FALSE(watch_->locked());
    g_object_unref(stranger);
}

TEST_F(XfceScreenSaverTest, MayBeDestroyedInsideItsOwnEvent) {
    fake_.serve(false);
    watch_ = std::make_unique<XfceScreenSaverWatch>(bus_, [this](bool) { watch_.reset(); }, 1000);
    watch_->start();
    iterate_for(100);
    fake_.set_active(true);
    EXPECT_TRUE(iterate_until([this] { return watch_ == nullptr; }, 5000));
}

} // namespace
