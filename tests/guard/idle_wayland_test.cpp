// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the Wayland idle source: the state its notices and answers give, on tables; the displays
// it refuses or gives up; the tests' stand-in compositor, by version 2's notices, a compositor that
// stops answering and a seat removed; and a headless sway, by the version of the idle notice it
// offers (skipped when sway is not installed).

#include <gtest/gtest.h>

#include <glib.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <wayland-client.h>

#include "apps/vermilion-guard/idle_wayland.h"
#include "apps/vermilion-guard/wayland_limits.h"
#include "apps/vermilion-guard/worker_task.h"
#include "idle_told.h"
#include "test_loop.h"
#include "test_server.h"

namespace {

using guard_test::events_into;
using guard_test::iterate_for;
using guard_test::iterate_until;
using guard_test::Told;
using vermilion::IdleSourceEvents;
using vermilion::Status;
using vermilion::WaylandIdleSource;
using vermilion::WaylandIdleState;
using vermilion::WaylandNotice;

constexpr std::int64_t kMs = 1000; // a millisecond in microseconds
constexpr const char* kLostReason = "The Wayland display closed its connection";
constexpr int kShortLimitMs = 300; // the time a display has to answer, in the test that waits

// One step of a timeline: a notice or a sync's answer read at `at_us`, or a look at the last input
// then; after each, the last input at `at_us` and whether the state is idle.
struct Step {
    enum Kind { Look, Idled, Resumed, Answered } kind;
    std::int64_t at_us;
    std::int64_t last_input_us;
    bool idle;
};

struct StateCase {
    const char* name;
    std::int64_t asked_us;
    std::vector<Step> steps;
};

class WaylandStateTest : public ::testing::TestWithParam<StateCase> {};

TEST_P(WaylandStateTest, FollowsTheNotices) {
    WaylandIdleState state = vermilion::wayland_start_state(GetParam().asked_us);
    for (const Step& step : GetParam().steps) {
        if (step.kind != Step::Look) {
            const WaylandNotice notices[] = {WaylandNotice::Idled, WaylandNotice::Idled,
                                             WaylandNotice::Resumed, WaylandNotice::Answered};
            state = vermilion::next_wayland_state(state, notices[step.kind], step.at_us);
        }
        EXPECT_EQ(vermilion::wayland_last_input_us(state, step.at_us), step.last_input_us)
            << "at " << step.at_us;
        EXPECT_EQ(state.idle, step.idle) << "at " << step.at_us;
    }
}

INSTANTIATE_TEST_SUITE_P(
    Notices, WaylandStateTest,
    ::testing::Values(
        // Until a notice comes, input may have come within the second before the compositor's
        // last answer, and no later: a compositor that stops answering never moves it.
        StateCase{"BeforeAnyNoticeItIsASecondBeforeTheLastAnswer",
                  100000 * kMs,
                  {{Step::Look, 100000 * kMs, 99000 * kMs, false},
                   {Step::Look, 100500 * kMs, 99000 * kMs, false},
                   {Step::Answered, 110000 * kMs, 109000 * kMs, false},
                   {Step::Look, 500000 * kMs, 109000 * kMs, false}}},
        StateCase{"IdledPutsItASecondBeforeAndHoldsIt",
                  100000 * kMs,
                  {{Step::Idled, 101000 * kMs, 100000 * kMs, true},
                   {Step::Look, 400000 * kMs, 100000 * kMs, true}}},
        StateCase{"ResumedPutsItAtTheNoticeThenItFollowsTheAnswers",
                  100000 * kMs,
                  {{Step::Idled, 101000 * kMs, 100000 * kMs, true},
                   {Step::Resumed, 150000 * kMs, 150000 * kMs, false},
                   {Step::Look, 150500 * kMs, 150000 * kMs, false},
                   {Step::Answered, 152000 * kMs, 151000 * kMs, false},
                   {Step::Look, 160000 * kMs, 151000 * kMs, false},
                   {Step::Idled, 160400 * kMs, 159400 * kMs, true},
                   {Step::Answered, 170000 * kMs, 159400 * kMs, true},
                   {Step::Look, 300000 * kMs, 159400 * kMs, true}}},
        // A look while input goes on gives no later time than the Idled that follows.
        StateCase{"ItNeverGoesBackWhenIdledComes",
                  100000 * kMs,
                  {{Step::Resumed, 200000 * kMs, 200000 * kMs, false},
                   {Step::Answered, 201400 * kMs, 200400 * kMs, false},
                   {Step::Look, 201500 * kMs, 200400 * kMs, false},
                   {Step::Idled, 201500 * kMs, 200500 * kMs, true},
                   {Step::Look, 500000 * kMs, 200500 * kMs, true}}}),
    [](const ::testing::TestParamInfo<StateCase>& info) { return info.param.name; });

// The version of ext_idle_notifier_v1 the compositor at `socket` offers; 0 when none.
std::uint32_t offered_notifier_version(const std::string& socket) {
    wl_display* display = wl_display_connect(socket.c_str());
    if (display == nullptr) {
        return 0;
    }
    std::uint32_t version = 0;
    static const wl_registry_listener listener = {
        [](void* data, wl_registry*, std::uint32_t, const char* interface, std::uint32_t offered) {
            if (std::strcmp(interface, "ext_idle_notifier_v1") == 0) {
                *static_cast<std::uint32_t*>(data) = offered;
            }
        },
        [](void*, wl_registry*, std::uint32_t) {}};
    wl_registry* registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &listener, &version);
    wl_display_roundtrip(display);
    wl_registry_destroy(registry);
    wl_display_disconnect(display);
    return version;
}

