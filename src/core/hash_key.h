// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The secret key of the file hash: 128 random bits, made once per process (LB-2).

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

namespace vermilion {

// SipHash's key (core/file_hash.h): two words, each read from 8 bytes with the first byte lowest.
struct HashKey {
    std::uint64_t k0 = 0;
    std::uint64_t k1 = 0;
};

// The size of a key in bytes.
inline constexpr std::size_t kHashKeyBytes = 16;

// One source of random bytes: fills all `size` bytes of `out` and returns true, or returns false
// (and what `out` holds then is not used).
using KeySource = bool (*)(unsigned char* out, std::size_t size);

// Where a key's bytes come from, tried in this order. A null source counts as one that failed.
struct KeySources {
    KeySource kernel = nullptr; // the getrandom() system call
    KeySource device = nullptr; // the file /dev/urandom
};

// A key, and whether it is the weak one.
struct MadeKey {
    HashKey key;
    // Both sources failed, so the key came from the clock and the process number: someone who can
    // guess them could again make a change with the same hash on purpose (Adam, 2026-12-10, C).
    bool weak = false;
};

// The warning logged when a key is weak.
inline constexpr const char* kWeakKeyWarning =
    "No random key for the file hash: one made from the clock is used, so a change made to match "
    "the hash on purpose could go unnoticed";

// Makes a key from the kernel's 16 bytes or, when that fails, from the device's. When both fail,
// the key is weak: k0 is the wall clock in microseconds (g_get_real_time()), and k1 is the
// monotonic clock in microseconds (g_get_monotonic_time()) shifted left by 22 bits, XOR the
// process number (which is below 2^22); kWeakKeyWarning is then logged as a warning (core/log.h).
MadeKey make_hash_key(const KeySources& sources);

// One read of at most `size` bytes into `out`, as getrandom() and read() make it: the number of
// bytes read (0 when the input has ended), or -1 with errno set.
using KeyRead = std::function<long(unsigned char* out, std::size_t size)>;

// Fills all `size` bytes of `out` through `read` (LB-26), calling it as often as it takes: each
// call asks for the bytes still missing, at their place, and a call that fails with EINTR (a
// signal stopped it) is made again. True once all `size` bytes are read (at once for a `size` of
// 0, with no call); false at the first call that gives 0 bytes or fails with any other errno.
bool fill_key_bytes(const KeyRead& read, unsigned char* out, std::size_t size);

// This system's sources: getrandom(), and the file /dev/urandom (opened again when a signal stops
// the open), both read through fill_key_bytes().
KeySources system_key_sources();

// The key of this process: made with system_key_sources() at the first call, which may come from
// any thread, and the same object at every later call.
const MadeKey& process_hash_key();

} // namespace vermilion
