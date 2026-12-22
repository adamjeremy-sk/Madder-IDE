// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of a drive's URI prefixes: made from mount points as GLib writes file URIs, the two mount
// points of the login check, and URIs under them or not, through links only where links into a
// drive live.

#include "apps/vermilion-guard/trace_prefixes.h"

#include <glib.h>
#include <glib/gstdio.h>
#include <gtest/gtest.h>
#include <unistd.h>

#include <string>
#include <utility>
#include <vector>

namespace {

using vermilion::drive_mount_points;
using vermilion::drive_uri_prefix;
using vermilion::uri_is_under;

TEST(TracePrefixes, ADrivesPrefixIsItsFileUriAndASlash) {
    const std::vector<std::pair<std::string, std::string>> cases = {
        {"/run/media/someone/0f3a7c1e", "file:///run/media/someone/0f3a7c1e/"},
        {"/media/someone/0f3a7c1e/", "file:///media/someone/0f3a7c1e/"},
        {"/media/s o#m%e/0f3a7c1e", "file:///media/s%20o%23m%25e/0f3a7c1e/"},
        {"/media/\xc3\xa9t\xc3\xa9/0f3a7c1e", "file:///media/%C3%A9t%C3%A9/0f3a7c1e/"},
        {"relative/0f3a7c1e", ""},
        {"", ""},
    };
    for (const auto& [mount_point, prefix] : cases) {
        EXPECT_EQ(drive_uri_prefix(mount_point), prefix) << mount_point;
    }
}

TEST(TracePrefixes, TheLoginCheckLooksUnderBothMountBases) {
    EXPECT_EQ(drive_mount_points("someone", "0f3a7c1e"),
              (std::vector<std::string>{"/media/someone/0f3a7c1e", "/run/media/someone/0f3a7c1e"}));
    const std::vector<std::pair<std::string, std::string>> refused = {
        {"", "0f3a7c1e"},        {".", "0f3a7c1e"},        {"..", "0f3a7c1e"},
        {"a/b", "0f3a7c1e"},     {"someone", ""},          {"someone", "0F3A7C1E"},
        {"someone", "0f3a7c1"},  {"someone", "0f3a7c1e0"}, {"someone", "../../.."},
        {"someone", "0f3a7c1g"},
    };
    for (const auto& [user, digits] : refused) {
        EXPECT_TRUE(drive_mount_points(user, digits).empty()) << user << " " << digits;
    }
}

TEST(TracePrefixes, AUriIsUnderAPrefixOrIsItsFolder) {
    const std::string prefix = "file:///run/media/u/0f3a7c1e/";
    const std::vector<std::pair<std::string, bool>> cases = {
        {"file:///run/media/u/0f3a7c1e/a.txt", true},
        {"file:///run/media/u/0f3a7c1e/src/deep/b.cpp", true},
        {"file:///run/media/u/0f3a7c1e/", true},
        {"file:///run/media/u/0f3a7c1e", true},
        {"file:///run/media/u/0f3a7c1e2/a.txt", false},
        {"file:///run/media/u/0f3a7c1", false},
        {"file:///home/u/a.txt", false},
        {"", false},
    };
    for (const auto& [uri, under] : cases) {
        EXPECT_EQ(uri_is_under(uri, prefix), under) << uri;
    }
    EXPECT_TRUE(vermilion::uri_is_under_any("file:///media/u/0f3a7c1e/a",
                                            {"file:///x/", "file:///media/u/0f3a7c1e/"}, ""));
    EXPECT_FALSE(vermilion::uri_is_under_any("file:///media/u/0f3a7c1e/a", {}, ""));
}

TEST(TracePrefixes, AUriInAFolderUdisksNumberedAfterTheDigitsIsUnderItsPrefix) {
    const std::string prefix = "file:///media/u/0f3a7c1e/";
    const std::vector<std::pair<std::string, bool>> cases = {
        {"file:///media/u/0f3a7c1e1/a.txt", true},
        {"file:///media/u/0f3a7c1e12/src/b.cpp", true},
        {"file:///media/u/0f3a7c1e7", true},
        {"file:///media/u/0f3a7c1e/a.txt", false}, // uri_is_under()'s, not this one's
        {"file:///media/u/0f3a7c1ex/a.txt", false},
        {"file:///media/u/0f3a7c1e1x/a.txt", false},
        {"file:///media/u/0f3a7c1e-1/a.txt", false},
        {"file:///media/u/0f3a7c1f1/a.txt", false},
        {"file:///media/v/0f3a7c1e1/a.txt", false},
    };
    for (const auto& [uri, under] : cases) {
        EXPECT_EQ(vermilion::uri_is_under_numbered(uri, prefix), under) << uri;
    }
    // Only a folder named by a container's digits is numbered.
    EXPECT_FALSE(vermilion::uri_is_under_numbered("file:///media/u/a1/x", "file:///media/u/a/"));
    EXPECT_FALSE(vermilion::uri_is_under_numbered("file:///media/u/0f3a7c1e1/x", ""));
    EXPECT_FALSE(vermilion::uri_is_under_numbered("file:///media/u/0f3a7c1e1/x",
                                                  "file:///media/u/0f3a7c1e"));
    EXPECT_TRUE(vermilion::uri_is_under_any("file:///media/u/0f3a7c1e3/a", {prefix}, ""));
}

TEST(TracePrefixes, APrefixNotMadeForADriveNamesNothing) {
    for (const std::string prefix : {"", "/", "file:", "file://", "file:///", "file:///run/media",
                                     "http:///run/media/", "run/media/"}) {
        EXPECT_FALSE(uri_is_under("file:///run/media/u/0f3a7c1e/a.txt", prefix)) << prefix;
        EXPECT_FALSE(uri_is_under("", prefix)) << prefix;
    }
}

TEST(TracePrefixes, OtherSpellingsOfAPathOnTheDriveAreUnderItsPrefix) {
    const std::string prefix = "file:///run/media/u/0f3a7c1e/";
    const std::vector<std::pair<std::string, bool>> cases = {
        {"file://localhost/run/media/u/0f3a7c1e/a.txt", true},
        {"file://LocalHost/run/media/u/0f3a7c1e/a.txt", true},
        {"file:///run/media//u/0f3a7c1e/a.txt", true},
        {"file:///run/media/u/./0f3a7c1e/a.txt", true},
        {"file:///run/media/x/../u/0f3a7c1e/a.txt", true},
        {"file:///run/media/u/%30f3a7c1e/a.txt", true},
        {"file:///run/media/u/0f3a7c1%65/a.txt", true},
        {"FILE:///run/media/u/0f3a7c1e/a.txt", true},
        {"file:/run/media/u/0f3a7c1e/a.txt", true},
        {"file:///run/media/u/0f3a7c1e//", true},
        {"file:///run/media/u/0f3a7c1e/.", true},
        {"file:///run/media/u/0f3a7c1e/a#b.txt", true}, // GLib refuses it
        // GLib refuses an escaped slash: decoded by hand (S3c-4).
        {"file:///run%2Fmedia%2Fu%2F0f3a7c1e%2Fa.txt", true},
        {"file:///run%2fmedia/u%2f0f3a7c1e", true},
        {"FILE://localhost/run%2Fmedia/u/0f3a7c1e/a%zz%2", true},
        {"file:%2Frun%2Fmedia%2Fu%2F0f3a7c1e%2Fa.txt", true},
        {"file:///run/media/u/0f3a7c1e%2Fa.txt", true},
        {"file:///run/media/u/0f3a7c1e%2F..%2Fx.txt", false},
        {"file:///run%2Fmedia%2Fu%2F0f3a7c1e2%2Fa.txt", false},
        {"file:///run%2Fmedia%2Fu%2F0f3a7c1e%00%2Fa.txt", false},
        {"file://elsewhere.example/run%2Fmedia/u/0f3a7c1e/a.txt", false},
        {"trash:///run%2Fmedia/u/0f3a7c1e/a.txt", false},
        {"file:run%2Fmedia/u/0f3a7c1e/a.txt", false},
        {"file:///run/media/u/0f3a7c1e/../x.txt", false},
        {"file:///run/media/u/0f3a7c1e/../0f3a7c1e2/a.txt", false},
        {"file:///run/media/u/0f3a7c1e2/a.txt", false},
        {"file://elsewhere.example/run/media/u/0f3a7c1e/a.txt", false},
        {"file:///run/media/u/0f3a7c1e%00/a.txt", false},
    };
    for (const auto& [uri, under] : cases) {
        EXPECT_EQ(uri_is_under(uri, prefix), under) << uri;
    }
    const std::string spaced = drive_uri_prefix("/run/media/Jos\xc3\xa9 M/0f3a7c1e");
    ASSERT_EQ(spaced, "file:///run/media/Jos%C3%A9%20M/0f3a7c1e/");
    for (const std::string uri : {"file:///run/media/Jos%c3%a9%20M/0f3a7c1e/a",
                                  "file:///run/media/Jos\xc3\xa9%20M/0f3a7c1e/a",
                                  "file:///run/media/Jos\xc3\xa9 M/0f3a7c1e/a"}) {
        EXPECT_TRUE(uri_is_under(uri, spaced)) << uri;
    }
    // A folder udisks numbered, spelled otherwise, and a path that climbs out of it.
    const std::string media = "file:///media/u/0f3a7c1e/";
    EXPECT_TRUE(vermilion::uri_is_under_numbered("file://localhost/media/u/0f3a7c1e1/a", media));
    EXPECT_TRUE(vermilion::uri_is_under_numbered("file:///media/u/%30f3a7c1e1/a", media));
    EXPECT_TRUE(vermilion::uri_is_under_numbered("file:///media//u/0f3a7c1e12", media));
    EXPECT_FALSE(vermilion::uri_is_under_numbered("file:///media/u/0f3a7c1e1/../x", media));
    // A prefix whose path is the root names nothing, however it is spelled.
    EXPECT_FALSE(uri_is_under("file:///run/a", "file:///run/../"));
    EXPECT_FALSE(uri_is_under("file:///run/a", "file:///./"));
}

// A folder of links made for one test, removed with its links at the end.
class LinkFolder {
public:
    LinkFolder() : path_(g_dir_make_tmp("trace-prefixes-XXXXXX", nullptr)) {}
    ~LinkFolder() {
        for (const std::string& each : made_) {
            unlink(each.c_str());
            rmdir(each.c_str());
        }
        rmdir(path_.c_str());
    }
    LinkFolder(const LinkFolder&) = delete;
    LinkFolder& operator=(const LinkFolder&) = delete;