class WaylandIdleSourceTest : public guard_test::ServerFolderTest {
protected:
    // Starts a source on `display` in the runtime folder `runtime_dir` and waits for its answer.
    void start(const std::string& display, const std::string& runtime_dir,
               int limit_ms = vermilion::kDisplayOpenMs) {
        told_ = Told{};
        source_ = std::make_unique<WaylandIdleSource>(display, runtime_dir, limit_ms);
        source_->start(events_into(told_));
        EXPECT_FALSE(told_.answered); // the answer never comes from inside start()
        ASSERT_TRUE(iterate_until([this] { return told_.answered; }, 10000));
    }

    std::unique_ptr<WaylandIdleSource> source_;
    Told told_;
};

TEST_F(WaylandIdleSourceTest, RefusesADisplayItCannotReach) {
    constexpr const char* kNotLocal =
        "The IDE's Wayland display is neither a socket name nor an absolute path";
    constexpr const char* kNoName = "The IDE's Wayland display has no usable socket name";
    constexpr const char* kNoConnection = "Could not connect to the IDE's Wayland display";
    const struct {
        std::string display;
        std::string runtime_dir;
        const char* refusal;
    } cases[] = {
        {"", root_, kNotLocal},
        {"run/wayland-0", root_, kNotLocal},
        {"wayland-0", "", kNoName},
        {std::string(120, 'w'), root_, kNoName},
        {"wayland-9", root_, kNoConnection},
        {root_ + "/nothing-here", "", kNoConnection},
    };
    for (const auto& c : cases) {
        start(c.display, c.runtime_dir);
        EXPECT_FALSE(told_.started) << c.display;
        EXPECT_EQ(told_.refusal, c.refusal) << c.display;
        EXPECT_FALSE(source_->working()) << c.display;
    }
}

// A socket that takes the connection and never answers the round trip: the source is given up
// after its time limit while the main loop runs on, and the worker ends by its own limit.
TEST_F(WaylandIdleSourceTest, GivesUpADisplayThatNeverAnswers) {
    guard_test::SilentSocket silent;
    ASSERT_TRUE(silent.listen(root_ + "/wayland-7", false));
    const int sockets = guard_test::open_sockets();
    const gint64 before = g_get_monotonic_time();
    start("wayland-7", root_, kShortLimitMs);
    EXPECT_LT(g_get_monotonic_time() - before, 3 * 1000 * 1000);
    EXPECT_FALSE(told_.started);
    EXPECT_EQ(told_.refusal, "The IDE's Wayland display did not answer in time");
    EXPECT_TRUE(iterate_until([sockets] { return guard_test::open_sockets() <= sockets; }, 5000));
}

