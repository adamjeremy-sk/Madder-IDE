// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the build ID read from an ELF file: the test program's own, as readelf shows it, and
// hostile and truncated images built in code.

#include <elf.h>
#include <fcntl.h>
#include <glib.h>
#include <gtest/gtest.h>
#include <unistd.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <functional>
#include <string>

#include "project/elf_build_id.h"
#include "project_test_util.h"

namespace {

const std::string kId = "0123456789abcdef0123456789abcdef01234567";

// One note: its header, its name padded, its description padded, aligned to `align`.
std::string note(std::uint32_t type, const std::string& name, const std::string& desc,
                 std::size_t align = 4) {
    Elf64_Nhdr header{static_cast<Elf64_Word>(name.size()), static_cast<Elf64_Word>(desc.size()),
                      type};
    std::string bytes(reinterpret_cast<const char*>(&header), sizeof header);
    bytes += name;
    bytes.resize((bytes.size() + align - 1) / align * align, '\0');
    bytes += desc;
    bytes.resize((bytes.size() + align - 1) / align * align, '\0');
    return bytes;
}

// The 20 bytes of kId.
std::string id_bytes() {
    std::string bytes;
    for (std::size_t i = 0; i < kId.size(); i += 2) {
        bytes += static_cast<char>(std::stoi(kId.substr(i, 2), nullptr, 16));
    }
    return bytes;
}

std::string build_id_note(std::size_t align = 4) {
    return note(NT_GNU_BUILD_ID, std::string("GNU\0", 4), id_bytes(), align);
}

std::string abi_tag_note() {
    return note(NT_GNU_ABI_TAG, std::string("GNU\0", 4), std::string(16, '\0'));
}

// An ELF64 image: its header, one PT_NOTE program header at offset 64, then `notes`.
std::string elf_image(const std::string& notes, std::uint64_t align = 4) {
    Elf64_Ehdr elf{};
    std::memcpy(elf.e_ident, ELFMAG, SELFMAG);
    elf.e_ident[EI_CLASS] = ELFCLASS64;
    elf.e_ident[EI_DATA] = ELFDATA2LSB;
    elf.e_ident[EI_VERSION] = EV_CURRENT;
    elf.e_type = ET_DYN;
    elf.e_machine = EM_X86_64;
    elf.e_phoff = sizeof elf;
    elf.e_ehsize = sizeof elf;
    elf.e_phentsize = sizeof(Elf64_Phdr);
    elf.e_phnum = 1;
    Elf64_Phdr segment{};
    segment.p_type = PT_NOTE;
    segment.p_offset = sizeof elf + sizeof segment;
    segment.p_filesz = notes.size();
    segment.p_memsz = notes.size();
    segment.p_align = align;
    return std::string(reinterpret_cast<const char*>(&elf), sizeof elf) +
           std::string(reinterpret_cast<const char*>(&segment), sizeof segment) + notes;
}

// Writes `value` over the bytes of an image at `offset`.
template <typename T>
void put(std::string& image, std::size_t offset, T value) {
    image.replace(offset, sizeof value, reinterpret_cast<const char*>(&value), sizeof value);
}

constexpr std::size_t kPhdr = sizeof(Elf64_Ehdr);
constexpr std::size_t kNotes = kPhdr + sizeof(Elf64_Phdr);

class ElfBuildIdTest : public project_test::FolderTest {
protected:
    // The build ID of `image`, written as a file and opened.
    vermilion::Result<std::string> id_of(const std::string& image) {
        make_file("image", image);
        const int fd = ::open(at("image").c_str(), O_RDONLY | O_CLOEXEC);
        EXPECT_GE(fd, 0);
        auto id = vermilion::elf_build_id(fd);
        ::close(fd);
        return id;
    }
};

TEST_F(ElfBuildIdTest, TheTestProgramsOwnIsReadelfs) {
    gchar* readelf = g_find_program_in_path("readelf");
    if (readelf == nullptr) {
        GTEST_SKIP() << "readelf is not installed";
    }
    const std::string self = std::filesystem::read_symlink("/proc/self/exe").string();
    const gchar* argv[] = {readelf, "-n", self.c_str(), nullptr};
    gchar* out = nullptr;
    gint status = 0;
    ASSERT_TRUE(g_spawn_sync(nullptr, const_cast<gchar**>(argv), nullptr,
                             G_SPAWN_STDERR_TO_DEV_NULL, nullptr, nullptr, &out, nullptr, &status,
                             nullptr));
    const std::string text = out;
    g_free(out);
    g_free(readelf);
    const std::size_t at = text.find("Build ID: ");
    ASSERT_NE(at, std::string::npos);
    const std::string expected = text.substr(at + 10, text.find('\n', at) - at - 10);
    const int fd = ::open("/proc/self/exe", O_RDONLY | O_CLOEXEC);
    ASSERT_GE(fd, 0);
    const off_t before = ::lseek(fd, 0, SEEK_CUR);
    const auto id = vermilion::elf_build_id(fd);
    EXPECT_EQ(::lseek(fd, 0, SEEK_CUR), before);
    ::close(fd);
    ASSERT_TRUE(id) << id.error().message;
    EXPECT_EQ(id.value(), expected);
}

TEST_F(ElfBuildIdTest, FindsTheIdAmongTheNotes) {
    for (const std::string& image :
         {elf_image(build_id_note()), elf_image(abi_tag_note() + build_id_note()),
          elf_image(build_id_note(8), 8), elf_image(build_id_note() + std::string(8, '\0'))}) {
        const auto id = id_of(image);
        ASSERT_TRUE(id) << id.error().message;
        EXPECT_EQ(id.value(), kId);
    }
}

TEST_F(ElfBuildIdTest, RefusesHostileAndTruncatedImages) {
    const std::string good = elf_image(build_id_note());
    struct Case {
        const char* what;
        std::function<void(std::string&)> change;
        const char* reason;
    };
    const Case cases[] = {
        {"empty", [](std::string& i) { i.clear(); }, "it is too short to be an ELF file"},
        {"cut in its header", [](std::string& i) { i.resize(63); }, "too short"},
        {"no ELF mark", [](std::string& i) { i[1] = 'X'; }, "not a 64-bit little-endian ELF"},
        {"32-bit", [](std::string& i) { i[EI_CLASS] = ELFCLASS32; }, "not a 64-bit little"},
        {"big-endian", [](std::string& i) { i[EI_DATA] = ELFDATA2MSB; }, "not a 64-bit little"},
        {"program headers of another size",
         [](std::string& i) { put<Elf64_Half>(i, offsetof(Elf64_Ehdr, e_phentsize), 32); },
         "its program headers are of the wrong size"},
        {"129 program headers",
         [](std::string& i) { put<Elf64_Half>(i, offsetof(Elf64_Ehdr, e_phnum), 129); },
         "it has more than 128 program headers"},
        {"PN_XNUM program headers",
         [](std::string& i) { put<Elf64_Half>(i, offsetof(Elf64_Ehdr, e_phnum), 0xffff); },
         "more than 128"},
        {"program headers past the end",
         [](std::string& i) { put<Elf64_Off>(i, offsetof(Elf64_Ehdr, e_phoff), i.size() - 8); },
         "its program headers lie past its end"},
        {"program headers at a huge offset",
         [](std::string& i) { put<Elf64_Off>(i, offsetof(Elf64_Ehdr, e_phoff), ~0ull - 8); },
         "its program headers lie past its end"},
        {"cut in its program headers", [](std::string& i) { i.resize(kPhdr + 20); },
         "its program headers lie past its end"},
        {"notes past the end",
         [](std::string& i) { put<Elf64_Off>(i, kPhdr + offsetof(Elf64_Phdr, p_offset), 4096); },
         "a note segment lies past its end"},
        {"notes longer than the file",
         [](std::string& i) { put<Elf64_Xword>(i, kPhdr + offsetof(Elf64_Phdr, p_filesz), 999); },
         "a note segment lies past its end"},
        {"notes at a huge offset",
         [](std::string& i) { put<Elf64_Off>(i, kPhdr + offsetof(Elf64_Phdr, p_offset), ~0ull); },
         "a note segment lies past its end"},
        {"a name past its segment",
         [](std::string& i) { put<Elf64_Word>(i, kNotes + offsetof(Elf64_Nhdr, n_namesz), 40); },
         "a note runs past its segment"},
        {"a huge name", [](std::string& i) { put<Elf64_Word>(i, kNotes, 0xfffffffcu); },
         "a note runs past"},
        {"a description past its segment",
         [](std::string& i) { put<Elf64_Word>(i, kNotes + offsetof(Elf64_Nhdr, n_descsz), 21); },
         "a note runs past its segment"},
        {"a huge description",
         [](std::string& i) {
             put<Elf64_Word>(i, kNotes + offsetof(Elf64_Nhdr, n_descsz), 0xffffffffu);
         },
         "a note runs past its segment"},
        {"notes over 64 KiB",
         [](std::string& i) {
             i.resize(kNotes + 70000, '\0');
             put<Elf64_Xword>(i, kPhdr + offsetof(Elf64_Phdr, p_filesz), 65537);
         },
         "its notes are larger than 64 KiB"},
        {"no build ID", [](std::string& i) { i = elf_image(abi_tag_note()); },
         "it has no build ID"},
        {"an empty build ID",
         [](std::string& i) { i = elf_image(note(NT_GNU_BUILD_ID, std::string("GNU\0", 4), "")); },
         "it has no build ID"},
        {"a build ID named otherwise",
         [](std::string& i) { i = elf_image(note(NT_GNU_BUILD_ID, "XYZ", id_bytes())); },
         "it has no build ID"},
        {"no note segment",
         [](std::string& i) { put<Elf64_Word>(i, kPhdr + offsetof(Elf64_Phdr, p_type), PT_LOAD); },
         "it has no build ID"},
    };
    for (const Case& c : cases) {
        std::string image = good;
        c.change(image);
        const auto id = id_of(image);
        ASSERT_FALSE(id) << c.what;
        EXPECT_NE(id.error().message.find(c.reason), std::string::npos)
            << c.what << ": " << id.error().message;
    }
}

TEST_F(ElfBuildIdTest, RefusesAFolder) {
    const int fd = ::open(root_.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    ASSERT_GE(fd, 0);
    const auto id = vermilion::elf_build_id(fd);
    ::close(fd);
    ASSERT_FALSE(id);
    EXPECT_EQ(id.error().message, "it is not a regular file");
}

} // namespace
