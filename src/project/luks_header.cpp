// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The LUKS2 header check: both copies' binary fields, their checksums and their equality, then the
// JSON area (luks_json.cpp); and the header read from an open file.

#include "project/luks_header.h"

#include <glib.h>
#include <unistd.h>

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "project/luks_json.h"

namespace vermilion {

namespace {

// The binary fields of one copy (LUKS2 on-disk format): their offset and size in bytes.
struct Field {
    std::size_t offset;
    std::size_t size;
};
constexpr Field kMagic{0, 6};
constexpr Field kVersion{6, 2};
constexpr Field kHeaderSize{8, 8};
constexpr Field kSequence{16, 8};
constexpr Field kLabel{24, 48};
constexpr Field kChecksumAlgorithm{72, 32};
constexpr Field kSalt{104, 64};
constexpr Field kUuid{168, 40};
constexpr Field kSubsystem{208, 48};
constexpr Field kHeaderOffset{256, 8};
constexpr Field kPadding{264, 184};
constexpr Field kChecksum{448, 64};
constexpr Field kPaddingAfter{512, kLuksBinaryBytes - 512};

constexpr std::string_view kFirstMagic{"LUKS\xba\xbe", 6};
constexpr std::string_view kSecondMagic{"SKUL\xba\xbe", 6};
constexpr std::size_t kSha256Bytes = 32;
constexpr std::size_t kUuidCharacters = 36;

std::string_view field(std::string_view copy, Field f) {
    return copy.substr(f.offset, f.size);
}

std::uint64_t big_endian(std::string_view bytes) {
    std::uint64_t value = 0;
    for (const char c : bytes) {
        value = (value << 8) | static_cast<unsigned char>(c);
    }
    return value;
}

bool is_zero(std::string_view bytes) {
    return bytes.find_first_not_of('\0') == std::string_view::npos;
}

// `text` followed by NUL bytes up to the field's whole size.
bool holds_text(std::string_view bytes, std::string_view text) {
    return bytes.substr(0, text.size()) == text && is_zero(bytes.substr(text.size()));
}

// The SHA-256 of `copy` with its checksum field zeroed: what the field's first 32 bytes must hold.
std::string checksum_of(std::string_view copy) {
    g_autoptr(GChecksum) checksum = g_checksum_new(G_CHECKSUM_SHA256);
    const std::string zeros(kChecksum.size, '\0');
    const auto add = [&checksum](std::string_view part) {
        g_checksum_update(checksum, reinterpret_cast<const guchar*>(part.data()),
                          static_cast<gssize>(part.size()));
    };
    add(copy.substr(0, kChecksum.offset));
    add(zeros);
    add(copy.substr(kChecksum.offset + kChecksum.size));
    std::string digest(kSha256Bytes, '\0');
    gsize length = digest.size();
    g_checksum_get_digest(checksum, reinterpret_cast<guint8*>(digest.data()), &length);
    return digest;
}

// Why the copy at `offset` is not a sound copy of Vermilion's layout; empty when it is one.
std::string copy_fault(std::string_view copy, std::uint64_t offset) {
    const bool first = offset == 0;
    const bool magic = field(copy, kMagic) == (first ? kFirstMagic : kSecondMagic);
    if (!magic || big_endian(field(copy, kVersion)) != 2) {
        return luks_not_ours_reason(first ? "not LUKS2" : "no second header copy");
    }
    if (big_endian(field(copy, kHeaderSize)) != kLuksCopyBytes ||
        big_endian(field(copy, kHeaderOffset)) != offset) {
        return luks_not_ours_reason("a header layout Vermilion does not make");
    }
    if (!holds_text(field(copy, kChecksumAlgorithm), "sha256")) {
        return luks_not_ours_reason("a checksum other than SHA-256");
    }
    const std::string_view checksum = field(copy, kChecksum);
    if (checksum.substr(0, kSha256Bytes) != checksum_of(copy) ||
        !is_zero(checksum.substr(kSha256Bytes))) {
        return luks_not_ours_reason("a damaged header copy");
    }
    return {};
}

// Whether the two copies are equal in every byte but the fields that differ by design: the magic,
// the salt, the offset and the checksum.
bool copies_agree(std::string_view first, std::string_view second) {
    const std::pair<std::size_t, std::size_t> same[] = {
        {kMagic.offset + kMagic.size, kSalt.offset},
        {kSalt.offset + kSalt.size, kHeaderOffset.offset},
        {kHeaderOffset.offset + kHeaderOffset.size, kChecksum.offset},
        {kChecksum.offset + kChecksum.size, kLuksCopyBytes},
    };
    for (const auto& [from, to] : same) {
        if (first.substr(from, to - from) != second.substr(from, to - from)) {
            return false;
        }
    }
    return true;
}

// Whether `bytes` (the UUID field) is a UUID in lower case, 8-4-4-4-12, then NUL bytes only.
bool is_lower_uuid(std::string_view bytes) {
    for (std::size_t i = 0; i < kUuidCharacters; ++i) {
        const char c = bytes[i];
        const bool dash = i == 8 || i == 13 || i == 18 || i == 23;
        const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        if (dash ? c != '-' : !hex) {
            return false;
        }
    }
    return is_zero(bytes.substr(kUuidCharacters));
}

// Why the first copy's own fields are not Vermilion's; empty when they are.
std::string field_fault(std::string_view copy) {
    if (!is_zero(field(copy, kLabel))) {
        return luks_not_ours_reason("a LUKS label");
    }
    if (!is_zero(field(copy, kSubsystem))) {
        return luks_not_ours_reason("a subsystem");
    }
    if (!is_lower_uuid(field(copy, kUuid))) {
        return luks_not_ours_reason("a UUID Vermilion does not make");
    }
    if (!is_zero(field(copy, kPadding)) || !is_zero(field(copy, kPaddingAfter))) {
        return luks_not_ours_reason("data in its padding");
    }
    return {};
}

} // namespace

std::string luks_weaker_reason(int slot) {
    return "its key slot " + std::to_string(slot) + " is weaker than Vermilion's own";
}

std::string luks_not_ours_reason(std::string_view what) {
    return "it was not made by Vermilion or is damaged (" + std::string(what) + ")";
}

Result<LuksHeader> check_luks_header(std::string_view bytes, const LuksFloor& floor,
                                     LuksSlots expect) {
    if (bytes.size() < kLuksHeaderBytes) {
        return Result<LuksHeader>::err(Error{luks_not_ours_reason("a header cut short")});
    }
    const std::string_view first = bytes.substr(0, kLuksCopyBytes);
    const std::string_view second = bytes.substr(kLuksCopyBytes, kLuksCopyBytes);
    std::string fault = copy_fault(first, 0);
    if (fault.empty()) {
        fault = copy_fault(second, kLuksCopyBytes);
    }
    if (fault.empty() && !copies_agree(first, second)) {
        fault = kLuksCopiesDifferReason;
    }
    if (fault.empty()) {
        fault = field_fault(first);
    }
    if (!fault.empty()) {
        return Result<LuksHeader>::err(Error{std::move(fault)});
    }
    Result<std::vector<int>> slots = check_luks_json(first.substr(kLuksBinaryBytes), floor, expect);
    if (!slots) {
        return Result<LuksHeader>::err(slots.error());
    }
    LuksHeader header;
    header.uuid = std::string(field(first, kUuid).substr(0, kUuidCharacters));
    header.digits = header.uuid.substr(0, 8);
    header.slots = std::move(slots).value();
    header.fingerprint = luks_fingerprint(bytes);
    header.key_digest = luks_key_digest(first.substr(kLuksBinaryBytes));
    header.sequence = big_endian(field(first, kSequence));
    return Result<LuksHeader>::ok(std::move(header));
}

std::vector<LuksCopyNames> sound_luks_copies(std::string_view bytes) {
    std::vector<LuksCopyNames> names;
    for (const std::size_t at : {std::size_t{0}, kLuksCopyBytes}) {
        if (bytes.size() < at + kLuksCopyBytes) {
            break;
        }
        const std::string_view copy = bytes.substr(at, kLuksCopyBytes);
        if (copy_fault(copy, at).empty()) {
            const std::string_view uuid = field(copy, kUuid);
            names.push_back({std::string(uuid.substr(0, uuid.find('\0'))),
                             luks_key_digest(copy.substr(kLuksBinaryBytes)),
                             big_endian(field(copy, kSequence))});
        }
    }
    return names;
}

Result<LuksHeader> read_luks_header(int fd, const std::string& path, const LuksFloor& floor,
                                    LuksSlots expect) {
    std::string bytes(kLuksHeaderBytes, '\0');
    std::size_t done = 0;
    while (done < bytes.size()) {
        const ssize_t got =
            ::pread(fd, bytes.data() + done, bytes.size() - done, static_cast<off_t>(done));
        if (got < 0 && errno == EINTR) {
            continue;
        }
        if (got < 0) {
            return Result<LuksHeader>::err(
                Error{"Could not read " + path + ": " + g_strerror(errno)});
        }
        if (got == 0) {
            break;
        }
        done += static_cast<std::size_t>(got);
    }
    Result<LuksHeader> header =
        check_luks_header(std::string_view(bytes).substr(0, done), floor, expect);
    if (!header) {
        return Result<LuksHeader>::err(
            Error{"Could not open " + path + ": " + header.error().message});
    }
    return header;
}

std::string luks_fingerprint(std::string_view bytes) {
    const std::string_view checked = bytes.substr(0, kLuksHeaderBytes);
    g_autofree char* hex = g_compute_checksum_for_data(
        G_CHECKSUM_SHA256, reinterpret_cast<const guchar*>(checked.data()), checked.size());
    return hex;
}

} // namespace vermilion
