// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the tool that runs cryptsetup, against a fake one: a shell script made in the test's
// folder that writes down its arguments, its environment and what each descriptor held, so no key
// is ever found anywhere but in its pipe. Also how cryptsetup's answer is read, and how it is
// found.

#include <fcntl.h>
#include <glib.h>
#include <gtest/gtest.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include <climits>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "project/luks_tool.h"
#include "project_test_util.h"

namespace {

using vermilion::LuksOutcome;
using vermilion::LuksRun;
using vermilion::LuksTool;

const vermilion::ContainerCost kCost{32, 4, 4};
const std::string kUuid = "0f3a7c1e-5b2d-4e8f-9a6c-1d2e3f405162";
const std::string kKey = "the first key: correct horse";
const std::string kNewKey = "the second key: battery staple";

// The fake: every record in the folder FOLDER (its core file size limit, soft and hard, in
// FOLDER/core); its error output from FOLDER/say, its exit status from FOLDER/exit ("signal": it
// kills itself).
constexpr const char* kFake = R"sh(#!/bin/sh
d='FOLDER'
printf '%s\n' "$@" > "$d/argv"
env > "$d/env"
cat > "$d/stdin"
stat -L -c %d:%i /dev/fd/3 > "$d/fd3"
grep '^Max core file size' /proc/self/limits | tr -s ' ' > "$d/core"
for n in 4 5; do if [ -e /dev/fd/$n ]; then cat /dev/fd/$n > "$d/fd$n"; fi; done
cat "$d/say" >&2
answer=$(cat "$d/exit")
if [ "$answer" = signal ]; then kill -9 $$; fi
exit "$answer"
)sh";

class LuksToolFake : public project_test::FolderTest {
protected:
    void SetUp() override {
        FolderTest::SetUp();
        std::string fake = kFake;
        fake.replace(fake.find("FOLDER"), 6, root_);
        make_executable("fake", fake);
        make_file("c.madder", "");
        fd_ = ::open(at("c.madder").c_str(), O_RDWR | O_CLOEXEC);
        ASSERT_GE(fd_, 0);
        answer("0", "");
    }

    void TearDown() override {
        ::close(fd_);
        FolderTest::TearDown();
    }

    void make_executable(const std::string& name, const std::string& text) const {
        make_file(name, text);
        ASSERT_EQ(::chmod(at(name).c_str(), 0700), 0);
    }

    // What the fake says and how it exits.
    void answer(const std::string& exit, const std::string& say) const {
        make_file("exit", exit);
        make_file("say", say);
    }

    // The device and inode of the container, as stat writes them.
    std::string container_identity() const {
        struct stat st {};
        EXPECT_EQ(::fstat(fd_, &st), 0);
        return std::to_string(st.st_dev) + ":" + std::to_string(st.st_ino) + "\n";
    }

    LuksTool fake() const { return LuksTool(at("fake")); }

    int fd_ = -1;
};

TEST_F(LuksToolFake, EachCommandGetsItsArgumentsAndItsKeysThroughPipesAlone) {
    using Command = std::function<LuksRun(const LuksTool&, int)>;
    struct Case {
        Command command;
        std::vector<std::string> arguments;
        bool two_keys;
    };
    const std::vector<Case> cases = {
        {[](const LuksTool& t, int fd) { return t.format(fd, kUuid, kKey, kCost); },
         vermilion::luks_format_arguments(kUuid, kCost), false},
        {[](const LuksTool& t, int fd) { return t.add_key(fd, 1, kKey, kNewKey, kCost); },
         vermilion::luks_add_key_arguments(1, kCost), true},
        {[](const LuksTool& t, int fd) { return t.change_password(fd, kKey, kNewKey, kCost); },
         vermilion::luks_change_password_arguments(kCost), true},
        {[](const LuksTool& t, int fd) { return t.kill_password(fd, kKey); },
         vermilion::luks_kill_password_arguments(), false},
    };
    struct rlimit before {};
    ASSERT_EQ(::getrlimit(RLIMIT_CORE, &before), 0);
    for (const Case& c : cases) {
        for (const char* record : {"argv", "env", "stdin", "fd3", "fd4", "fd5", "core"}) {
            std::filesystem::remove(at(record));
        }
        const LuksRun run = c.command(fake(), fd_);
        EXPECT_EQ(run.outcome, LuksOutcome::Done) << run.reason;
        std::string argv;
        for (const std::string& argument : c.arguments) {
            argv += argument + "\n";
        }
        EXPECT_EQ(text_of("argv"), argv);
        EXPECT_EQ(text_of("fd3"), container_identity());
        EXPECT_EQ(text_of("fd4"), kKey);
        EXPECT_EQ(text_of("fd5"), c.two_keys ? kNewKey : "<none>");
        EXPECT_EQ(text_of("stdin"), "");
        // No core dump of cryptsetup, which holds the keys: 1 byte, soft and hard, so the kernel
        // writes no core file and calls no core handler (apport).
        EXPECT_EQ(text_of("core"), "Max core file size 1 1 bytes \n");
        EXPECT_NE(text_of("env").find("LC_ALL=C\n"), std::string::npos);
        for (const std::string& key : {kKey, kNewKey}) {
            EXPECT_EQ(text_of("argv").find(key), std::string::npos);
            EXPECT_EQ(text_of("env").find(key), std::string::npos);
        }
    }
    struct rlimit after {};
    ASSERT_EQ(::getrlimit(RLIMIT_CORE, &after), 0);
    EXPECT_EQ(after.rlim_cur, before.rlim_cur); // the child's alone
    EXPECT_EQ(after.rlim_max, before.rlim_max);
}

