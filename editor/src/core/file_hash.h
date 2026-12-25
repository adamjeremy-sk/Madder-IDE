// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A keyed 64-bit hash of a file's bytes (SipHash-2-4), fed in blocks or read from a path, to tell
// a real change from a touch.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "core/hash_key.h"
#include "core/result.h"

namespace vermilion {

// The size of a file and the hash of its bytes, as read in one pass.
struct FileHash {
    std::uint64_t size = 0;
    std::uint64_t hash = 0;
};

// SipHash-2-4 (Jean-Philippe Aumasson and Daniel J. Bernstein, 2012) over the bytes fed so far,
// with a secret key: without the key nobody can make a change with the same hash on purpose
// (LB-2). The default key is this process's (process_hash_key(), core/hash_key.h), new at every
// start, so a hash means something only inside the process that made it and is never stored. The
// digest does not depend on where the blocks are split; empty blocks are allowed; digest() may be
// called at any time and does not change the state, so more bytes can follow.
class StreamHasher {
public:
    StreamHasher();
    // With a key of the caller's: the tests use the key of SipHash's published reference values.
    explicit StreamHasher(const HashKey& key);
    StreamHasher(const StreamHasher&) = delete;
    StreamHasher& operator=(const StreamHasher&) = delete;

    void update(const char* data, std::size_t size);

    std::uint64_t digest() const;

private:
    std::uint64_t v_[4] = {};       // SipHash's state: v0 to v3
    unsigned char waiting_[8] = {}; // bytes not mixed yet: always fewer than 8
    std::size_t waiting_count_ = 0; // how many bytes of waiting_ are in use
    std::uint64_t length_ = 0;      // every byte fed so far
};

// The hash of a whole buffer with this process's key: the same value StreamHasher gives for the
// same bytes.
std::uint64_t hash_bytes(const char* data, std::size_t size);

// Reads the file at `path` in blocks of 64 KiB through RegularFile (core/regular_file.h) and
// returns its size and hash: the size and hash of its first bytes, up to its size when it was
// opened. Blocks the calling thread: call it from a worker thread when the file can be large. An
// error (the file is missing, not readable, a directory, a FIFO, a device or anything else that is
// not a regular file, or a read fails half way) is returned with the path and the reason in its
// message (RegularFile's errors); nothing is thrown and nothing is written.
Result<FileHash> hash_file_blocking(const std::string& path);

} // namespace vermilion
