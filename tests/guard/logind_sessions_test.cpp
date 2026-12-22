// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the person's sessions against the fake logind: kept to the person's logins, followed as
// they come and go, their LockedHint, the session of a pid with the display session in its place,
// and a session's screen locked.

#include "apps/vermilion-guard/logind_sessions.h"

#include <gio/gio.h>
#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "fake_logind.h"
#include "test_loop.h"

namespace {

using fake_logind::FakeLogind;
using guard_test::iterate_for;
using guard_test::iterate_until;
using vermilion::LogindSession;
using vermilion::LogindSessions;
using vermilion::Result;

constexpr guint32 kPerson = 1000;
constexpr guint32 kOther = 1001;

class LogindSessionsTest : public ::testing::Test {
protected:
    void SetUp() override {
        bus_ = fake_.connect();
        ASSERT_NE(bus_, nullptr);
        fake_.add_session({"2", kPerson, "user", "wayland", 1234, false}, false);
        fake_.add_session({"1", kPerson, "manager", "unspecified", 286, false}, false);
        fake_.add_session({"5", kOther, "user", "x11", 999, false}, false);
        fake_.add_session({"c3", kPerson, "greeter", "x11", 777, false}, false);
    }

    void TearDown() override {
        sessions_.reset();
        g_clear_object(&bus_);
    }

    // Makes and starts the sessions, their events written into told_, and waits for the list.
    void start() {
        sessions_ = std::make_unique<LogindSessions>(
            bus_, kPerson,
            vermilion::LogindSessionsEvents{
                [this](const LogindSession& s) { told_.push_back("added " + s.id); },
                [this](const std::string& id) { told_.push_back("removed " + id); },
                [this](const std::string& id, bool locked) {
                    told_.push_back("locked " + id + (locked ? " true" : " false"));
                }},
            1000);
        sessions_->start();
        ASSERT_TRUE(iterate_until([this] { return sessions_->sessions().size() == 1; }, 5000));
    }

    // What session_of(`pid`) gives.
    Result<LogindSession> session_of(guint32 pid) {
        std::optional<Result<LogindSession>> answer;
        sessions_->session_of(pid, [&](Result<LogindSession> found) { answer = found; });
        EXPECT_TRUE(iterate_until([&] { return answer.has_value(); }, 5000));
        return answer.value_or(Result<LogindSession>::err(vermilion::Error{"no answer"}));
    }

