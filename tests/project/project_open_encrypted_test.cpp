// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests that a project inside an open encrypted container is made and opened only through the
// encrypted entries: the plain routes refuse its folder (on a fake /sys and mount table), so its
// name never reaches the list; the make and the open have their own way in, and refuse a
// container file kept inside another. A home that another tool encrypted takes both kinds.

#include <gtest/gtest.h>

#include <optional>
#include <string>

#include "container_fixture.h"
#include "project/project_open.h"
#include "project_test_util.h"

namespace {

using vermilion::OpenedProject;
using vermilion::Result;

// `Fixture` with a home kept by systemd-homed: LUKS2 on a loop device over /home/tester.home, which
// is none of Vermilion's containers (R3-15).
template <typename Fixture>
class WithHomedHome : public Fixture {
protected:
    // The folder `folder` shown as that home's mount point, on a fake /sys and mount table of their
    // own: the test's disk may have the numbers of the container that SetUp() shows, 252:0.
    vermilion::KernelView homed_home(const std::string& folder) const {
        const std::string device = "homed/sys/dev/block/252:100/";
        for (const char* made : {"homed/sys/dev/block/252:100/dm", "homed/sys/block/loop0/loop",
                                 "homed/sys/dev/block/252:100/slaves/loop0/loop"}) {
            this->make_folder(made);
        }
        this->make_file(device + "dev", "252:100\n");
        this->make_file(device + "dm/uuid",
                        "CRYPT-LUKS2-1a2b3c4d5b2d4e8f9a6c1d2e3f405162-home-tester\n");
        for (const std::string& loop :
             {device + "slaves/loop0", std::string("homed/sys/block/loop0")}) {
            this->make_file(loop + "/loop/backing_file", "/home/tester.home\n");
        }
        this->make_file("homed/mountinfo", "29 1 8:1 / / rw - ext4 /dev/sda1 rw\n60 29 252:100 / " +
                                               this->at(folder) + " rw - ext4 /dev/dm-0 rw\n");
        return {this->at("homed/sys"), this->at("homed/mountinfo")};
    }
};

// The folder "mount" shown as the mount point of an open container: 252:0 in the mount table, a
// LUKS2 device on a loop device under the fake /sys.
class PlainRoutes : public WithHomedHome<project_test::FolderTest> {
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

TEST_F(PlainRoutes, TakeAFolderInAHomeThatAnotherToolEncrypted) {
    const vermilion::KernelView kernel = homed_home("home");
    make_folder("home/plain");
    ASSERT_TRUE(vermilion::create_project(at("home/plain"), "Plain", kernel).is_ok());
    vermilion::ProjectList list;
    const Result<OpenedProject> opened =
        vermilion::open_project(at("home/plain"), list, vermilion::system_key_sources(), kernel);
    ASSERT_TRUE(opened.is_ok()) << opened.error().message;
    EXPECT_EQ(opened.value().file.name, "Plain");
}

class EncryptedEntries : public WithHomedHome<container_test::ContainerTest> {};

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

// A container file kept inside an open encrypted container is neither made nor opened: a project
// is never kept inside another (R1f-4 (c), refused by Adam's decision of 2026-12-21), and the
// refusal comes before any file is made and before udisks is asked anything.
TEST_F(EncryptedEntries, RefuseAContainerFileInsideAnOpenContainer) {
    make_folder("sys/dev/block/252:0/dm");
    make_folder("sys/dev/block/252:0/slaves/loop0");
    make_file("sys/dev/block/252:0/dm/uuid", "CRYPT-LUKS2-1a2b3c4d5b2d4e8f9a6c1d2e3f405162-x\n");
    make_file("mountinfo", "60 29 252:0 / " + at("made") + " rw - ext4 /dev/dm-0 rw\n");
    rules_.kernel = {at("sys"), at("mountinfo")};
    const vermilion::MakeOutcome made = make();
    ASSERT_FALSE(made);
    EXPECT_EQ(made.message,
              "Could not make " + at("made") + ": " + vermilion::kInsideEncryptedReason);
    EXPECT_TRUE(names_in("made").empty());
    make_file("made/" + digits_ + ".madder", "refused before a byte of it is read");
    const vermilion::OpenOutcome opened = vermilion::open_container(
        *client_, file_, vermilion::ContainerKey::Password, container_test::kPassphrase, rules_);
    ASSERT_FALSE(opened);
    EXPECT_EQ(opened.message, "Could not open " + file_ + ": " + vermilion::kInsideEncryptedReason);
    EXPECT_EQ(methods(), "");
}

// A home that another tool encrypted is an ordinary place: an encrypted project is made and opened
// in it (R3-15, Adam's decision of 2026-12-21).
TEST_F(EncryptedEntries, MakeAndOpenAContainerInAHomeThatAnotherToolEncrypted) {
    rules_.kernel = homed_home("made");
    std::optional<vermilion::MakeOutcome> made(make());
    ASSERT_TRUE(*made) << made->message;
    ASSERT_TRUE(vermilion::lock_container(*made->session).locked);
    made.reset();
    fake_->set_script({{container_test::kPassphrase}, mount_, "ext4"});
    mounted_at(1);
    const vermilion::OpenOutcome opened = vermilion::open_container(
        *client_, file_, vermilion::ContainerKey::Password, container_test::kPassphrase, rules_);
    EXPECT_TRUE(opened) << opened.message;
}

} // namespace
