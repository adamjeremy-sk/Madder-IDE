// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the idle source's choice: the kinds to try for each desktop, the display names taken as
// local, the IDE's own input counted beside a source, and the chooser trying fake sources.

#include <gtest/gtest.h>

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "apps/vermilion-guard/idle_choice.h"
#include "apps/vermilion-guard/idle_wayland.h"
#include "apps/vermilion-guard/idle_x11.h"

namespace {

using vermilion::IdleChooser;
using vermilion::IdleChooserEvents;
using vermilion::IdleKind;
using vermilion::IdleSource;
using vermilion::IdleSourceEvents;
using vermilion::Status;

constexpr IdleKind kGnome = IdleKind::Gnome;
constexpr IdleKind kWayland = IdleKind::Wayland;
constexpr IdleKind kX11 = IdleKind::X11;

struct KindsCase {
    const char* name;
    const char* desktop;
    const char* session_type;
    const char* display;
    const char* wayland_display;
    std::vector<IdleKind> kinds;
};

class IdleKindsTest : public ::testing::TestWithParam<KindsCase> {};

TEST_P(IdleKindsTest, AreTriedInTheirOrder) {
    vermilion::GuardIde ide;
    ide.desktop = GetParam().desktop;
    ide.session_type = GetParam().session_type;
    ide.display = GetParam().display;
    ide.wayland_display = GetParam().wayland_display;
    EXPECT_EQ(vermilion::idle_kinds_to_try(ide), GetParam().kinds);
}

INSTANTIATE_TEST_SUITE_P(
    Desktops, IdleKindsTest,
    ::testing::Values(
        KindsCase{
            "UbuntuOnWayland", "ubuntu:GNOME", "wayland", ":0", "wayland-0", {kGnome, kWayland}},
        KindsCase{"UbuntuOnXorg", "ubuntu:GNOME", "x11", ":0", "", {kGnome, kX11}},
        KindsCase{"GnomeFlashback", "GNOME-Flashback:GNOME", "x11", ":0", "", {kGnome, kX11}},
        // KWin's notice only with the IDE's option for it (R1d-3): see KdeIdleNoticeTest.
        KindsCase{"PlasmaOnWayland", "KDE", "wayland", ":1", "wayland-0", {}},
        KindsCase{"PlasmaOnX11", "KDE", "x11", ":0", "", {kX11}},
        KindsCase{"Xfce", "XFCE", "x11", ":0.0", "", {kX11}},
        // Xwayland's display sees only the input of X windows: never X11 in a Wayland session.
        KindsCase{"SwayWithXwayland", "sway", "wayland", ":0", "wayland-1", {kWayland}},
        // Desktop names are case-sensitive (the XDG menu specification registers "GNOME").
        KindsCase{"ALowerCaseGnomeIsNotGnome", "gnome", "x11", ":0", "", {kX11}},
        KindsCase{"X11WithoutADisplay", "XFCE", "x11", "", "", {}},
        // A name from the IDE may come from a hostile program: only local names count.
        KindsCase{"X11WithARemoteDisplay", "XFCE", "x11", "otherhost:0", "", {}},
        KindsCase{"WaylandWithAPathThatIsNotAbsolute", "sway", "wayland", "", "run/wayland-0", {}},
        KindsCase{"WaylandWithAnAbsolutePath",
                  "sway",
                  "wayland",
                  "",
                  "/run/user/1000/wayland-0",
                  {kWayland}},
        // startx from a console: logind calls the session "tty".
        KindsCase{"StartxSession", "", "tty", ":0", "", {}},
        KindsCase{"NothingKnown", "", "", "", "", {}}),
    [](const ::testing::TestParamInfo<KindsCase>& info) { return info.param.name; });

TEST(KdeIdleNoticeTest, IsUsedOnKdesWaylandSessionOnlyWhenTheIdeAsks) {
    vermilion::GuardIde ide;
    ide.desktop = "KDE";
    ide.session_type = "wayland";
    ide.display = ":1";
    ide.wayland_display = "wayland-0";
    EXPECT_TRUE(vermilion::is_kde_wayland(ide));
    EXPECT_EQ(vermilion::idle_kinds_to_try(ide), std::vector<IdleKind>{});
    ide.kde_idle_notice = true;
    EXPECT_EQ(vermilion::idle_kinds_to_try(ide), std::vector<IdleKind>{kWayland});
    // KDE on X11 has raw input, whatever the option says; other desktops are not KDE.
    ide.session_type = "x11";
    ide.wayland_display.clear();
    EXPECT_FALSE(vermilion::is_kde_wayland(ide));
    EXPECT_EQ(vermilion::idle_kinds_to_try(ide), std::vector<IdleKind>{kX11});
    ide.desktop = "sway";
    ide.wayland_display = "wayland-1";
    EXPECT_FALSE(vermilion::is_kde_wayland(ide));
}

TEST(KdeIdleNoticeTest, LocksOnceTheIdesOwnInputIsAnHourOld) {
    constexpr std::int64_t kMinuteUs = 60 * 1000 * 1000;
    // With 5 lock minutes the last input is held at the IDE's own plus 55 minutes, so the lock
    // comes an hour after it; a notice that says less counts as it is.
    EXPECT_EQ(vermilion::kde_notice_last_input_us(500 * kMinuteUs, 10 * kMinuteUs, 5),
              65 * kMinuteUs);
    EXPECT_EQ(vermilion::kde_notice_last_input_us(20 * kMinuteUs, 10 * kMinuteUs, 5),
              20 * kMinuteUs);
    EXPECT_EQ(vermilion::kde_notice_last_input_us(500 * kMinuteUs, 10 * kMinuteUs, 60),
              10 * kMinuteUs);
    // A setting outside 1 to 60 counts as the default, 5.
    EXPECT_EQ(vermilion::kde_notice_last_input_us(500 * kMinuteUs, 0, 0), 55 * kMinuteUs);
}

struct NameCase {
    const char* name;
    bool x11;     // is_local_x11_display()
    bool wayland; // is_local_wayland_display()
};

TEST(LocalDisplayNameTest, AcceptsOnlyNamesOfThisComputer) {
    const NameCase cases[] = {
        {":0", true, true},
        {":12.3", true, true},
        {":", false, true},
        {"", false, false},
        {"otherhost:0", false, true},
        {"unix:0", false, true},
        {":0.", false, true},
        {":.0", false, true},
        {":0.1.2", false, true},
        {":-1", false, true},
        {"wayland-0", false, true},
        {"/run/user/1000/wayland-0", false, true},
        {"run/wayland-0", false, false},
        {"../wayland-0", false, false},
    };
    for (const NameCase& c : cases) {
        EXPECT_EQ(vermilion::is_local_x11_display(c.name), c.x11) << '"' << c.name << '"';
        EXPECT_EQ(vermilion::is_local_wayland_display(c.name), c.wayland) << '"' << c.name << '"';
    }
}

// A source the test answers for itself; it writes down when it was made and destroyed.
class FakeSource final : public IdleSource {
public:
    FakeSource(IdleKind kind, std::vector<IdleKind>& destroyed)
        : kind_(kind), destroyed_(destroyed) {}
    ~FakeSource() override { destroyed_.push_back(kind_); }