// The threads of this process named `name` (as /proc names them, 15 bytes at most).
int threads_named(const std::string& name) {
    int count = 0;
    g_autoptr(GDir) tasks = g_dir_open("/proc/self/task", 0, nullptr);
    while (const char* task = tasks != nullptr ? g_dir_read_name(tasks) : nullptr) {
        g_autofree char* comm = nullptr;
        if (g_file_get_contents((std::string("/proc/self/task/") + task + "/comm").c_str(), &comm,
                                nullptr, nullptr) &&
            g_strchomp(comm) == name) {
            ++count;
        }
    }
    return count;
}

// A display opening waits on a thread of its own, never in GTask's pool, which the lock's work
// uses: openings that wait never hold that work back (R1d-8).
TEST_F(WaylandIdleSourceTest, OpensTheDisplayOnAThreadOfItsOwn) {
    guard_test::SilentSocket silent;
    ASSERT_TRUE(silent.listen(root_ + "/wayland-8", false));
    WaylandIdleSource source("wayland-8", root_, 1000);
    Told told;
    source.start(events_into(told));
    EXPECT_TRUE(iterate_until([] { return threads_named("vermilion-open") == 1; }, 500));
    EXPECT_TRUE(iterate_until([&told] { return told.answered; }, 5000));
    EXPECT_TRUE(iterate_until([] { return threads_named("vermilion-open") == 0; }, 5000));
}

// A socket that takes the connection and closes it before any answer: refused, not stopped.
TEST_F(WaylandIdleSourceTest, IsRefusedWhenTheDisplayClosesBeforeItAnswers) {
    const int server = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    ASSERT_GE(server, 0);
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    const std::string path = root_ + "/wayland-1";
    std::strncpy(address.sun_path, path.c_str(), sizeof address.sun_path - 1);
    ASSERT_EQ(::bind(server, reinterpret_cast<const sockaddr*>(&address), sizeof address), 0);
    ASSERT_EQ(::listen(server, 1), 0);
    told_ = Told{};
    source_ = std::make_unique<WaylandIdleSource>("wayland-1", root_);
    source_->start(events_into(told_));
    pollfd connection{server, POLLIN, 0}; // the worker connects
    ASSERT_EQ(::poll(&connection, 1, 5000), 1);
    const int client = ::accept4(server, nullptr, nullptr, SOCK_CLOEXEC);
    ASSERT_GE(client, 0);
    ::close(client);
    ::close(server);
    ASSERT_TRUE(iterate_until([this] { return told_.answered; }, 5000));
    EXPECT_FALSE(told_.started);
    EXPECT_EQ(told_.refusal, kLostReason);
    EXPECT_TRUE(told_.stopped.empty());
}

// sway 1.9 (Ubuntu 24.04) offers version 1 only, so here the source refuses; a sway of wlroots
// 0.19 or later offers version 2: then it starts, goes idle a second later and stops with sway.
TEST_F(WaylandIdleSourceTest, StartsOrRefusesByTheVersionSwayOffers) {
    if (!guard_test::installed("sway")) {
        GTEST_SKIP() << "sway is not installed";
    }
    guard_test::TestServer sway;
    const std::string socket = sway.start_sway(root_);
    ASSERT_FALSE(socket.empty());
    const std::uint32_t version = offered_notifier_version(socket);
    EXPECT_GE(version, 1u); // every sway since 1.8 offers the notice
    start(socket, "");
    if (version < 2) {
        EXPECT_FALSE(told_.started);
        EXPECT_EQ(told_.refusal, version == 0
                                     ? "The Wayland display offers no idle notice"
                                     : "The Wayland display offers only version 1 of the idle "
                                       "notice, which idle inhibitors such as a video player "
                                       "hold back");
        return;
    }
    ASSERT_TRUE(told_.started) << told_.refusal;
    iterate_for(1500); // no input: Idled has come
    const std::int64_t idle = source_->last_input_us(g_get_monotonic_time());
    iterate_for(300);
    EXPECT_EQ(source_->last_input_us(g_get_monotonic_time()), idle);
    sway.end();
    ASSERT_TRUE(iterate_until([this] { return !told_.stopped.empty(); }, 5000));
    EXPECT_EQ(told_.stopped, kLostReason);
    EXPECT_FALSE(source_->working());
}

