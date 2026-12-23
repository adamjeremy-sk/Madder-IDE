// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the X11 idle source and its helper (the built vermilion-guard) on a private Xvfb of the
// test's own, never the shared display (skipped without Xvfb), with input made by XTest; on names
// it refuses; on a server killed, held still or never answering, and a helper that ends.

#include <gtest/gtest.h>

#include <glib.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "apps/vermilion-guard/idle_x11.h"
#include "apps/vermilion-guard/x11_helper.h"
#include "idle_told.h"
#include "test_loop.h"
#include "test_server.h"

#include <X11/Xlib.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/XTest.h>
#undef Status // Xlib's macro would hide core's Status

namespace {

using guard_test::events_into;
using guard_test::iterate_for;
using guard_test::iterate_until;
using guard_test::Told;
using vermilion::IdleSourceEvents;
using vermilion::Status;
using vermilion::X11IdleSource;

constexpr int kShortLimitMs = 300; // the time a display has to answer, in the tests that wait
constexpr const char* kLost = "The X display closed its connection, or its helper ended";

// A source on `display` with the built guard as its helper, started, and its answer waited for.
std::unique_ptr<X11IdleSource> started_on(const std::string& display, Told& told,
                                          int limit_ms = vermilion::kDisplayOpenMs,
                                          const std::string& helper = VERMILION_GUARD_PROGRAM) {
    auto source = std::make_unique<X11IdleSource>(display, limit_ms, helper);
    source->start(events_into(told));
    EXPECT_FALSE(told.answered); // the answer never comes from inside start()
    EXPECT_TRUE(iterate_until([&told] { return told.answered; }, 5000));
    return source;
}

// The helpers this test program has started and not yet reaped: its children named as the guard.
std::vector<pid_t> helpers() {
    std::vector<pid_t> found;
    g_autoptr(GDir) proc = g_dir_open("/proc", 0, nullptr);
    while (const char* name = proc != nullptr ? g_dir_read_name(proc) : nullptr) {
        std::ifstream stat(std::string("/proc/") + name + "/stat");
        std::string line;
        std::getline(stat, line);
        const std::size_t open = line.find('(');
        const std::size_t close = line.rfind(')');
        if (open == std::string::npos || close == std::string::npos) {
            continue;
        }
        const std::string comm = line.substr(open + 1, close - open - 1);
        char state = 0;
        int parent = 0;
        if (std::sscanf(line.c_str() + close + 1, " %c %d", &state, &parent) == 2 &&
            parent == ::getpid() && comm == "vermilion-guard") {
            found.push_back(std::atoi(name));
        }
    }
    return found;
}

bool no_helper_left() {
    return iterate_until([] { return helpers().empty(); }, 5000);
}

// Each test gets an Xvfb of its own (R1d-6: input made on the shared display would reach the UI
// tests' windows), and its own connection to it, which makes the input.
class IdleX11Test : public ::testing::Test {
protected:
    void SetUp() override {
        if (!guard_test::installed("Xvfb")) {
            GTEST_SKIP() << "Xvfb is not installed";
        }
        name_ = server_.start_xvfb();
        ASSERT_FALSE(name_.empty());
        display_ = XOpenDisplay(name_.c_str());
        ASSERT_NE(display_, nullptr);
        int ignored = 0;
        ASSERT_TRUE(XTestQueryExtension(display_, &ignored, &ignored, &ignored, &ignored));
    }

    void TearDown() override {
        if (display_ != nullptr) {
            XCloseDisplay(display_);
        }
        server_.end();
    }

    // Moves the pointer by XTest, to a place that changes each time.
    void move_pointer() {
        moves_ = (moves_ + 1) % 50;
        XTestFakeMotionEvent(display_, -1, 100 + moves_ * 5, 100 + moves_ * 3, CurrentTime);
        XFlush(display_);
    }

    void press_key() {
        const KeyCode key = XKeysymToKeycode(display_, XStringToKeysym("a"));
        XTestFakeKeyEvent(display_, key, True, CurrentTime);
        XTestFakeKeyEvent(display_, key, False, CurrentTime);
        XFlush(display_);
    }

    void click() {
        XTestFakeButtonEvent(display_, 1, True, CurrentTime);
        XTestFakeButtonEvent(display_, 1, False, CurrentTime);
        XFlush(display_);
    }

