// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the file hash's key: the order of its sources, the weak key, the process's key and
// the loop that gathers the bytes.

#include <gtest/gtest.h>

#include <glib.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "core/hash_key.h"
#include "core/log.h"

namespace {

using vermilion::fill_key_bytes;
using vermilion::KeyRead;
using vermilion::KeySource;
using vermilion::KeySources;
using vermilion::kHashKeyBytes;
using vermilion::kWeakKeyWarning;
using vermilion::MadeKey;
using vermilion::make_hash_key;
using vermilion::process_hash_key;
using vermilion::system_key_sources;

// What the fake sources saw: how often each was called, and the size it was last asked for.
int kernel_calls = 0;
int device_calls = 0;
std::size_t asked_size = 0;

// A kernel that gives the bytes 00 to 0F.
bool counting_kernel(unsigned char* out, std::size_t size) {
    ++kernel_calls;
    asked_size = size;
    for (std::size_t i = 0; i < size; ++i) {
        out[i] = static_cast<unsigned char>(i);
    }
    return true;
}

// A kernel that fails, leaving a byte behind that must not be used.
bool failing_kernel(unsigned char* out, std::size_t size) {
    ++kernel_calls;
    asked_size = size;
    out[0] = 0xEE;
    return false;
}

// A device that gives the bytes F0 to FF.
bool high_device(unsigned char* out, std::size_t size) {
    ++device_calls;
    asked_size = size;
    for (std::size_t i = 0; i < size; ++i) {
        out[i] = static_cast<unsigned char>(0xF0 + i);
    }
    return true;
}

bool failing_device(unsigned char* /*out*/, std::size_t size) {
    ++device_calls;
    asked_size = size;
    return false;
}

KeySources sources_of(KeySource kernel, KeySource device) {
    KeySources sources;
    sources.kernel = kernel;
    sources.device = device;
    return sources;
}

// Each test starts with no calls counted, and keeps the warnings logged in Vermilion's domain.
class HashKeyTest : public ::testing::Test {
protected:
    void SetUp() override {
        kernel_calls = 0;
        device_calls = 0;
        asked_size = 0;
        handler_ = g_log_set_handler_full(
            vermilion::logging::kDomain, G_LOG_LEVEL_WARNING,
            [](const gchar*, GLogLevelFlags, const gchar* message, gpointer data) {
                static_cast<std::vector<std::string>*>(data)->push_back(message);
            },
            &warnings_, nullptr);
    }

    void TearDown() override { g_log_remove_handler(vermilion::logging::kDomain, handler_); }

