// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The GNU build ID found in an ELF file's note segments, with every offset checked before a read.

#include "project/elf_build_id.h"

#include <elf.h>
#include <glib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <optional>
#include <vector>

namespace vermilion {

namespace {

static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__, "the headers are read as they lie");

using BuildId = Result<std::string>;

BuildId refused(const std::string& reason) {
    return BuildId::err(Error{reason});
}

// Reads exactly `size` bytes at `offset`; false when the file ends first or a read fails.
bool read_at(int fd, void* buffer, std::size_t size, std::uint64_t offset) {
    auto* out = static_cast<char*>(buffer);
    while (size > 0) {
        const ssize_t got = ::pread(fd, out, size, static_cast<off_t>(offset));
        if (got < 0 && errno == EINTR) {
            continue;
        }
        if (got <= 0) {
            return false;
        }
        out += got;
        size -= static_cast<std::size_t>(got);
        offset += static_cast<std::uint64_t>(got);
    }
    return true;
}

// Whether `size` bytes at `offset` lie within `total` bytes, with no sum that could overflow.
bool within(std::uint64_t offset, std::uint64_t size, std::uint64_t total) {
    return offset <= total && size <= total - offset;
}

std::uint64_t padded(std::uint64_t size, std::uint64_t align) {
    return (size + align - 1) / align * align;
}

std::string hex(const unsigned char* bytes, std::size_t size) {
    static const char kDigits[] = "0123456789abcdef";
    std::string text;
    for (std::size_t i = 0; i < size; ++i) {
        text += kDigits[bytes[i] >> 4];
        text += kDigits[bytes[i] & 0xf];
    }
    return text;
}

// The build ID among the notes of one segment, aligned to `align`; "" when none is there, and
// none when a note runs past the segment. Each note: its header, its name from offset 12, its
// description from the next multiple of `align`, the next note after the description padded.
std::optional<std::string> find_in_notes(const std::vector<unsigned char>& notes,
                                         std::uint64_t align) {
    std::uint64_t at = 0;
    while (notes.size() - at >= sizeof(Elf64_Nhdr)) {
        const std::uint64_t left = notes.size() - at;
        Elf64_Nhdr header;
        std::memcpy(&header, notes.data() + at, sizeof header);
        const std::uint64_t desc_at = padded(sizeof header + header.n_namesz, align);
        if (desc_at > left || header.n_descsz > left - desc_at) {
            return std::nullopt;
        }
        const unsigned char* name = notes.data() + at + sizeof header;
        if (header.n_type == NT_GNU_BUILD_ID && header.n_namesz == 4 &&
            std::memcmp(name, "GNU", 4) == 0 && header.n_descsz >= 1 &&
            header.n_descsz <= kElfMaxBuildIdBytes) {
            return hex(notes.data() + at + desc_at, header.n_descsz);
        }
        const std::uint64_t next = desc_at + padded(header.n_descsz, align);
        if (next >= left) {
            break;
        }
        at += next;
    }
    return std::string();
}

} // namespace

Result<std::string> elf_build_id(int fd) {
    struct stat st {};
    if (::fstat(fd, &st) != 0) {
        return refused(g_strerror(errno));
    }
    if (!S_ISREG(st.st_mode)) {
        return refused("it is not a regular file");
    }
    const auto size = static_cast<std::uint64_t>(st.st_size);
    Elf64_Ehdr elf;
    if (size < sizeof elf || !read_at(fd, &elf, sizeof elf, 0)) {
        return refused("it is too short to be an ELF file");
    }
    if (std::memcmp(elf.e_ident, ELFMAG, SELFMAG) != 0 || elf.e_ident[EI_CLASS] != ELFCLASS64 ||
        elf.e_ident[EI_DATA] != ELFDATA2LSB) {
        return refused("it is not a 64-bit little-endian ELF file");
    }
    if (elf.e_phentsize != sizeof(Elf64_Phdr)) {
        return refused("its program headers are of the wrong size");
    }
    if (elf.e_phnum > kElfMaxProgramHeaders) {
        return refused("it has more than 128 program headers");
    }
    if (!within(elf.e_phoff, std::uint64_t{elf.e_phnum} * sizeof(Elf64_Phdr), size)) {
        return refused("its program headers lie past its end");
    }
    std::vector<Elf64_Phdr> headers(elf.e_phnum);
    if (!read_at(fd, headers.data(), headers.size() * sizeof(Elf64_Phdr), elf.e_phoff)) {
        return refused("its program headers could not be read");
    }
    std::uint64_t budget = kElfMaxNoteBytes;
    for (const Elf64_Phdr& segment : headers) {
        if (segment.p_type != PT_NOTE) {
            continue;
        }
        if (!within(segment.p_offset, segment.p_filesz, size)) {
            return refused("a note segment lies past its end");
        }
        if (segment.p_filesz > budget) {
            return refused("its notes are larger than 64 KiB");
        }
        budget -= segment.p_filesz;
        std::vector<unsigned char> notes(segment.p_filesz);
        if (!read_at(fd, notes.data(), notes.size(), segment.p_offset)) {
            return refused("its notes could not be read");
        }
        const std::optional<std::string> found = find_in_notes(notes, segment.p_align == 8 ? 8 : 4);
        if (!found) {
            return refused("a note runs past its segment");
        }
        if (!found->empty()) {
            return BuildId::ok(*found);
        }
    }
    return refused("it has no build ID");
}

} // namespace vermilion