    guard_test::TestServer server_;
    std::string name_;           // the private display, ":N"
    Display* display_ = nullptr; // the test's own connection to it
    int moves_ = 0;
};

TEST_F(IdleX11Test, StartsOnTheIdesDisplayAtTheTimeItStarted) {
    Told told;
    const gint64 before = g_get_monotonic_time();
    const auto source = started_on(name_, told);
    ASSERT_TRUE(told.started) << told.refusal;
    EXPECT_TRUE(source->working());
    EXPECT_EQ(source->kind(), vermilion::IdleKind::X11);
    const gint64 now = g_get_monotonic_time();
    EXPECT_GE(source->last_input_us(now), before);
    EXPECT_LE(source->last_input_us(now), now);
    EXPECT_EQ(helpers().size(), 1u);
}

TEST_F(IdleX11Test, TheLastInputStaysStillWithoutInputAndAgainstScreensaverResets) {
    Told told;
    const auto source = started_on(name_, told);
    ASSERT_TRUE(told.started) << told.refusal;
    iterate_for(100); // anything the server had queued
    const gint64 still = source->last_input_us(g_get_monotonic_time());
    for (int i = 0; i < 5; ++i) {
        XResetScreenSaver(display_); // resets the screensaver's idle time, but is no input
        XForceScreenSaver(display_, ScreenSaverReset);
        XSync(display_, False);
        iterate_for(60);
        EXPECT_EQ(source->last_input_us(g_get_monotonic_time()), still);
    }
}

TEST_F(IdleX11Test, TheLastInputMovesForwardWithEachKindOfInput) {
    Told told;
    const auto source = started_on(name_, told);
    ASSERT_TRUE(told.started) << told.refusal;
    iterate_for(100);
    struct Input {
        const char* name;
        std::function<void()> make;
    };
    const Input inputs[] = {{"motion", [this] { move_pointer(); }},
                            {"key", [this] { press_key(); }},
                            {"button", [this] { click(); }},
                            {"motion again", [this] { move_pointer(); }}};
    for (const Input& input : inputs) {
        const gint64 before = source->last_input_us(g_get_monotonic_time());
        g_usleep(2000); // so that the input's time is later
        const gint64 sent = g_get_monotonic_time();
        input.make();
        EXPECT_TRUE(iterate_until(
            [&] { return source->last_input_us(g_get_monotonic_time()) > before; }, 3000))
            << input.name;
        const gint64 now = g_get_monotonic_time();
        EXPECT_GE(source->last_input_us(now), sent) << input.name;
        EXPECT_LE(source->last_input_us(now), now) << input.name;
    }
}

// The display's server is killed: only the helper ends (Xlib's own handler), the guard goes on.
TEST_F(IdleX11Test, StopsWhenItsDisplayGoesAndMayBeDestroyedThen) {
    auto source =
        std::make_unique<X11IdleSource>(name_, vermilion::kDisplayOpenMs, VERMILION_GUARD_PROGRAM);
    Told told;
    bool working_then = true;
    gint64 last_then = 0;
    IdleSourceEvents events = events_into(told);
    events.stopped = [&](const std::string& reason) {
        told.stopped = reason;
        working_then = source->working();
        last_then = source->last_input_us(g_get_monotonic_time());
        source.reset(); // inside its own callback
    };
    source->start(std::move(events));
    ASSERT_TRUE(iterate_until([&told] { return told.answered; }, 5000));
    ASSERT_TRUE(told.started) << told.refusal;
    const gint64 last = source->last_input_us(g_get_monotonic_time());
    XCloseDisplay(display_);
    display_ = nullptr;
    server_.end(); // the X server is killed: the process must go on
    ASSERT_TRUE(iterate_until([&told] { return !told.stopped.empty(); }, 5000));
    EXPECT_EQ(told.stopped, kLost);
    EXPECT_FALSE(working_then);
    EXPECT_EQ(last_then, last);
    EXPECT_EQ(source, nullptr);
    EXPECT_TRUE(no_helper_left());
    EXPECT_FALSE(g_file_test(("/tmp/.X11-unix/X" + name_.substr(1)).c_str(), G_FILE_TEST_EXISTS))
        << "the killed server left its socket";
    iterate_for(50); // nothing of it is left in the main loop
}

// What a crafted event does to Xlib (an abort through its sequence assertion, R1d-4) or any other
// end of the helper: the source stops, this process lives, the helper is reaped.
TEST_F(IdleX11Test, AHelperThatEndsIsAStopNeverTheGuardsEnd) {
    Told told;
    const auto source = started_on(name_, told);
    ASSERT_TRUE(told.started) << told.refusal;
    const std::vector<pid_t> started = helpers();
    ASSERT_EQ(started.size(), 1u);
    ::kill(started[0], SIGABRT); // the test's own child, not yet reaped
    ASSERT_TRUE(iterate_until([&told] { return !told.stopped.empty(); }, 5000));
    EXPECT_EQ(told.stopped, kLost);
    EXPECT_FALSE(source->working());
    EXPECT_TRUE(no_helper_left());
}

TEST_F(IdleX11Test, DestroyingTheSourceEndsItsHelper) {
    Told told;
    auto source = started_on(name_, told);
    ASSERT_TRUE(told.started) << told.refusal;
    ASSERT_EQ(helpers().size(), 1u);
    source.reset();
    EXPECT_TRUE(no_helper_left());
    EXPECT_TRUE(told.stopped.empty());
}

// Each display name it cannot use is refused through the main loop; none needs a display.
TEST(IdleX11EventTest, OnlyTheFourRawEventsOfXInputAreInputAndNeverASentOne) {
    constexpr int kXi = 131; // the display's XInput opcode
    struct Row {
        int type;
        bool sent;
        int extension;
        int evtype;
        bool input;
    };
    const Row rows[] = {
        {GenericEvent, false, kXi, XI_RawKeyPress, true},
        {GenericEvent, false, kXi, XI_RawButtonPress, true},
        {GenericEvent, false, kXi, XI_RawMotion, true},
        {GenericEvent, false, kXi, XI_RawTouchBegin, true},
        {GenericEvent, true, kXi, XI_RawKeyPress, false}, // sent by another client
        {GenericEvent, false, kXi + 1, XI_RawKeyPress, false},
        {GenericEvent, false, kXi, XI_RawKeyRelease, false},
        {GenericEvent, false, kXi, XI_RawButtonRelease, false},
        {GenericEvent, false, kXi, XI_RawTouchUpdate, false},
        {GenericEvent, false, kXi, XI_KeyPress, false},
        {GenericEvent, false, kXi, 0, false},
        {KeyPress, false, kXi, XI_RawKeyPress, false},
        {MotionNotify, false, 0, 0, false},
    };
    for (const Row& row : rows) {
        EXPECT_EQ(vermilion::is_x11_raw_input(row.type, row.sent, row.extension, row.evtype, kXi),
                  row.input)
            << row.type << " " << row.sent << " " << row.extension << " " << row.evtype;
    }
}

TEST(IdleX11RefusalTest, RefusesADisplayItCannotUse) {
    constexpr const char* kNotLocal = "The IDE's X display is not a display of this computer";
    const struct {
        const char* display;
        const char* refusal;
    } cases[] = {
        {"", kNotLocal},
        {"not a display name", kNotLocal},
        {"otherhost:0", kNotLocal}, // would reach over the network
        {"/tmp/.X11-unix/X0", kNotLocal},
        {":0.x", kNotLocal},
        {":64999", "Could not open the IDE's X display"}, // no server there
    };
    for (const auto& c : cases) {
        Told told;
        const auto source = started_on(c.display, told, kShortLimitMs);
        EXPECT_FALSE(told.started) << c.display;
        EXPECT_EQ(told.refusal, c.refusal) << c.display;
        EXPECT_FALSE(source->working()) << c.display;
    }
    Told told;
    const auto source = started_on(":64999", told, kShortLimitMs, "/nonexistent/vermilion-guard");
    EXPECT_EQ(told.refusal, "Could not start the guard's X11 helper");
    EXPECT_TRUE(no_helper_left());
}

// The helper refuses to run without its pipe, and with a name it would not open.
TEST(IdleX11RefusalTest, TheHelperRunsOnlyWithItsPipeAndALocalName) {
    for (const std::vector<std::string>& args :
         {std::vector<std::string>{vermilion::kX11HelperOption, ":64999"},
          std::vector<std::string>{vermilion::kX11HelperOption, "otherhost:0"}}) {
        std::vector<char*> argv = {const_cast<char*>(VERMILION_GUARD_PROGRAM)};
        for (const std::string& arg : args) {
            argv.push_back(const_cast<char*>(arg.c_str()));
        }
        argv.push_back(nullptr);
        gint status = 0;
        ASSERT_TRUE(g_spawn_sync(
            nullptr, argv.data(), nullptr,
            static_cast<GSpawnFlags>(G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL),
            nullptr, nullptr, nullptr, nullptr, &status, nullptr));
        EXPECT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 2) << args[1];
    }
}

