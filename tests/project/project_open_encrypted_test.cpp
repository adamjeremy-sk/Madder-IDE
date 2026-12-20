// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests that a project inside an open encrypted container is made and opened only through the
// encrypted entries: the plain routes refuse its folder (on a fake /sys and mount table), so its
// name never reaches the list; the make and the open have their own way in.

#include <gtest/gtest.h>

#include <string>

#include "container_fixture.h"
#include "project/project_open.h"
#include "project_test_util.h"

namespace {

using vermilion::OpenedProject;
using vermilion::Result;

// The folder "mount" shown as the mount point of an open container: 252:0 in the mount table, a
// LUKS2 device on a loop device under the fake /sys.
class PlainRoutes : public project_test::FolderTest {
protected:
    void SetUp() override {
        FolderTest::SetUp();
        make_folder("mount");
        make_folder("sys/dev/block/252:0/dm");
        make_folder("sys/dev/block/252:0/slaves/loop0");
        make_file("sys/dev/block/252:0/dm/uuid",
                  "CRYPT-LUKS2-0f3a7c1e5b2d4e8f9a6c1d2e3f405162-x\n");
        make_file("mountinfo", "60 29 252:0 / " + at("mount") + " rw - ext4 /dev/dm-0 rw\n");
    }
    vermilion::KernelView kernel() const { return {at("sys"), at("mountinfo")}; }
};

TEST_F(PlainRoutes, RefuseAFolderInsideAnOpenContainer) {
    const vermilion::Status made = vermilion::create_project(at("mount"), "Secret", kernel());
    ASSERT_FALSE(made.is_ok());
    EXPECT_EQ(made.error().message,
              "Could not write " + at("mount") + ": " + vermilion::kInsideEncryptedReason);
    EXPECT_TRUE(names_in("mount").empty());
    ASSERT_TRUE(vermilion::create_project(at("mount"), "Secret").is_ok()); // as if made inside
    vermilion::ProjectList list;
    const Result<OpenedProject> opened =
        vermilion::open_project(at("mount"), list, vermilion::system_key_sources(), kernel());
    ASSERT_FALSE(opened.is_ok());
    EXPECT_EQ(opened.error().message,
              "Could not open " + at("mount") + ": " + vermilion::kInsideEncryptedReason);
    EXPECT_TRUE(list.entries().empty());
    EXPECT_TRUE(vermilion::open_project(at("mount"), list, vermilion::system_key_sources()));
}

class EncryptedEntries : public container_test::ContainerTest {};

TEST_F(EncryptedEntries, MakeAndOpenTheProjectInTheMountPointWithoutTheList) {
    vermilion::OpenOutcome outcome = open_sparse();
    ASSERT_TRUE(outcome) << outcome.message;
    const vermilion::ContainerSession& session = *outcome.session;
    ASSERT_TRUE(vermilion::create_encrypted_project(session, container_test::kName).is_ok());
    const Result<OpenedProject> opened = vermilion::open_encrypted_project(session, "a token");
    ASSERT_TRUE(opened.is_ok()) << opened.error().message;
    EXPECT_EQ(opened.value().path, mount_);
    EXPECT_EQ(opened.value().file.name, container_test::kName);
    EXPECT_EQ(opened.value().token, "a token");
    EXPECT_TRUE(opened.value().keeps);
    EXPECT_FALSE(vermilion::open_encrypted_project(session, "").value().keeps);
}

} // namespace