    std::vector<std::string> warnings_;
    guint handler_ = 0;
};

TEST_F(HashKeyTest, TheKernelsBytesMakeTheKey) {
    const MadeKey made = make_hash_key(sources_of(counting_kernel, high_device));
    EXPECT_EQ(made.key.k0, 0x0706050403020100ULL);
    EXPECT_EQ(made.key.k1, 0x0F0E0D0C0B0A0908ULL);
    EXPECT_FALSE(made.weak);
    EXPECT_EQ(kernel_calls, 1);
    EXPECT_EQ(device_calls, 0);
    EXPECT_EQ(asked_size, kHashKeyBytes);
    EXPECT_TRUE(warnings_.empty());
}

TEST_F(HashKeyTest, TheDeviceIsTriedWhenTheKernelFails) {
    const MadeKey made = make_hash_key(sources_of(failing_kernel, high_device));
    EXPECT_EQ(made.key.k0, 0xF7F6F5F4F3F2F1F0ULL);
    EXPECT_EQ(made.key.k1, 0xFFFEFDFCFBFAF9F8ULL);
    EXPECT_FALSE(made.weak);
    EXPECT_EQ(kernel_calls, 1);
    EXPECT_EQ(device_calls, 1);
    EXPECT_EQ(asked_size, kHashKeyBytes);
    EXPECT_TRUE(warnings_.empty());
}

TEST_F(HashKeyTest, AMissingSourceCountsAsFailed) {
    const MadeKey from_device = make_hash_key(sources_of(nullptr, high_device));
    EXPECT_EQ(from_device.key.k0, 0xF7F6F5F4F3F2F1F0ULL);
    EXPECT_FALSE(from_device.weak);
    EXPECT_TRUE(make_hash_key(sources_of(failing_kernel, nullptr)).weak);
    EXPECT_TRUE(make_hash_key(sources_of(nullptr, nullptr)).weak);
    EXPECT_EQ(warnings_.size(), 2u);
}

TEST_F(HashKeyTest, BothFailingGiveAWeakKeyFromTheClockAndTheProcess) {
    const std::int64_t before = g_get_real_time();
    const MadeKey made = make_hash_key(sources_of(failing_kernel, failing_device));
    const std::int64_t after = g_get_real_time();
    EXPECT_TRUE(made.weak);
    EXPECT_GE(made.key.k0, static_cast<std::uint64_t>(before));
    EXPECT_LE(made.key.k0, static_cast<std::uint64_t>(after));
    EXPECT_EQ(made.key.k1 & 0x3FFFFFULL, static_cast<std::uint64_t>(getpid()));
    EXPECT_NE(made.key.k1 >> 22, 0u);
    EXPECT_EQ(kernel_calls, 1);
    EXPECT_EQ(device_calls, 1);
    ASSERT_EQ(warnings_.size(), 1u);
    EXPECT_EQ(warnings_[0], kWeakKeyWarning);
}

// Each of this system's sources fills all 16 bytes, and two calls give different bytes in both
// halves (the same 8 bytes twice would happen once in 2^64 calls).
TEST_F(HashKeyTest, TheSystemSourcesGiveFreshBytes) {
    const KeySources sources = system_key_sources();
    ASSERT_NE(sources.kernel, nullptr);
    ASSERT_NE(sources.device, nullptr);
    for (KeySource source : {sources.kernel, sources.device}) {
        unsigned char first[kHashKeyBytes] = {};
        unsigned char second[kHashKeyBytes] = {};
        ASSERT_TRUE(source(first, kHashKeyBytes));
        ASSERT_TRUE(source(second, kHashKeyBytes));
        EXPECT_NE(std::memcmp(first, second, 8), 0);
        EXPECT_NE(std::memcmp(first + 8, second + 8, 8), 0);
    }
}

TEST_F(HashKeyTest, TheProcessKeyIsMadeOnceAndIsStrong) {
    const MadeKey& first = process_hash_key();
    const MadeKey copy = first;
    const MadeKey& second = process_hash_key();
    EXPECT_EQ(&first, &second);
    EXPECT_EQ(second.key.k0, copy.key.k0);
    EXPECT_EQ(second.key.k1, copy.key.k1);
    EXPECT_FALSE(first.weak);
    EXPECT_TRUE(warnings_.empty());
}

// What a fake read was asked: the place in the key (from its first byte) and the size of each call.
struct Calls {
    std::vector<std::size_t> places;
    std::vector<std::size_t> sizes;
};

using Sizes = std::vector<std::size_t>;

// One answer of a fake read: a count of bytes to give (at most the size asked), 0 for the end of
// the input, or -1 with errno set to `error`.
struct Answer {
    long result;
    int error;
};

// A read that answers its calls from `answers` in turn and records them in `calls`; a call past
// the last answer fails with EIO. Each byte it gives is the number of its place in `key`, so a key
// filled in order reads 00 to 0F.
KeyRead fake_read(const unsigned char* key, std::vector<Answer> answers, Calls& calls) {
    auto next = std::make_shared<std::size_t>(0);
    return [key, answers, next, &calls](unsigned char* out, std::size_t size) -> long {
        const std::size_t place = static_cast<std::size_t>(out - key);
        calls.places.push_back(place);
        calls.sizes.push_back(size);
        if (*next >= answers.size()) {
            errno = EIO;
            return -1;
        }
        const Answer answer = answers[(*next)++];
        if (answer.result < 0) {
            errno = answer.error;
            return -1;
        }
        const std::size_t count = std::min(static_cast<std::size_t>(answer.result), size);
        for (std::size_t i = 0; i < count; ++i) {
            out[i] = static_cast<unsigned char>(place + i);
        }
        return static_cast<long>(count);
    };
}

// True when the key holds 00 to 0F, each byte the number of its place.
bool filled_in_order(const unsigned char* key) {
    for (std::size_t i = 0; i < kHashKeyBytes; ++i) {
        if (key[i] != i) {
            return false;
        }
    }
    return true;
}

TEST(FillKeyBytes, BytesGivenAFewAtATimeAreGatheredInOrder) {
    unsigned char key[kHashKeyBytes] = {};
    Calls calls;
    const std::vector<Answer> threes(6, Answer{3, 0});
    EXPECT_TRUE(fill_key_bytes(fake_read(key, threes, calls), key, kHashKeyBytes));
    EXPECT_EQ(calls.places, (Sizes{0, 3, 6, 9, 12, 15}));
    EXPECT_EQ(calls.sizes, (Sizes{16, 13, 10, 7, 4, 1}));
    EXPECT_TRUE(filled_in_order(key));
}

TEST(FillKeyBytes, ACallStoppedByASignalIsMadeAgain) {
    unsigned char key[kHashKeyBytes] = {};
    Calls calls;
    EXPECT_TRUE(fill_key_bytes(fake_read(key, {{-1, EINTR}, {5, 0}, {-1, EINTR}, {11, 0}}, calls),
                               key, kHashKeyBytes));
    EXPECT_EQ(calls.places, (Sizes{0, 0, 5, 5}));
    EXPECT_EQ(calls.sizes, (Sizes{16, 16, 11, 11}));
    EXPECT_TRUE(filled_in_order(key));
}

TEST(FillKeyBytes, AnyOtherFailureEndsIt) {
    unsigned char key[kHashKeyBytes] = {};
    Calls calls;
    EXPECT_FALSE(fill_key_bytes(fake_read(key, {{4, 0}, {-1, EAGAIN}}, calls), key, kHashKeyBytes));
    EXPECT_EQ(calls.places, (Sizes{0, 4}));
    EXPECT_EQ(calls.sizes, (Sizes{16, 12}));
}

TEST(FillKeyBytes, AnEarlyEndOfTheInputEndsIt) {
    unsigned char key[kHashKeyBytes] = {};
    Calls calls;
    EXPECT_FALSE(fill_key_bytes(fake_read(key, {{8, 0}, {0, 0}}, calls), key, kHashKeyBytes));
    EXPECT_EQ(calls.places, (Sizes{0, 8}));
    EXPECT_EQ(calls.sizes, (Sizes{16, 8}));
}

TEST(FillKeyBytes, NothingToFillMakesNoCall) {
    unsigned char key[kHashKeyBytes] = {};
    Calls calls;
    EXPECT_TRUE(fill_key_bytes(fake_read(key, {{16, 0}}, calls), key, 0));
    EXPECT_TRUE(calls.places.empty());
}

} // namespace
