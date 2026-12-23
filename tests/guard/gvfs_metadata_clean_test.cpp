// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of gvfs's notes of the drive deleted by name in a temporary XDG_DATA_HOME and
// XDG_RUNTIME_DIR: the file system's tree, journals and copies deleted, every other file kept,
// links never followed.

#include "apps/vermilion-guard/gvfs_metadata_clean.h"

#include <gtest/gtest.h>

#include <string>
#include <utility>
#include <vector>

#include "trace_fixture.h"

namespace {

using vermilion::clean_gvfs_metadata;
using vermilion::is_gvfs_metadata_file;

const std::string kUuid = "0f3a7c1e-5b2d-4c8e-9a1f-3d6b8e2c4a70";
const std::string kOther = "9e8d7c6b-5a49-4382-a1b0-c9d8e7f6a5b4";
const std::string kTree = "uuid-" + kUuid;

using GvfsMetadataClean = guard_test::TraceTest;

TEST(GvfsMetadataNames, TheFileSystemsTreeJournalsAndCopiesAreNamed) {
    EXPECT_STREQ(vermilion::kGvfsMetadataUnit, "gvfs-metadata.service");
    const std::vector<std::pair<std::string, bool>> cases = {
        {kTree, true},
        {kTree + "-0123abcd.log", true},
        {kTree + ".Ab3xYz", true},
        {kTree + ".backup.2026-12-20T02:00:00-06", true},
        {kTree + "0", false},
        {kTree.substr(0, kTree.size() - 1), false},
        {"uuid-" + kOther, false},
        {"uuid-" + kOther + "-0123abcd.log", false},
        {"label-" + kUuid, false},
        {"UUID-" + kUuid, false},
        {"x" + kTree, false},
        {"home", false},
        {"root", false},
        {"uuid-", false},
        {"", false},
    };
    for (const auto& [name, named] : cases) {
        EXPECT_EQ(is_gvfs_metadata_file(name, kUuid), named) << name;
    }
    // A UUID not written as ext4's never names a file.
    for (const std::string uuid : {"", "0F3A7C1E-5B2D-4C8E-9A1F-3D6B8E2C4A70", "..", "0f3a7c1e"}) {
        EXPECT_FALSE(is_gvfs_metadata_file("uuid-" + uuid, uuid)) << uuid;
    }
}

TEST_F(GvfsMetadataClean, DeletesTheDrivesFilesInBothFoldersAndKeepsTheRest) {
    const std::vector<std::string> gone = {
        "data/gvfs-metadata/" + kTree,
        "data/gvfs-metadata/" + kTree + "-0123abcd.log",
        "data/gvfs-metadata/" + kTree + ".Ab3xYz",
        "run/gvfs-metadata/" + kTree + "-33333333.log",
    };
    const std::vector<std::string> kept = {
        "data/gvfs-metadata/uuid-" + kOther,
        "data/gvfs-metadata/uuid-" + kOther + "-11111111.log",
        "data/gvfs-metadata/home",
        "data/gvfs-metadata/home-22222222.log",
        "data/gvfs-metadata/root",
        "data/gvfs-metadata/label-projects",
        "run/gvfs-metadata/uuid-" + kOther + "-44444444.log",
        "data/" + kTree,
    };
    for (const std::string& name : gone) {
        make_file(name, "notes");
    }
    for (const std::string& name : kept) {
        make_file(name, "notes");
    }
    make_folder("data/gvfs-metadata/" + kTree + ".folder");
    EXPECT_EQ(clean_gvfs_metadata(at("data"), at("run"), kUuid), 4);
    for (const std::string& name : gone) {
        EXPECT_FALSE(exists(name)) << name;
    }
    for (const std::string& name : kept) {
        EXPECT_TRUE(exists(name)) << name;
    }
    EXPECT_TRUE(exists("data/gvfs-metadata/" + kTree + ".folder"));
}

TEST_F(GvfsMetadataClean, WithoutARuntimeFolderOnlyTheDataFolderIsCleaned) {
    make_file("data/gvfs-metadata/" + kTree, "notes");
    make_file("run/gvfs-metadata/" + kTree + "-33333333.log", "notes");
    EXPECT_EQ(clean_gvfs_metadata(at("data"), "", kUuid), 1);
    EXPECT_TRUE(exists("run/gvfs-metadata/" + kTree + "-33333333.log"));
    EXPECT_EQ(clean_gvfs_metadata(at("none"), at("none"), kUuid), 0);
}

TEST_F(GvfsMetadataClean, ABadUuidDeletesNothing) {
    make_file("data/gvfs-metadata/uuid-", "notes");
    make_file("data/gvfs-metadata/uuid-..", "notes");
    make_file("data/gvfs-metadata/" + kTree, "notes");
    for (const std::string uuid : {"", "..", "/", "0f3a7c1e"}) {
        EXPECT_EQ(clean_gvfs_metadata(at("data"), at("run"), uuid), 0) << uuid;
    }
    EXPECT_TRUE(exists("data/gvfs-metadata/uuid-"));
    EXPECT_TRUE(exists("data/gvfs-metadata/uuid-.."));
    EXPECT_TRUE(exists("data/gvfs-metadata/" + kTree));
}

TEST_F(GvfsMetadataClean, LinksAreDeletedNeverFollowed) {
    make_file("elsewhere/" + kTree, "notes");
    make_file("elsewhere/target", "notes");
    make_link("data/gvfs-metadata", at("elsewhere"));
    make_link("run/gvfs-metadata/" + kTree + "-33333333.log", at("elsewhere/target"));
    EXPECT_EQ(clean_gvfs_metadata(at("data"), at("run"), kUuid), 1);
    EXPECT_TRUE(exists("elsewhere/" + kTree));
    EXPECT_TRUE(exists("elsewhere/target"));
    EXPECT_TRUE(exists("data/gvfs-metadata"));
    EXPECT_FALSE(exists("run/gvfs-metadata/" + kTree + "-33333333.log"));
}

} // namespace
