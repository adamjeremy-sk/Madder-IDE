// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the drive's thumbnails deleted in a temporary XDG_CACHE_HOME: under the prefixes in
// every thumbnail folder, kept elsewhere, links never followed, FIFOs and huge files never read,
// hostile PNGs kept, texts read anywhere in a thumbnail.

#include "apps/vermilion-guard/thumbnail_clean.h"

#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include <string>
#include <utility>
#include <vector>

#include "apps/vermilion-guard/trace_prefixes.h"
#include "test_png.h"
#include "trace_fixture.h"

namespace {

using guard_test::compressed_text_chunk;
using guard_test::international_chunk;
using guard_test::png_chunk;
using guard_test::png_image;
using guard_test::text_chunk;
using guard_test::thumbnail_of;
using guard_test::zlib_of;
using vermilion::clean_thumbnails;

const std::string kDrive = "file:///run/media/u/0f3a7c1e/";
const std::vector<std::string> kPrefixes = {kDrive};
// Every folder that holds thumbnails, two programs' failures among them.
const std::vector<std::string> kFolders = {
    "normal", "large", "x-large", "xx-large", "fail/gnome-thumbnail-factory", "fail/other-1.0"};

class ThumbnailClean : public guard_test::TraceTest {
protected:
    // The path of the thumbnail `name` in XDG_CACHE_HOME/thumbnails.
    std::string thumb(const std::string& name) const { return "cache/thumbnails/" + name; }
    int clean(const std::vector<std::string>& prefixes = kPrefixes) const {
        return clean_thumbnails(at("cache"), prefixes, root_);
    }
};

TEST_F(ThumbnailClean, DeletesTheDrivesThumbnailsInEveryFolderAndKeepsTheRest) {
    for (const std::string& folder : kFolders) {
        make_file(thumb(folder + "/a.png"), thumbnail_of(kDrive + "src/a.cpp"));
        make_file(thumb(folder + "/b.png"), thumbnail_of("file:///home/u/b.txt"));
        make_file(thumb(folder + "/c.png"), thumbnail_of("file:///run/media/u/0f3a7c1eb/c.txt"));
    }
    make_file(thumb("normal/real.png"), guard_test::kGdkPixbufThumbnail);
    make_file(thumb("normal/folder.png"), thumbnail_of("file:///run/media/u/0f3a7c1e"));
    // Not where thumbnails are kept: never looked at.
    make_file(thumb("other/a.png"), thumbnail_of(kDrive + "a"));
    make_file(thumb("a.png"), thumbnail_of(kDrive + "a"));
    make_file(thumb("fail/a.png"), thumbnail_of(kDrive + "a"));
    // Half saved: a writer that died before its rename left the whole thumbnail under this name.
    make_file(thumb("normal/a.png.XYZ123"), thumbnail_of(kDrive + "a"));
    make_file(thumb("normal/.goutputstream-AB12CD"), thumbnail_of(kDrive + "b"));
    make_file(thumb("normal/notes.txt"), kDrive + "not a PNG");
    EXPECT_EQ(clean(), 10);
    for (const std::string& folder : kFolders) {
        EXPECT_FALSE(exists(thumb(folder + "/a.png"))) << folder;
        EXPECT_TRUE(exists(thumb(folder + "/b.png"))) << folder;
        EXPECT_TRUE(exists(thumb(folder + "/c.png"))) << folder;
    }
    EXPECT_FALSE(exists(thumb("normal/real.png")));
    EXPECT_FALSE(exists(thumb("normal/folder.png")));
    EXPECT_FALSE(exists(thumb("normal/a.png.XYZ123")));
    EXPECT_FALSE(exists(thumb("normal/.goutputstream-AB12CD")));
    for (const char* kept : {"other/a.png", "a.png", "fail/a.png", "normal/notes.txt"}) {
        EXPECT_TRUE(exists(thumb(kept))) << kept;
    }
    EXPECT_EQ(clean(), 0);
}

TEST_F(ThumbnailClean, DeletesTheThumbnailsQtWroteWithTheirUriCompressed) {
    // KIO saves through Qt, which compresses a Thumb::URI of 40 characters or more: a zTXt, or a
    // compressed iTXt when the URI is not Latin-1.
    const auto qt = [](const std::string& uri, bool latin) {
        return png_image({latin ? compressed_text_chunk("Thumb::URI", uri)
                                : international_chunk("Thumb::URI", zlib_of(uri), true),
                          text_chunk("Software", "KDE Thumbnail Generator")});
    };
    make_file(thumb("normal/z.png"), qt(kDrive + "src/a%20long%20name.cpp", true));
    make_file(thumb("large/i.png"), qt(kDrive + "\xe6\x97\xa5\xe6\x9c\xac.png", false));
    make_file(thumb("normal/kept.png"), qt("file:///home/u/Pictures/a%20long%20name.png", true));
    EXPECT_EQ(clean(), 2);
    EXPECT_FALSE(exists(thumb("normal/z.png")));
    EXPECT_FALSE(exists(thumb("large/i.png")));
    EXPECT_TRUE(exists(thumb("normal/kept.png")));
}

TEST_F(ThumbnailClean, CleansTheThumbnailsFlatpakProgramsKeepOfTheirOwn) {
    make_file("home/.var/app/org.gnome.Loupe/cache/thumbnails/normal/a.png",
              thumbnail_of(kDrive + "a.png"));
    make_file("home/.var/app/org.gnome.Loupe/cache/thumbnails/large/b.png",
              thumbnail_of("file:///home/u/b.png"));
    make_file("elsewhere/cache/thumbnails/normal/c.png", thumbnail_of(kDrive + "c.png"));
    ASSERT_EQ(::symlink(at("elsewhere").c_str(), at("home/.var/app/linked").c_str()), 0);
    EXPECT_EQ(vermilion::clean_app_thumbnails(at("home"), kPrefixes), 1);
    EXPECT_FALSE(exists("home/.var/app/org.gnome.Loupe/cache/thumbnails/normal/a.png"));
    EXPECT_TRUE(exists("home/.var/app/org.gnome.Loupe/cache/thumbnails/large/b.png"));
    EXPECT_TRUE(exists("elsewhere/cache/thumbnails/normal/c.png")); // through a link: not followed
    EXPECT_EQ(vermilion::clean_app_thumbnails("", kPrefixes), 0);
    EXPECT_EQ(vermilion::clean_app_thumbnails(at("nothing"), kPrefixes), 0);
}

TEST_F(ThumbnailClean, TheLoginCheckCleansBothMountBases) {
    make_file(thumb("normal/a.png"), thumbnail_of("file:///media/u/0f3a7c1e/a"));
    make_file(thumb("large/b.png"), thumbnail_of("file:///run/media/u/0f3a7c1e/b"));
    make_file(thumb("large/c.png"), thumbnail_of("file:///run/media/u/9e8d7c6b/c"));
    std::vector<std::string> prefixes;
    for (const std::string& point : vermilion::drive_mount_points("u", "0f3a7c1e")) {
        prefixes.push_back(vermilion::drive_uri_prefix(point));
    }
    EXPECT_EQ(clean(prefixes), 2);
    EXPECT_TRUE(exists(thumb("large/c.png")));
}

TEST_F(ThumbnailClean, NoPrefixOrAnEmptyOneDeletesNothing) {
    make_file(thumb("normal/a.png"), thumbnail_of(kDrive + "a"));
    make_file(thumb("normal/b.png"), thumbnail_of("file:///home/u/b"));
    EXPECT_EQ(clean({}), 0);
    EXPECT_EQ(clean({""}), 0);
    EXPECT_EQ(clean({"file:///"}), 0);
    EXPECT_TRUE(exists(thumb("normal/a.png")));
    EXPECT_TRUE(exists(thumb("normal/b.png")));
    EXPECT_EQ(clean_thumbnails(at("no such cache"), kPrefixes, root_), 0);
}

TEST_F(ThumbnailClean, LinksAreNeverFollowedBelowTheThumbnailsFolder) {
    const std::string drive = thumbnail_of(kDrive + "a");
    make_file("elsewhere/a.png", drive);
    make_file("elsewhere/b.png", drive);
    make_link(thumb("large"), at("elsewhere"));
    make_link(thumb("normal/link.png"), at("elsewhere/b.png"));
    make_link(thumb("fail/linked"), at("elsewhere"));
    make_file("cache2/thumbnails/normal/a.png", drive);
    make_link("cache2/thumbnails/fail", at("elsewhere"));
    EXPECT_EQ(clean(), 0);
    EXPECT_EQ(clean_thumbnails(at("cache2"), kPrefixes, root_), 1);
    EXPECT_TRUE(exists("elsewhere/a.png"));
    EXPECT_TRUE(exists("elsewhere/b.png"));
    EXPECT_TRUE(exists(thumb("large")));
    EXPECT_TRUE(exists(thumb("normal/link.png")));
    EXPECT_TRUE(exists(thumb("fail/linked")));
    // The thumbnails folder itself is followed, as the programs that write there follow it.
    make_file("moved/normal/a.png", drive);
    make_link("cache3/thumbnails", at("moved"));
    EXPECT_EQ(clean_thumbnails(at("cache3"), kPrefixes, root_), 1);
    EXPECT_FALSE(exists("moved/normal/a.png"));
}

TEST_F(ThumbnailClean, OnlyRegularFilesOfAThumbnailsSizeAreRead) {
    const std::string drive = thumbnail_of(kDrive + "a");
    make_folder(thumb("normal"));
    ASSERT_EQ(::mkfifo(at(thumb("normal/fifo.png")).c_str(), 0600), 0);
    make_file(thumb("normal/huge.png"), drive);
    ASSERT_EQ(::truncate(at(thumb("normal/huge.png")).c_str(), vermilion::kLargestThumbnail + 1),
              0);
    make_file(thumb("normal/largest.png"), drive);
    ASSERT_EQ(::truncate(at(thumb("normal/largest.png")).c_str(), vermilion::kLargestThumbnail), 0);
    make_folder(thumb("normal/folder.png"));
    EXPECT_EQ(clean(), 1);
    EXPECT_TRUE(exists(thumb("normal/fifo.png")));
    EXPECT_TRUE(exists(thumb("normal/huge.png")));
    EXPECT_FALSE(exists(thumb("normal/largest.png")));
    EXPECT_TRUE(exists(thumb("normal/folder.png")));
}

TEST_F(ThumbnailClean, HostilePngsAreKeptAndTextsAnywhereAreRead) {
    const std::string uri = text_chunk("Thumb::URI", kDrive + "a");
    const std::string full = thumbnail_of(kDrive + "a");
    const std::string head = full.substr(0, 33); // the signature and IHDR
    const std::vector<std::pair<std::string, std::string>> kept = {
        {"empty.png", ""},
        {"junk.png", std::string(4096, '\x89')},
        {"cut.png", full.substr(0, full.find(uri) + uri.size() - 1)},
        {"huge-length.png", head + std::string("\xff\xff\xff\xfftEXt", 8) + uri},
        {"compressed.png", png_image({guard_test::international_chunk("Thumb::URI", "x", true)})},
    };
    for (const auto& [name, bytes] : kept) {
        make_file(thumb("normal/" + name), bytes);
    }
    // A large colour profile first (libpng writes iCCP before the texts), or the text after the
    // image's data: read all the same.
    make_file(thumb("normal/far.png"), head + png_chunk("iCCP", std::string(70000, 'x')) + uri);
    make_file(thumb("normal/after-data.png"), head + png_chunk("IDAT", "x") + uri);
    make_file(thumb("normal/second-uri.png"),
              png_image({text_chunk("Thumb::URI", "file:///home/u/a"), uri}));
    make_file(thumb("normal/international.png"),
              png_image({guard_test::international_chunk("Thumb::URI", kDrive + "\xe6\x97\xa5")}));
    EXPECT_EQ(clean(), 4);
    for (const auto& [name, bytes] : kept) {
        EXPECT_TRUE(exists(thumb("normal/" + name))) << name;
    }
}

} // namespace