    IdleKind kind() const override { return kind_; }
    void start(IdleSourceEvents events) override { events_ = std::move(events); }
    bool working() const override { return working_; }
    std::int64_t last_input_us(std::int64_t /*now_us*/) const override { return last_input_; }

    // Its answer to start(), as from the main loop.
    void answer(const Status& status) {
        working_ = status.is_ok();
        const auto started = events_.started;
        started(status); // may destroy the source
    }
    void stop(const std::string& reason) {
        working_ = false;
        const auto stopped = events_.stopped;
        stopped(reason);
    }

    std::int64_t last_input_ = 0;

private:
    IdleKind kind_;
    std::vector<IdleKind>& destroyed_;
    IdleSourceEvents events_;
    bool working_ = false;
};

Status refused(const char* reason) {
    return Status::err(vermilion::Error{reason});
}

struct CombinedCase {
    const char* name;
    bool source;
    bool working;
    std::int64_t source_input;
    std::int64_t ide_input;
    std::int64_t combined;
};

class CombinedInputTest : public ::testing::TestWithParam<CombinedCase> {};

TEST_P(CombinedInputTest, IsTheLaterOfTheWorkingSourceAndTheIde) {
    std::vector<IdleKind> destroyed;
    FakeSource source(kX11, destroyed);
    source.last_input_ = GetParam().source_input;
    if (GetParam().working) {
        source.start(IdleSourceEvents{[](const Status&) {}, nullptr});
        source.answer(vermilion::ok_status());
    }
    const IdleSource* given = GetParam().source ? &source : nullptr;
    EXPECT_EQ(vermilion::combined_last_input_us(given, GetParam().ide_input, 999),
              GetParam().combined);
}

INSTANTIATE_TEST_SUITE_P(
    Inputs, CombinedInputTest,
    ::testing::Values(CombinedCase{"NoSource", false, false, 0, 50, 50},
                      CombinedCase{"TheSourceIsLater", true, true, 70, 50, 70},
                      CombinedCase{"TheIdeIsLater", true, true, 30, 50, 50},
                      // A source that stopped or never started counts for nothing.
                      CombinedCase{"ASourceNotWorking", true, false, 70, 50, 50}),
    [](const ::testing::TestParamInfo<CombinedCase>& info) { return info.param.name; });

// A chooser over fake sources, and what it told.
class IdleChooserTest : public ::testing::Test {
protected:
    std::unique_ptr<IdleChooser> chooser(std::vector<IdleKind> kinds) {
        IdleChooserEvents events;
        events.failed = [this](IdleKind kind, const std::string& reason) {
            failed_.emplace_back(kind, reason);
        };
        events.chosen = [this](const IdleSource* source) {
            ++chosen_count_;
            chosen_ = source;
        };
        events.stopped = [this](const std::string& reason) { stopped_ = reason; };
        return std::make_unique<IdleChooser>(std::move(kinds), maker(), std::move(events));
    }

