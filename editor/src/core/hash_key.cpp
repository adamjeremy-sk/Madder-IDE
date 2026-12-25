// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The file hash's key: bytes from getrandom(), else /dev/urandom, else the clock (weak).

#include "core/hash_key.h"

#include <fcntl.h>
#include <glib.h>
#include <sys/random.h>
#include <unistd.h>

#include <cerrno>

#include "core/log.h"

namespace vermilion {

namespace {

// Reads the eight bytes as one word, the first byte lowest.
std::uint64_t load_word(const unsigned char* bytes) {
    return static_cast<std::uint64_t>(bytes[0]) | (static_cast<std::uint64_t>(bytes[1]) << 8) |
           (static_cast<std::uint64_t>(bytes[2]) << 16) |
           (static_cast<std::uint64_t>(bytes[3]) << 24) |
           (static_cast<std::uint64_t>(bytes[4]) << 32) |
           (static_cast<std::uint64_t>(bytes[5]) << 40) |
           (static_cast<std::uint64_t>(bytes[6]) << 48) |
           (static_cast<std::uint64_t>(bytes[7]) << 56);
}

// Fills out with the kernel's getrandom().
bool from_kernel(unsigned char* out, std::size_t size) {
    return fill_key_bytes(
        [](unsigned char* buffer, std::size_t count) -> long {
            return static_cast<long>(getrandom(buffer, count, 0));
        },
        out, size);
}

// Fills out from /dev/urandom, opening it again when a signal stops the open.
bool from_device(unsigned char* out, std::size_t size) {
    int fd;
    do {
        fd = ::open("/dev/urandom", O_RDONLY | O_CLOEXEC | O_NOCTTY);
    } while (fd < 0 && errno == EINTR);
    if (fd < 0) {
        return false;
    }
    const bool complete = fill_key_bytes(
        [fd](unsigned char* buffer, std::size_t count) -> long {
            return static_cast<long>(::read(fd, buffer, count));
        },
        out, size);
    ::close(fd);
    return complete;
}

} // namespace

bool fill_key_bytes(const KeyRead& read, unsigned char* out, std::size_t size) {
    std::size_t done = 0;
    while (done < size) {
        const long result = read(out + done, size - done);
        if (result < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (result == 0) {
            return false;
        }
        done += static_cast<std::size_t>(result);
    }
    return true;
}

MadeKey make_hash_key(const KeySources& sources) {
    MadeKey made;
    unsigned char bytes[kHashKeyBytes] = {};
    if ((sources.kernel != nullptr && sources.kernel(bytes, kHashKeyBytes)) ||
        (sources.device != nullptr && sources.device(bytes, kHashKeyBytes))) {
        made.key.k0 = load_word(bytes);
        made.key.k1 = load_word(bytes + 8);
        return made;
    }
    made.key.k0 = static_cast<std::uint64_t>(g_get_real_time());
    made.key.k1 = (static_cast<std::uint64_t>(g_get_monotonic_time()) << 22) ^
                  static_cast<std::uint64_t>(getpid());
    made.weak = true;
    logging::warning(kWeakKeyWarning);
    return made;
}

KeySources system_key_sources() {
    KeySources sources;
    sources.kernel = from_kernel;
    sources.device = from_device;
    return sources;
}

const MadeKey& process_hash_key() {
    // C++11 makes a function-local static's first initialisation thread-safe.
    static const MadeKey made = make_hash_key(system_key_sources());
    return made;
}

} // namespace vermilion
