// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The service's end-to-end fixture: its buses, its fakes, the service and the IDE's client.

#include "service_fixture.h"
#include "private_bus.h"

#include <unistd.h>

#include <algorithm>

#include "test_loop.h"

namespace guard_test {

namespace {

GDBusConnection* connect_to(const char* address) {
    return g_dbus_connection_new_for_address_sync(
        address,
        static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                          G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
        nullptr, nullptr, nullptr);
}

} // namespace

vermilion::GuardTimes short_guard_times() {
    vermilion::GuardTimes times;
    times.answer_ms = 300;
    times.sleep_answer_ms = 200;
    times.sleep_unknown_ms = 200;
    times.login_grace_ms = 200;
    times.input_store_ms = 50;
    times.schedule_speed = 200;
    times.countdown_look_ms = 20;
    times.setting_wait_ms = 100;
    times.lock = kShortTimes;
    return times;
}

void FakeIdleSource::start(vermilion::IdleSourceEvents events) {
    events_ = std::move(events);
    last_input_us_ = g_get_monotonic_time();
    g_idle_add(
        [](gpointer self) -> gboolean {
            auto* source = static_cast<FakeIdleSource*>(self);
            source->working_ = true;
            if (source->events_.started) {
                source->events_.started(vermilion::ok_status());
            }
            return G_SOURCE_REMOVE;
        },
        this);
}

void ServiceTest::SetUp() {
    LockTest::SetUp();
    bus_ = test_bus::private_bus_up();
    const char* address = test_bus::private_bus_address(bus_);
    ASSERT_NE(address, nullptr);
    guard_bus_ = connect_to(address);
    ide_bus_ = connect_to(address);
    other_bus_ = connect_to(address);
    ASSERT_TRUE(guard_bus_ != nullptr && ide_bus_ != nullptr && other_bus_ != nullptr);
    logind_ = std::make_unique<fake_logind::FakeLogind>();
    system_bus_ = logind_->connect();
    ASSERT_NE(system_bus_, nullptr);
    setup_.session_bus = guard_bus_;
    setup_.system_bus = system_bus_;
    setup_.uid = ::getuid();
    setup_.user = "ada";
    setup_.runtime_dir = at("run");
    setup_.folders = folders();
    setup_.tools = tools_->tools();
    setup_.idle = [](vermilion::IdleKind, const vermilion::GuardIde&) {
        return std::unique_ptr<vermilion::IdleSource>(std::make_unique<FakeIdleSource>());
    };
    setup_.times = short_guard_times();
    make_folder("run");
}

void ServiceTest::TearDown() {
    client_.reset();
    service_.reset();
    iterate_for(50);
    for (GDBusConnection** connection : {&guard_bus_, &ide_bus_, &other_bus_, &system_bus_}) {
        if (*connection != nullptr) {
            g_dbus_connection_close_sync(*connection, nullptr, nullptr);
            g_clear_object(connection);
        }
    }
    logind_.reset();
    if (bus_ != nullptr) {
        test_bus::private_bus_down(bus_);
        bus_ = nullptr;
    }
    LockTest::TearDown();
}

void ServiceTest::start_service() {
    service_ = std::make_unique<vermilion::GuardService>(setup_, services());
    ASSERT_TRUE(service_->start());
}

void ServiceTest::start_ide(vermilion::GuardIde ide) {
    ide.version = "9.9-test";
    vermilion::GuardClientEvents on;
    on.refused = [this](const std::string& digits, const std::string& reason) {
        log_.push_back("refused " + digits + ": " + reason);
    };
    on.countdown = [this](std::uint32_t seconds, const std::vector<std::string>& programs) {
        std::string line = "countdown " + std::to_string(seconds);
        for (const std::string& program : programs) {
            line += " " + program;
        }
        log_.push_back(line);
    };
    on.countdown_cancelled = [this] { log_.push_back("cancelled"); };
    on.lock_now = [this](vermilion::GuardLockReason reason, std::uint32_t serial) {
        log_.push_back(std::string("lock_now ") + vermilion::guard_lock_reason_name(reason));
        last_serial_ = serial;
        if (answer_) {
            client_->answer(serial);
        }
    };
    on.locked = [this](const std::string& digits, bool locked, const std::string& message) {
        log_.push_back("locked " + digits + (locked ? " yes " : " no ") + message);
    };
    on.cover = [this] { log_.push_back("cover"); };
    client_ = std::make_unique<vermilion::GuardClient>(ide_bus_, ide, std::move(on));
    ASSERT_TRUE(iterate_until([this] { return client_->registered(); }, 10000));
}

void ServiceTest::open_container() {
    ASSERT_TRUE(client_->container_opened(container_));
    ASSERT_TRUE(iterate_until(
        [this] {
            const std::vector<std::string> watched = service_->watched();
            return std::find(watched.begin(), watched.end(), container_.digits) != watched.end();
        },
        10000));
}

bool ServiceTest::wait_for(const std::string& line, int ms) {
    return iterate_until([this, &line] { return logged(line); }, ms);
}

bool ServiceTest::logged(const std::string& line) const {
    return std::any_of(log_.begin(), log_.end(),
                       [&line](const std::string& entry) { return entry.rfind(line, 0) == 0; });
}

bool ServiceTest::locked_by_udisks() const {
    const std::vector<std::string> calls = calls_on(container_.loop);
    return std::find(calls.begin(), calls.end(), "Encrypted.Lock") != calls.end();
}

long ServiceTest::unmounts() const {
    const std::vector<std::string> calls = cleartext_calls();
    return std::count(calls.begin(), calls.end(), "Filesystem.Unmount");
}

void ServiceTest::new_session(const std::string& id) {
    fake_logind::Session session;
    session.id = id;
    session.uid = static_cast<guint32>(::getuid());
    logind_->add_session(session, true);
}

std::string ServiceTest::raw_call(const char* method, GVariant* arguments, GUnixFDList* fds) {
    struct Outcome {
        bool done = false;
        std::string error;
    } outcome;
    g_dbus_connection_call_with_unix_fd_list(
        other_bus_, vermilion::kGuardBusName, vermilion::kGuardObjectPath,
        vermilion::kGuardInterface, method, arguments, nullptr, G_DBUS_CALL_FLAGS_NONE, 5000, fds,
        nullptr,
        [](GObject* source, GAsyncResult* result, gpointer data) {
            auto* outcome = static_cast<Outcome*>(data);
            g_autoptr(GError) error = nullptr;
            g_autoptr(GVariant) answer = g_dbus_connection_call_with_unix_fd_list_finish(
                G_DBUS_CONNECTION(source), nullptr, result, &error);
            if (answer == nullptr) {
                g_dbus_error_strip_remote_error(error);
                outcome->error = error->message;
            }
            outcome->done = true;
        },
        &outcome);
    EXPECT_TRUE(iterate_until([&outcome] { return outcome.done; }, 10000));
    return outcome.error;
}

} // namespace guard_test
