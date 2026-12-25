// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for Result<T> and Status, including death tests for misuse.

#include <gtest/gtest.h>
#include <sys/prctl.h>

#include <memory>
#include <string>

#include "core/result.h"

using vermilion::Error;
using vermilion::ok_status;
using vermilion::Result;
using vermilion::Status;
using vermilion::Unit;

namespace {

// Called inside a death test, in the child process that is about to abort: the system then writes
// no core dump and starts no crash reporter for it, which takes seconds.
void no_core_dump() {
    prctl(PR_SET_DUMPABLE, 0);
}

} // namespace

TEST(CoreResult, OkHoldsValue) {
    auto r = Result<int>::ok(5);
    EXPECT_TRUE(r.is_ok());
    EXPECT_TRUE(static_cast<bool>(r));
    EXPECT_EQ(r.value(), 5);
}

TEST(CoreResult, ErrHoldsMessage) {
    auto r = Result<int>::err(Error{"boom"});
    EXPECT_FALSE(r.is_ok());
    EXPECT_FALSE(static_cast<bool>(r));
    EXPECT_EQ(r.error().message, std::string("boom"));
}

TEST(CoreResult, ValueOrReturnsFallbackOnError) {
    auto r = Result<int>::err(Error{"err"});
    EXPECT_EQ(r.value_or(42), 42);
}

TEST(CoreResult, ValueOrReturnsValueOnSuccess) {
    auto r = Result<int>::ok(7);
    EXPECT_EQ(r.value_or(42), 7);
}

TEST(CoreResult, ConstAccess) {
    const Result<std::string> r = Result<std::string>::ok(std::string("hello"));
    EXPECT_EQ(r.value(), std::string("hello"));
}

TEST(CoreResult, MoveOnlyValueCanBeTaken) {
    auto r = Result<std::unique_ptr<int>>::ok(std::make_unique<int>(9));
    auto p = std::move(r).value();
    EXPECT_NE(p, nullptr);
    EXPECT_EQ(*p, 9);
}

TEST(CoreResult, StatusOkAndErr) {
    auto s = ok_status();
    EXPECT_TRUE(s.is_ok());
    auto e = Status::err(Error{"x"});
    EXPECT_FALSE(e.is_ok());
    EXPECT_EQ(e.error().message, std::string("x"));
}

TEST(CoreResult, ValueOnErrorAborts) {
    ::testing::FLAGS_gtest_death_test_style = "threadsafe";
    EXPECT_DEATH(
        {
            no_core_dump();
            Result<int>::err(Error{"e"}).value();
        },
        "Result::value\\(\\) called on an error");
}

TEST(CoreResult, ErrorOnSuccessAborts) {
    ::testing::FLAGS_gtest_death_test_style = "threadsafe";
    EXPECT_DEATH(
        {
            no_core_dump();
            Result<int>::ok(1).error();
        },
        "Result::error\\(\\) called on a success");
}

TEST(CoreResult, ValueLvalueOnErrorAborts) {
    ::testing::FLAGS_gtest_death_test_style = "threadsafe";
    Result<int> r = Result<int>::err(Error{"e"});
    EXPECT_DEATH(
        {
            no_core_dump();
            r.value();
        },
        "Result::value\\(\\) called on an error");
}

TEST(CoreResult, ValueConstOnErrorAborts) {
    ::testing::FLAGS_gtest_death_test_style = "threadsafe";
    const Result<int> r = Result<int>::err(Error{"e"});
    EXPECT_DEATH(
        {
            no_core_dump();
            r.value();
        },
        "Result::value\\(\\) called on an error");
}