TEST_F(LuksToolFake, TheExitStatusAndTheLastLineMakeTheAnswer) {
    struct Case {
        std::string exit;
        std::string say;
        LuksOutcome outcome;
        std::string reason;
    };
    const std::string failed = "cryptsetup failed with exit status ";
    const std::vector<Case> cases = {
        {"2", "No key available with this passphrase.\n", LuksOutcome::WrongKey,
         vermilion::kLuksWrongKeyReason},
        {"1", "WARNING: first\nDevice /dev/fd/3 is too small.\n\n", LuksOutcome::Failed,
         failed + "1: Device /dev/fd/3 is too small."},
        {"3", "", LuksOutcome::Failed, failed + "3"},
        {"5", "\x1b[1mbusy\xc3\xa9", LuksOutcome::Failed, failed + "5: ?[1mbusy??"},
        {"1", std::string(300, 'x'), LuksOutcome::Failed, failed + "1: " + std::string(200, 'x')},
        {"signal", "", LuksOutcome::Failed, "cryptsetup was stopped by a signal"},
    };
    for (const Case& c : cases) {
        answer(c.exit, c.say);
        const LuksRun run = fake().kill_password(fd_, kKey);
        EXPECT_EQ(run.outcome, c.outcome) << c.exit;
        EXPECT_EQ(run.reason, c.reason);
    }
}

TEST_F(LuksToolFake, NothingRunsWithoutTheProgramTheContainerOrRoomForAKey) {
    const LuksRun missing = LuksTool(at("none")).kill_password(fd_, kKey);
    EXPECT_EQ(missing.outcome, LuksOutcome::Failed);
    EXPECT_EQ(missing.reason.rfind("cryptsetup could not be started: ", 0), 0u) << missing.reason;
    const LuksRun no_container = fake().kill_password(-1, kKey);
    EXPECT_EQ(no_container.outcome, LuksOutcome::Failed);
    EXPECT_EQ(no_container.reason, "its descriptor could not be passed on: Bad file descriptor");
    const LuksRun too_long = fake().kill_password(fd_, std::string(PIPE_BUF + 1, 'k'));
    EXPECT_EQ(too_long.outcome, LuksOutcome::Failed);
    EXPECT_EQ(too_long.reason, "a key could not be passed to cryptsetup");
    EXPECT_EQ(text_of("argv"), "<none>");
    // A key as long as a pipe is sure to hold arrives whole.
    EXPECT_EQ(fake().kill_password(fd_, std::string(PIPE_BUF, 'k')).outcome, LuksOutcome::Done);
    EXPECT_EQ(text_of("fd4"), std::string(PIPE_BUF, 'k'));
}

TEST_F(LuksToolFake, CryptsetupIsFoundInItsPlacesAndNeverOnThePath) {
    EXPECT_EQ(vermilion::kCryptsetupPlaces,
              (std::vector<std::string>{"/usr/sbin/cryptsetup", "/sbin/cryptsetup"}));
    const std::string path = g_getenv("PATH") != nullptr ? g_getenv("PATH") : "";
    make_folder("bin");
    make_executable("bin/cryptsetup", "#!/bin/sh\n");
    make_file("plain", "");
    // A cryptsetup on PATH, or in the working folder that an empty PATH element names, is not
    // looked at.
    g_setenv("PATH", (at("bin") + "::").c_str(), TRUE);
    const auto none = LuksTool::find({at("none"), at("plain"), at("bin")});
    const auto placed = LuksTool::find({at("none"), at("fake")});
    g_setenv("PATH", path.c_str(), TRUE);
    ASSERT_FALSE(none);
    EXPECT_EQ(none.error().message, vermilion::kNoCryptsetupReason);
    ASSERT_TRUE(placed);
    EXPECT_EQ(placed.value().program(), at("fake"));
}

} // namespace