// The tests' stand-in compositor offers version 2 on every computer; the source asks it to answer
// every 200 ms, each answer due within 150 ms.
class WaylandCompositorTest : public WaylandIdleSourceTest {
protected:
    void start_on_compositor() {
        ASSERT_TRUE(compositor_.start_compositor(root_ + "/wayland-5"));
        told_ = Told{};
        source_ = std::make_unique<WaylandIdleSource>("wayland-5", root_, vermilion::kDisplayOpenMs,
                                                      200, 150);
        source_->start(events_into(told_));
        ASSERT_TRUE(iterate_until([this] { return told_.answered; }, 10000));
        ASSERT_TRUE(told_.started) << told_.refusal;
    }

    std::int64_t last_input() const { return source_->last_input_us(g_get_monotonic_time()); }

    guard_test::TestServer compositor_;
};

TEST_F(WaylandCompositorTest, FollowsTheNoticesOfVersionTwo) {
    start_on_compositor();
    iterate_for(1500); // idled a second after the notification was asked for
    const std::int64_t idle_since = last_input();
    iterate_for(500);
    EXPECT_EQ(last_input(), idle_since);
    EXPECT_TRUE(source_->working());
    compositor_.send(SIGUSR1); // input
    EXPECT_TRUE(iterate_until([&] { return last_input() > idle_since + 1000 * kMs; }, 5000));
}

TEST_F(WaylandCompositorTest, StopsWhenTheCompositorStopsAnsweringAndNeverRunsAhead) {
    start_on_compositor();
    compositor_.pause(true); // before its idled: "not idle" stands
    const std::int64_t paused = g_get_monotonic_time();
    std::int64_t latest = 0;
    ASSERT_TRUE(iterate_until(
        [&] {
            latest = std::max(latest, last_input());
            return !told_.stopped.empty();
        },
        5000));
    EXPECT_EQ(told_.stopped, "The Wayland display stopped answering");
    EXPECT_FALSE(source_->working());
    EXPECT_LE(std::max(latest, last_input()), paused);
    compositor_.pause(false);
}

TEST_F(WaylandCompositorTest, StopsWhenItsSeatIsRemoved) {
    start_on_compositor();
    compositor_.send(SIGUSR2);
    ASSERT_TRUE(iterate_until([this] { return !told_.stopped.empty(); }, 5000));
    EXPECT_EQ(told_.stopped, "The Wayland display removed its seat or its idle notice");
}

// How many descriptors this process has open.
int open_descriptors() {
    int count = 0;
    g_autoptr(GDir) dir = g_dir_open("/proc/self/fd", 0, nullptr);
    while (dir != nullptr && g_dir_read_name(dir) != nullptr) {
        ++count;
    }
    return count;
}

TEST(WaylandLimits, AtMostTenLogLinesAMinute) {
    vermilion::WaylandLogWindow window;
    const std::int64_t minute = 60 * 1000 * kMs;
    int written = 0;
    for (int i = 0; i < 100; ++i) {
        written += vermilion::wayland_log_allowed(window, 5 * kMs + i * kMs) ? 1 : 0;
    }
    EXPECT_EQ(written, vermilion::kWaylandLogLines);
    EXPECT_FALSE(vermilion::wayland_log_allowed(window, 5 * kMs + minute - 1));
    EXPECT_TRUE(vermilion::wayland_log_allowed(window, 5 * kMs + minute));
    EXPECT_TRUE(vermilion::wayland_log_allowed(window, 0)); // a clock that went back starts again
}