// A local socket that takes the connection and never answers (anyone may make one): the helper
// that waits on it is killed after the time limit, while the main loop runs on, and reaped.
TEST(IdleX11SilentTest, GivesUpADisplayThatNeverAnswers) {
    guard_test::SilentSocket silent;
    int number = 6000 + static_cast<int>(::getpid() % 1000);
    while (!silent.listen("/tmp/.X11-unix/X" + std::to_string(number), true)) {
        ASSERT_LT(++number, 9000);
    }
    Told told;
    const gint64 before = g_get_monotonic_time();
    const auto source = started_on(":" + std::to_string(number), told, kShortLimitMs);
    EXPECT_LT(g_get_monotonic_time() - before, 3 * 1000 * 1000);
    EXPECT_FALSE(told.started);
    EXPECT_EQ(told.refusal, "The IDE's X display did not answer in time");
    EXPECT_TRUE(no_helper_left());
    EXPECT_FALSE(source->working());
}

// A display held still (accepting, answering nothing): the helper is killed at the time limit,
// and the source hears nothing more once the server goes on.
TEST(IdleX11SilentTest, KillsAHelperWhoseDisplayAnswersTooLate) {
    if (!guard_test::installed("Xvfb")) {
        GTEST_SKIP() << "Xvfb is not installed";
    }
    guard_test::TestServer server;
    const std::string display = server.start_xvfb();
    ASSERT_FALSE(display.empty());
    server.pause(true); // it accepts, but answers nothing
    Told told;
    const auto source = started_on(display, told, kShortLimitMs);
    EXPECT_EQ(told.refusal, "The IDE's X display did not answer in time");
    EXPECT_TRUE(no_helper_left());
    server.pause(false);
    iterate_for(300);
    EXPECT_TRUE(told.stopped.empty());
    EXPECT_FALSE(source->working());
}

} // namespace
