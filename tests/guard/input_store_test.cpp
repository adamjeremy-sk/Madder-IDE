// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the store of each session's last input: its text read back, and its file and folder
// in the runtime folder, made without following a link.

#include <gtest/gtest.h>

#include "apps/vermilion-guard/input_store.h"
#include "trace_fixture.h"

namespace guard_test {
namespace {

using vermilion::LastInputs;

TEST(InputStoreTest, ItsTextIsReadBackAsItWasWritten) {
    const LastInputs inputs = {{"2", 1234567}, {"c3", 99}};
    EXPECT_EQ(vermilion::input_store_text(inputs), "2 1234567\nc3 99\n");
    EXPECT_EQ(vermilion::parse_input_store("2 1234567\nc3 99\n"), inputs);
    // Lines out of its form are passed over; so are sessions with a name logind never gives.
    EXPECT_EQ(vermilion::parse_input_store("2 1\n3 -5\n4 0\n5 12x\n../6 7\n7\n 8 9\n9 10"),
              (LastInputs{{"2", 1}, {"9", 10}}));
    EXPECT_EQ(vermilion::input_store_text({{"a/b", 1}, {std::string(33, 'a'), 2}}), "");
    EXPECT_TRUE(vermilion::is_input_store_session("c12"));
    EXPECT_FALSE(vermilion::is_input_store_session(""));
    EXPECT_FALSE(vermilion::is_input_store_session("2 3"));
}

class InputStoreFileTest : public TraceTest {};

TEST_F(InputStoreFileTest, IsWrittenPrivateAndReadBack) {
    EXPECT_TRUE(vermilion::read_input_store(at("run")).empty());
    make_folder("run");
    ASSERT_TRUE(vermilion::write_input_store(at("run"), {{"2", 42}}));
    EXPECT_EQ(mode_of("run/vermilion-guard"), 0700u);
    EXPECT_EQ(mode_of("run/vermilion-guard/last-input"), 0600u);
    EXPECT_EQ(bytes_of("run/vermilion-guard/last-input"), "2 42\n");
    EXPECT_EQ(vermilion::read_input_store(at("run")), (LastInputs{{"2", 42}}));
}

TEST_F(InputStoreFileTest, FollowsNoLink) {
    // A link at the folder's name: nothing read through it, nothing written through it.
    make_file("elsewhere/last-input", "2 42\n");
    make_link("run/vermilion-guard", at("elsewhere"));
    EXPECT_TRUE(vermilion::read_input_store(at("run")).empty());
    EXPECT_FALSE(vermilion::write_input_store(at("run"), {{"2", 7}}));
    EXPECT_EQ(bytes_of("elsewhere/last-input"), "2 42\n");
    // A link at the file's name: not read, and replaced by the store when it is written.
    make_folder("run2/vermilion-guard");
    make_link("run2/vermilion-guard/last-input", at("elsewhere/last-input"));
    EXPECT_TRUE(vermilion::read_input_store(at("run2")).empty());
    ASSERT_TRUE(vermilion::write_input_store(at("run2"), {{"2", 7}}));
    EXPECT_EQ(bytes_of("elsewhere/last-input"), "2 42\n");
    EXPECT_EQ(vermilion::read_input_store(at("run2")), (LastInputs{{"2", 7}}));
}

TEST_F(InputStoreFileTest, ReadsNothingTooLarge) {
    make_file("run/vermilion-guard/last-input",
              "2 42\n" + std::string(vermilion::kInputStoreLimit, '\n'));
    EXPECT_TRUE(vermilion::read_input_store(at("run")).empty());
}

} // namespace
} // namespace guard_test
