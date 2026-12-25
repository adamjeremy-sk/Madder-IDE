// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// StreamHasher and hash_file_blocking: SipHash-2-4 with a secret key, over a file's bytes.

#include "core/file_hash.h"

#include <vector>

#include "core/regular_file.h"

namespace vermilion {

namespace {

constexpr std::size_t kBlockSize = 64 * 1024;

// SipHash's start values: the ASCII text "somepseudorandomlygeneratedbytes" in four words.
constexpr std::uint64_t kStart0 = 0x736F6D6570736575ULL;
constexpr std::uint64_t kStart1 = 0x646F72616E646F6DULL;
constexpr std::uint64_t kStart2 = 0x6C7967656E657261ULL;
constexpr std::uint64_t kStart3 = 0x7465646279746573ULL;

std::uint64_t rotate_left(std::uint64_t value, int bits) {
    return (value << bits) | (value >> (64 - bits));
}

// The eight bytes as one word, the first byte lowest: the compiler makes it one load at -O2.
std::uint64_t load_word(const unsigned char* bytes) {
    return static_cast<std::uint64_t>(bytes[0]) | (static_cast<std::uint64_t>(bytes[1]) << 8) |
           (static_cast<std::uint64_t>(bytes[2]) << 16) |
           (static_cast<std::uint64_t>(bytes[3]) << 24) |
           (static_cast<std::uint64_t>(bytes[4]) << 32) |
           (static_cast<std::uint64_t>(bytes[5]) << 40) |
           (static_cast<std::uint64_t>(bytes[6]) << 48) |
           (static_cast<std::uint64_t>(bytes[7]) << 56);
}

// One SipRound of SipHash.
void sip_round(std::uint64_t v[4]) {
    v[0] += v[1];
    v[1] = rotate_left(v[1], 13);
    v[1] ^= v[0];
    v[0] = rotate_left(v[0], 32);
    v[2] += v[3];
    v[3] = rotate_left(v[3], 16);
    v[3] ^= v[2];
    v[0] += v[3];
    v[3] = rotate_left(v[3], 21);
    v[3] ^= v[0];
    v[2] += v[1];
    v[1] = rotate_left(v[1], 17);
    v[1] ^= v[2];
    v[2] = rotate_left(v[2], 32);
}

// One word of the message, with two rounds (the 2 of SipHash-2-4).
void mix_word(std::uint64_t v[4], std::uint64_t word) {
    v[3] ^= word;
    sip_round(v);
    sip_round(v);
    v[0] ^= word;
}

} // namespace

StreamHasher::StreamHasher() : StreamHasher(process_hash_key().key) {}

StreamHasher::StreamHasher(const HashKey& key)
    : v_{key.k0 ^ kStart0, key.k1 ^ kStart1, key.k0 ^ kStart2, key.k1 ^ kStart3} {}

void StreamHasher::update(const char* data, std::size_t size) {
    if (size == 0) {
        return;
    }
    const unsigned char* bytes = reinterpret_cast<const unsigned char*>(data);
    length_ += size;
    std::size_t at = 0;
    if (waiting_count_ > 0) {
        while (waiting_count_ < 8 && at < size) {
            waiting_[waiting_count_] = bytes[at];
            ++waiting_count_;
            ++at;
        }
        if (waiting_count_ < 8) {
            return;
        }
        mix_word(v_, load_word(waiting_));
        waiting_count_ = 0;
    }
    while (size - at >= 8) {
        mix_word(v_, load_word(bytes + at));
        at += 8;
    }
    const std::size_t left = size - at;
    for (std::size_t i = 0; i < left; ++i) {
        waiting_[i] = bytes[at + i];
    }
    waiting_count_ = left;
}

std::uint64_t StreamHasher::digest() const {
    std::uint64_t v[4] = {v_[0], v_[1], v_[2], v_[3]};
    // The last word: the length's lowest byte in the top byte, the waiting bytes below it.
    std::uint64_t last = (length_ & 0xFF) << 56;
    for (std::size_t i = 0; i < waiting_count_; ++i) {
        last |= static_cast<std::uint64_t>(waiting_[i]) << (8 * i);
    }
    mix_word(v, last);
    v[2] ^= 0xFF;
    // Four rounds to finish (the 4 of SipHash-2-4).
    for (int i = 0; i < 4; ++i) {
        sip_round(v);
    }
    return v[0] ^ v[1] ^ v[2] ^ v[3];
}

std::uint64_t hash_bytes(const char* data, std::size_t size) {
    StreamHasher hasher;
    hasher.update(data, size);
    return hasher.digest();
}

Result<FileHash> hash_file_blocking(const std::string& path) {
    RegularFile file;
    Status opened = file.open(path);
    if (!opened) {
        return Result<FileHash>::err(opened.error());
    }
    std::vector<char> block(kBlockSize);
    StreamHasher hasher;
    std::uint64_t size = 0;
    for (;;) {
        Result<std::size_t> n = file.read(block.data(), block.size());
        if (!n) {
            return Result<FileHash>::err(n.error());
        }
        if (n.value() == 0) {
            break;
        }
        hasher.update(block.data(), n.value());
        size += n.value();
    }
    FileHash out;
    out.size = size;
    out.hash = hasher.digest();
    return Result<FileHash>::ok(out);
}

} // namespace vermilion