    std::string at(const std::string& name) const { return path_ + "/" + name; }
    void link(const std::string& name, const std::string& target) {
        made_.insert(made_.begin(), at(name));
        EXPECT_EQ(symlink(target.c_str(), at(name).c_str()), 0) << name;
    }
    void folder(const std::string& name) {
        made_.insert(made_.begin(), at(name));
        EXPECT_EQ(g_mkdir(at(name).c_str(), 0700), 0) << name;
    }
    std::string uri(const std::string& name) const {
        g_autofree char* made = g_filename_to_uri(at(name).c_str(), nullptr, nullptr);
        return made;
    }

private:
    std::string path_;
    std::vector<std::string> made_;
};

TEST(TracePrefixes, ALinkToTheDriveIsFollowedByItsTextEvenWhenItsTargetIsGone) {
    const std::string prefix = "file:///run/media/u/0f3a7c1e/";
    LinkFolder links;
    links.link("proj", "/run/media/u/0f3a7c1e"); // no such folder here: followed by its text
    links.link("chain", "proj");
    links.folder("sub");
    links.link("sub/up", "../chain/src");
    links.link("parent", "proj/..");
    links.link("elsewhere", "/tmp");
    links.link("loop-a", "loop-b");
    links.link("loop-b", "loop-a");
    links.link("numbered", "/run/media/u/0f3a7c1e1");
    const std::vector<std::pair<std::string, bool>> cases = {
        {"proj", true},
        {"proj/a.txt", true},
        {"chain/src/b.cpp", true},
        {"sub/up/c.cpp", true},
        {"parent/0f3a7c1e/d.txt", true},
        {"proj/../e.txt", false}, // made canonical as written first, as GLib writes it
        {"parent/0f3a7c1e2/f.txt", false},
        {"elsewhere/g.txt", false},
        {"loop-a/h.txt", false},
        {"plain.txt", false},
    };
    const std::string home = links.at(""); // the links stand in the person's home
    for (const auto& [name, under] : cases) {
        EXPECT_EQ(uri_is_under(links.uri(name), prefix, home), under) << name;
    }
    EXPECT_TRUE(vermilion::uri_is_under_numbered(links.uri("numbered/i.txt"), prefix, home));
    EXPECT_TRUE(vermilion::uri_is_under_any(links.uri("numbered/i.txt"), {prefix}, home));
    EXPECT_FALSE(vermilion::uri_is_under_numbered(links.uri("proj/j.txt"), prefix, home));
}

// A link is looked at only in the person's home and the drive's mount base, under them, and in the
// folders that lead to them: elsewhere (a network mount that may not answer) the path is taken as
// written, and nothing on it is looked at (C1-11).
TEST(TracePrefixes, ALinkOutsideTheHomeAndTheMountBasesIsNotLookedAt) {
    const std::string prefix = "file:///run/media/u/0f3a7c1e/";
    LinkFolder links;
    links.folder("home");
    links.link("home/proj", "/run/media/u/0f3a7c1e");
    links.folder("net");
    links.link("net/proj", "/run/media/u/0f3a7c1e");
    const std::string home = links.at("home");
    EXPECT_TRUE(uri_is_under(links.uri("home/proj/a.txt"), prefix, home));
    EXPECT_FALSE(uri_is_under(links.uri("net/proj/a.txt"), prefix, home));
    EXPECT_FALSE(uri_is_under(links.uri("home/proj/a.txt"), prefix)); // no home given
    // The drive's mount base: a link beside the drive's folder is looked at.
    links.folder("media");
    links.folder("media/0f3a7c1e");
    links.link("media/to-drive", links.at("media/0f3a7c1e"));
    const std::string beside = drive_uri_prefix(links.at("media/0f3a7c1e"));
    EXPECT_TRUE(uri_is_under(links.uri("media/to-drive/b.txt"), beside));
    EXPECT_FALSE(uri_is_under(links.uri("net/proj/b.txt"), beside));
}

// The home itself behind links (/home -> /var/home -> /data/home): a link in it is followed by any
// of its names, and one beside it is not (R3-14).
TEST(TracePrefixes, ALinkInAHomeThatIsBehindLinksIsFollowed) {
    const std::string prefix = "file:///run/media/u/0f3a7c1e/";
    LinkFolder links;
    links.folder("data");
    links.folder("data/ada");
    links.link("var", links.at("data"));
    links.link("homes", "var"); // a relative one
    links.link("data/ada/proj", "/run/media/u/0f3a7c1e");
    links.link("data/proj", "/run/media/u/0f3a7c1e");
    for (const std::string home : {"homes/ada", "var/ada", "data/ada"}) {
        EXPECT_TRUE(uri_is_under(links.uri(home + "/proj/a.txt"), prefix, links.at(home))) << home;
        EXPECT_TRUE(uri_is_under(links.uri("data/ada/proj/a.txt"), prefix, links.at(home)));
        EXPECT_FALSE(uri_is_under(links.uri("data/proj/a.txt"), prefix, links.at(home))) << home;
    }
    // A home that is a loop of links ends.
    links.link("loop-a", "loop-b");
    links.link("loop-b", "loop-a");
    EXPECT_FALSE(uri_is_under(links.uri("loop-a/a.txt"), prefix, links.at("loop-a")));
}

TEST(TracePrefixes, APathWrittenUnderTheDriveIsUnderItWhateverItsLinksName) {
    // Nothing on the drive is looked at: a link in it is not followed out of it.
    LinkFolder links;
    links.folder("drive");
    links.link("drive/out", "/tmp");
    links.link("to-drive", links.at("drive"));
    const std::string prefix = drive_uri_prefix(links.at("drive"));
    EXPECT_TRUE(uri_is_under(links.uri("drive/out/a.txt"), prefix));
    EXPECT_TRUE(uri_is_under(links.uri("to-drive/out/a.txt"), prefix));
    EXPECT_FALSE(uri_is_under(links.uri("drive2/a.txt"), prefix));
}

} // namespace