// Sends `bytes` bytes to `socket`, with `count` descriptors of its own when that is not 0.
void send_bytes(int socket, std::size_t bytes, int count) {
    std::vector<char> data(bytes, 'x');
    const std::vector<int> fds(static_cast<std::size_t>(count), socket);
    iovec from{data.data(), data.size()};
    alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int) * 32)] = {};
    msghdr message{};
    message.msg_iov = &from;
    message.msg_iovlen = 1;
    if (count > 0) {
        message.msg_control = control;
        message.msg_controllen = CMSG_SPACE(sizeof(int) * fds.size());
        cmsghdr* header = CMSG_FIRSTHDR(&message);
        header->cmsg_level = SOL_SOCKET;
        header->cmsg_type = SCM_RIGHTS;
        header->cmsg_len = CMSG_LEN(sizeof(int) * fds.size());
        std::memcpy(CMSG_DATA(header), fds.data(), sizeof(int) * fds.size());
    }
    ASSERT_EQ(::sendmsg(socket, &message, MSG_NOSIGNAL), static_cast<ssize_t>(bytes));
}

// A descriptor is seen though a message without one waits before it (a later libwayland takes both
// in one read), and the look leaves everything for the read.
TEST(WaylandLimits, SeesADescriptorInAnyMessageThatWaits) {
    int ends[2];
    ASSERT_EQ(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends), 0);
    const auto waits = [&ends] { return vermilion::wayland_descriptor_waits(ends[0]); };
    char data[64];
    EXPECT_FALSE(waits());
    send_bytes(ends[1], 12, 0);
    EXPECT_FALSE(waits());
    send_bytes(ends[1], 12, 1);
    EXPECT_TRUE(waits());
    EXPECT_TRUE(waits());                                            // it took nothing away
    EXPECT_EQ(::recv(ends[0], data, sizeof data, MSG_DONTWAIT), 24); // the kernel drops the copy
    EXPECT_FALSE(waits());
    ::close(ends[0]);
    ::close(ends[1]);
}

// A display that has sent more than one read takes: the read ends at its limit, whatever the
// libwayland (a later one would go on while there is more).
TEST(WaylandLimits, OneReadOfADisplayTakesNoMoreThanItsLimit) {
    vermilion::quiet_wayland_log();
    int ends[2];
    ASSERT_EQ(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends), 0);
    wl_display* display = wl_display_connect_to_fd(ends[0]); // owns ends[0]
    ASSERT_NE(display, nullptr);
    vermilion::limit_wayland_reads(display);
    std::vector<std::uint32_t> events;
    while (events.size() * sizeof(std::uint32_t) < 3 * vermilion::kWaylandReadBytes) {
        events.insert(events.end(), {1, (12u << 16) | 1u, 0xff000000u}); // delete_id of no object
    }
    const int sent = static_cast<int>(events.size() * sizeof(std::uint32_t));
    ASSERT_EQ(::send(ends[1], events.data(), static_cast<std::size_t>(sent), MSG_NOSIGNAL), sent);
    ASSERT_EQ(wl_display_prepare_read(display), 0);
    EXPECT_EQ(wl_display_read_events(display), 0);
    int left = 0;
    ASSERT_EQ(::ioctl(ends[0], FIONREAD, &left), 0);
    EXPECT_LT(left, sent);
    EXPECT_GE(left, sent - static_cast<int>(vermilion::kWaylandReadBytes));
    wl_display_disconnect(display);
    ::close(ends[1]);
}

TEST_F(WaylandCompositorTest, StopsWhenTheDisplayPushesDescriptorsItNeverAskedFor) {
    bool ready = false; // GTask's pool (where the copies are closed) made before the count
    vermilion::run_on_worker([] {}, [&ready] { ready = true; });
    ASSERT_TRUE(iterate_until([&ready] { return ready; }, 2000));
    start_on_compositor();
    const int before = open_descriptors();
    compositor_.send(SIGHUP); // 900 of them
    ASSERT_TRUE(iterate_until([this] { return !told_.stopped.empty(); }, 5000))
        << open_descriptors() - before << " descriptors more";
    EXPECT_EQ(told_.stopped, "The Wayland display sent descriptors that the guard never asks for");
    iterate_for(200); // the peeked copies are closed on a worker
    EXPECT_LE(open_descriptors(), before);
    source_.reset();
    EXPECT_TRUE(iterate_until([&] { return open_descriptors() < before; }, 2000));
}

} // namespace