    FakeLogind fake_;
    GDBusConnection* bus_ = nullptr;
    std::unique_ptr<LogindSessions> sessions_;
    std::vector<std::string> told_;
};

TEST_F(LogindSessionsTest, KnowsOnlyThePersonsLogins) {
    start();
    const LogindSession& session = sessions_->sessions().at("2");
    EXPECT_EQ(session.id, "2");
    EXPECT_EQ(session.path, FakeLogind::session_path("2"));
    EXPECT_EQ(session.uid, kPerson);
    EXPECT_EQ(session.type, "wayland");
    EXPECT_EQ(session.leader, 1234u);
    EXPECT_FALSE(session.locked_hint);
    iterate_for(50);
    EXPECT_EQ(sessions_->sessions().size(), 1u);
    EXPECT_TRUE(told_.empty());
}

TEST_F(LogindSessionsTest, FollowsThePersonsLoginsAsTheyComeAndGo) {
    start();
    fake_.add_session({"7", kOther, "user", "tty", 50, false}, true);
    fake_.add_session({"8", kPerson, "background", "unspecified", 51, false}, true);
    fake_.add_session({"9", kPerson, "user", "tty", 52, true}, true);
    ASSERT_TRUE(iterate_until([this] { return !told_.empty(); }, 5000));
    iterate_for(50);
    EXPECT_EQ(told_, std::vector<std::string>{"added 9"});
    EXPECT_TRUE(sessions_->sessions().at("9").locked_hint);
    fake_.remove_session("7");
    fake_.remove_session("9");
    fake_.remove_session("2");
    ASSERT_TRUE(iterate_until([this] { return told_.size() == 3; }, 5000));
    iterate_for(50);
    EXPECT_EQ(told_, (std::vector<std::string>{"added 9", "removed 9", "removed 2"}));
    EXPECT_TRUE(sessions_->sessions().empty());
}

TEST_F(LogindSessionsTest, ALoginThatEndsWhileAskedAboutIsNeitherAddedNorRemoved) {
    start();
    fake_.add_session({"9", kPerson, "user", "tty", 52, false}, true);
    fake_.remove_session("9");
    iterate_for(200);
    EXPECT_TRUE(told_.empty());
    EXPECT_EQ(sessions_->sessions().count("9"), 0u);
}

TEST_F(LogindSessionsTest, FollowsTheLockedHintOfThePersonsLogins) {
    start();
    fake_.set_locked_hint("2", true);
    fake_.set_locked_hint("2", true);
    fake_.set_locked_hint("5", true);
    ASSERT_TRUE(iterate_until([this] { return !told_.empty(); }, 5000));
    iterate_for(50);
    EXPECT_EQ(told_, std::vector<std::string>{"locked 2 true"});
    EXPECT_TRUE(sessions_->sessions().at("2").locked_hint);
    fake_.set_locked_hint("2", false);
    ASSERT_TRUE(iterate_until([this] { return told_.size() == 2; }, 5000));
    EXPECT_EQ(told_.back(), "locked 2 false");
}

TEST_F(LogindSessionsTest, AsksLogindForTheSessionOfAProcess) {
    start();
    fake_.set_session_of(4242, "2");
    const Result<LogindSession> session = session_of(4242);
    ASSERT_TRUE(session.is_ok()) << session.error().message;
    EXPECT_EQ(session.value().id, "2");
    EXPECT_EQ(session.value().leader, 1234u);
}

TEST_F(LogindSessionsTest, TakesTheDisplaySessionWhenTheProcessHasNoLoginOfItsOwn) {
    start();
    fake_.add_session({"6", kPerson, "user", "x11", 60, false}, false);
    fake_.set_display(kPerson, "6");
    fake_.set_session_of(4343, "1"); // the user manager's own session (logind 259 and later)
    fake_.set_session_of(4444, "5"); // another person's
    for (const guint32 pid : {4242u, 4343u, 4444u}) { // 4242: in a scope of the user manager
        const Result<LogindSession> session = session_of(pid);
        ASSERT_TRUE(session.is_ok()) << pid << ": " << session.error().message;
        EXPECT_EQ(session.value().id, "6") << pid;
    }
    EXPECT_EQ(sessions_->sessions().count("6"), 1u) << "known from then on";
    fake_.remove_session("6");
    ASSERT_TRUE(iterate_until([this] { return !told_.empty(); }, 5000));
    EXPECT_EQ(told_, std::vector<std::string>{"removed 6"});
}

// GetSessionByPID named a session that ended before its properties came: the IDE's own session
// has gone, which is not the display session.
TEST_F(LogindSessionsTest, ASessionThatEndsBeforeItsPropertiesComeIsNotTheDisplaySession) {
    start();
    fake_.set_display(kPerson, "2");
    fake_.set_session_of(4545, "9"); // logind names it, but serves no such session
    const Result<LogindSession> session = session_of(4545);
    EXPECT_FALSE(session.is_ok()) << session.value().id;
}

// A ListSessions that fails at the start (logind restarting) is asked again until it answers.
TEST_F(LogindSessionsTest, ListsAgainWhenTheFirstListFails) {
    fake_.leave();
    sessions_ =
        std::make_unique<LogindSessions>(bus_, kPerson, vermilion::LogindSessionsEvents{}, 300);
    sessions_->start();
    iterate_for(200);
    EXPECT_TRUE(sessions_->sessions().empty());
    fake_.come_back(); // with its sessions
    EXPECT_TRUE(iterate_until([this] { return sessions_->sessions().size() == 1; }, 5000));
}

TEST_F(LogindSessionsTest, FailsWhenThereIsNeitherALoginNorADisplaySession) {
    start();
    const Result<LogindSession> unknown_user = session_of(4242);
    ASSERT_FALSE(unknown_user.is_ok());
    EXPECT_EQ(unknown_user.error().message, "logind's GetUser failed: 1000 is unknown");
    fake_.set_display(kPerson, "");
    const Result<LogindSession> no_display = session_of(4242);
    ASSERT_FALSE(no_display.is_ok());
    EXPECT_EQ(no_display.error().message, "logind knows no session of the person's for it");
    fake_.set_display(kPerson, "c3");
    const Result<LogindSession> greeter = session_of(4242);
    ASSERT_FALSE(greeter.is_ok());
    EXPECT_EQ(greeter.error().message, "logind's session is not one of the person's logins");
}

TEST_F(LogindSessionsTest, LocksTheScreenOfASession) {
    start();
    std::optional<vermilion::Status> done;
    const LogindSession session = sessions_->sessions().at("2");
    sessions_->lock(session, [&](vermilion::Status status) { done = status; });
    ASSERT_TRUE(iterate_until([&] { return done.has_value(); }, 5000));
    EXPECT_TRUE(done->is_ok());
    EXPECT_EQ(fake_.locked(), std::vector<std::string>{"2"});
    fake_.remove_session("2");
    done.reset();
    sessions_->lock(session, [&](vermilion::Status status) { done = status; });
    ASSERT_TRUE(iterate_until([&] { return done.has_value(); }, 5000));
    ASSERT_FALSE(done->is_ok());
    EXPECT_EQ(done->error().message.rfind("logind's Lock failed: ", 0), 0u)
        << done->error().message;
    sessions_->lock(session); // with no `done`, nothing is called
    iterate_for(50);
}

TEST_F(LogindSessionsTest, AnswersNothingOnceGoneEvenFromInsideItsOwnEvent) {
    start();
    bool answered = false;
    sessions_->session_of(4242, [&](Result<LogindSession>) { answered = true; });
    sessions_.reset();
    iterate_for(200);
    EXPECT_FALSE(answered);
    sessions_ = std::make_unique<LogindSessions>(
        bus_, kPerson,
        vermilion::LogindSessionsEvents{
            [this](const LogindSession&) { sessions_.reset(); }, {}, {}},
        1000);
    sessions_->start();
    // Once the list has come, logind's name owner is known and SessionNew is followed (GDBus
    // drops a signal of a well-known name until it knows the owner): R1e-7's race.
    ASSERT_TRUE(iterate_until([this] { return sessions_->sessions().size() == 1; }, 5000));
    fake_.add_session({"9", kPerson, "user", "tty", 52, false}, true);
    EXPECT_TRUE(iterate_until([this] { return sessions_ == nullptr; }, 5000));
}

// systemd 256 and later: a systemd-homed login is "user-incomplete" until it is unlocked, a
// login with an area "user-light"; each can be locked. Never the manager, a greeter, the lock
// screen or a background session.
TEST(ParseLogindSessionTest, TakesEveryInteractiveClassOfLogin) {
    const std::vector<std::pair<std::string, bool>> classes = {
        {"user", true},           {"user-early", true},        {"user-incomplete", true},
        {"user-light", true},     {"user-early-light", true},  {"manager", false},
        {"manager-early", false}, {"greeter", false},          {"lock-screen", false},
        {"background", false},    {"background-light", false}, {"", false},
        {"users", false},
    };
    for (const auto& [name, taken] : classes) {
        const std::string text = "{'Id': <'4'>, 'User': <(uint32 1000, objectpath '/u')>, "
                                 "'Class': <'" +
                                 name +
                                 "'>, 'Type': <'x11'>, "
                                 "'Leader': <uint32 7>, 'LockedHint': <false>}";
        g_autoptr(GVariant) properties =
            g_variant_parse(nullptr, text.c_str(), nullptr, nullptr, nullptr);
        ASSERT_NE(properties, nullptr) << text;
        EXPECT_EQ(vermilion::parse_logind_session(properties, "/s/4", kPerson).has_value(), taken)
            << name;
    }
}

TEST(ParseLogindSessionTest, TakesOnlyALoginOfThePersonWithEveryPropertyOfItsType) {
    const char* good = "{'Id': <'4'>, 'User': <(uint32 1000, objectpath '/u')>, 'Class': "
                       "<'user'>, 'Type': <'x11'>, 'Leader': <uint32 7>, 'LockedHint': <true>}";
    struct Row {
        std::string text;
        guint32 uid;
        bool taken;
    };
    const std::vector<Row> table = {
        {good, kPerson, true},
        {good, kOther, false},
        {"{'Id': <'4'>, 'User': <(uint32 1000, objectpath '/u')>, 'Class': <'manager'>, "
         "'Type': <'x11'>, 'Leader': <uint32 7>, 'LockedHint': <true>}",
         kPerson, false},
        {"{'Id': <'4'>, 'User': <(uint32 1000, objectpath '/u')>, 'Class': <'user'>, "
         "'Type': <'x11'>, 'LockedHint': <true>}",
         kPerson, false},
        {"{'Id': <'4'>, 'User': <(uint32 1000, objectpath '/u')>, 'Class': <'user'>, "
         "'Type': <'x11'>, 'Leader': <'7'>, 'LockedHint': <true>}",
         kPerson, false},
        {"{'Id': <4>, 'User': <(uint32 1000, objectpath '/u')>, 'Class': <'user'>, "
         "'Type': <'x11'>, 'Leader': <uint32 7>, 'LockedHint': <true>}",
         kPerson, false},
        {"('not', 'a dictionary')", kPerson, false},
    };
    for (const Row& row : table) {
        g_autoptr(GVariant) properties =
            g_variant_parse(nullptr, row.text.c_str(), nullptr, nullptr, nullptr);
        ASSERT_NE(properties, nullptr) << row.text;
        const std::optional<LogindSession> session =
            vermilion::parse_logind_session(properties, "/s/4", row.uid);
        EXPECT_EQ(session.has_value(), row.taken) << row.text;
        if (session) {
            EXPECT_EQ(session->id, "4");
            EXPECT_EQ(session->path, "/s/4");
            EXPECT_EQ(session->type, "x11");
            EXPECT_EQ(session->leader, 7u);
            EXPECT_TRUE(session->locked_hint);
            EXPECT_EQ(session->state, "");
        }
    }
    g_autoptr(GVariant) closing = g_variant_parse(
        nullptr,
        "{'Id': <'4'>, 'User': <(uint32 1000, objectpath '/u')>, 'Class': <'user'>, 'Type': "
        "<'x11'>, 'Leader': <uint32 7>, 'LockedHint': <false>, 'State': <'closing'>}",
        nullptr, nullptr, nullptr);
    ASSERT_NE(closing, nullptr);
    EXPECT_EQ(vermilion::parse_logind_session(closing, "/s/4", kPerson)->state, "closing");
}

} // namespace