    // Makes fake sources and writes them down.
    vermilion::IdleSourceMaker maker() {
        return [this](IdleKind kind) {
            made_.push_back(kind);
            auto source = std::make_unique<FakeSource>(kind, destroyed_);
            sources_[kind] = source.get();
            return source;
        };
    }

    std::vector<IdleKind> made_;
    std::vector<IdleKind> destroyed_;
    std::map<IdleKind, FakeSource*> sources_; // valid until destroyed_ names them
    std::vector<std::pair<IdleKind, std::string>> failed_;
    int chosen_count_ = 0;
    const IdleSource* chosen_ = nullptr;
    std::string stopped_;
};

TEST_F(IdleChooserTest, KeepsTheFirstThatStartsAndTriesNoMore) {
    auto choice = chooser({kGnome, kWayland, kX11});
    choice->start();
    EXPECT_EQ(made_, (std::vector<IdleKind>{kGnome})); // one at a time
    EXPECT_EQ(chosen_count_, 0);
    sources_[kGnome]->answer(refused("no Mutter"));
    EXPECT_EQ(destroyed_, (std::vector<IdleKind>{kGnome}));
    EXPECT_EQ(made_, (std::vector<IdleKind>{kGnome, kWayland}));
    sources_[kWayland]->last_input_ = 70;
    sources_[kWayland]->answer(vermilion::ok_status());
    EXPECT_EQ(made_, (std::vector<IdleKind>{kGnome, kWayland}));
    ASSERT_EQ(failed_.size(), 1u);
    EXPECT_EQ(failed_[0], std::make_pair(kGnome, std::string("no Mutter")));
    EXPECT_EQ(chosen_count_, 1);
    EXPECT_EQ(chosen_, sources_[kWayland]);
    EXPECT_EQ(choice->source(), sources_[kWayland]);
    EXPECT_EQ(choice->last_input_us(50, 999), 70);
    EXPECT_EQ(choice->last_input_us(90, 999), 90);
}

TEST_F(IdleChooserTest, ChoosesNoneWhenEveryKindFails) {
    auto choice = chooser({kWayland, kX11});
    choice->start();
    sources_[kWayland]->answer(refused("only version 1"));
    sources_[kX11]->answer(refused("no XInput 2"));
    EXPECT_EQ(made_, (std::vector<IdleKind>{kWayland, kX11}));
    EXPECT_EQ(destroyed_, (std::vector<IdleKind>{kWayland, kX11}));
    ASSERT_EQ(failed_.size(), 2u);
    EXPECT_EQ(failed_[1], std::make_pair(kX11, std::string("no XInput 2")));
    EXPECT_EQ(chosen_count_, 1);
    EXPECT_EQ(chosen_, nullptr);
    EXPECT_EQ(choice->source(), nullptr);
    EXPECT_EQ(choice->last_input_us(50, 999), 50); // the IDE's own input only
}

TEST_F(IdleChooserTest, TellsTheStopAndCountsOnlyTheIdesInputAfter) {
    auto choice = chooser({kX11});
    choice->start();
    sources_[kX11]->last_input_ = 70;
    sources_[kX11]->answer(vermilion::ok_status());
    EXPECT_EQ(choice->last_input_us(50, 999), 70);
    sources_[kX11]->stop("display gone");
    EXPECT_EQ(stopped_, "display gone");
    EXPECT_EQ(choice->source(), nullptr);
    EXPECT_EQ(choice->last_input_us(50, 999), 50);
    EXPECT_EQ(made_.size(), 1u); // it does not try again
}

TEST_F(IdleChooserTest, TriesNothingWithNoKinds) {
    auto choice = chooser({});
    choice->start();
    EXPECT_TRUE(made_.empty());
    EXPECT_EQ(chosen_count_, 0);
    EXPECT_EQ(choice->last_input_us(50, 999), 50);
}

TEST_F(IdleChooserTest, MayBeDestroyedInsideItsCallbacks) {
    std::unique_ptr<IdleChooser> choice;
    IdleChooserEvents events;
    events.failed = [&](IdleKind, const std::string&) { choice.reset(); };
    choice = std::make_unique<IdleChooser>(std::vector<IdleKind>{kGnome, kX11}, maker(),
                                           std::move(events));
    choice->start();
    sources_[kGnome]->answer(refused("no Mutter"));
    EXPECT_EQ(choice, nullptr);
    EXPECT_EQ(made_, (std::vector<IdleKind>{kGnome})); // nothing more was started
    EXPECT_EQ(destroyed_, (std::vector<IdleKind>{kGnome}));
}

} // namespace
