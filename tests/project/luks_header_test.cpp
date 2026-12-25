// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the LUKS2 header check's binary fields and two copies (headers built by luks_fixture),
// and of the header read from an open file.

#include "project/luks_header.h"

#include <fcntl.h>
#include <glib.h>
#include <gtest/gtest.h>
#include <unistd.h>

#include <string>
#include <vector>

#include "luks_fixture.h"
#include "project_test_util.h"

namespace {

using luks_fixture::big_endian;
using luks_fixture::header_bytes;
using luks_fixture::honest;
using luks_fixture::with_field;
using vermilion::check_luks_header;
using vermilion::kLuksFloor;
using vermilion::luks_not_ours_reason;
using vermilion::LuksSlots;

// The reason `bytes` is refused with at Vermilion's floor, expecting both key slots; "accepted"
// when it passes.
std::string refusal(const std::string& bytes) {
    const auto checked = check_luks_header(bytes, kLuksFloor, LuksSlots::Both);
    return checked ? "accepted" : checked.error().message;
}

const std::string kHonest = header_bytes(honest());

TEST(LuksHeader, TheFixedValuesAreVermilionsOwn) {
    EXPECT_EQ(kLuksFloor.memory_kib, 1048576);
    EXPECT_EQ(kLuksFloor.time, 4);
    EXPECT_EQ(vermilion::kLuksCopyBytes, 16384u);
    EXPECT_EQ(vermilion::kLuksHeaderBytes, 32768u);
    EXPECT_EQ(vermilion::kLuksDataOffset, 16777216u);
    EXPECT_EQ(vermilion::kLuksKeyslotsBytes, 16744448u);
}

TEST(LuksHeader, AcceptsAnHonestHeaderAndSaysWhatItHolds) {
    const auto checked = check_luks_header(kHonest, kLuksFloor, LuksSlots::Both);
    ASSERT_TRUE(checked) << checked.error().message;
    EXPECT_EQ(checked.value().uuid, luks_fixture::kUuid);
    EXPECT_EQ(checked.value().digits, "bd93179a");
    EXPECT_EQ(checked.value().slots, (std::vector<int>{0, 1}));
    EXPECT_EQ(checked.value().fingerprint, vermilion::luks_fingerprint(kHonest));
    EXPECT_EQ(checked.value().fingerprint.size(), 64u);
}

// The value that names a container on the list: the SHA-256 of the volume key's digest salt and
// digest, as their 32 bytes each. A header that copies the UUID but not the digest differs.
TEST(LuksHeader, TheKeyDigestNamesTheVolumeKey) {
    const auto bytes_of = [](const std::string& base64) {
        gsize size = 0;
        g_autofree guchar* bytes = g_base64_decode(base64.c_str(), &size);
        return std::string(reinterpret_cast<const char*>(bytes), size);
    };
    const std::string both = bytes_of(luks_fixture::kDigestSalt) + bytes_of(luks_fixture::kDigest);
    g_autofree char* want = g_compute_checksum_for_data(
        G_CHECKSUM_SHA256, reinterpret_cast<const guchar*>(both.data()), both.size());
    const auto checked = check_luks_header(kHonest, kLuksFloor, LuksSlots::Both);
    ASSERT_TRUE(checked) << checked.error().message;
    EXPECT_EQ(checked.value().key_digest, want);
    luks_fixture::Header clone = honest();
    clone.digest = "B6H5eabOhE8e4CYU0abq5jmvFY5AqBQd/1iyklTwjms=";
    const auto other = check_luks_header(header_bytes(clone), kLuksFloor, LuksSlots::Both);
    ASSERT_TRUE(other) << other.error().message;
    EXPECT_EQ(other.value().uuid, checked.value().uuid);
    EXPECT_NE(other.value().key_digest, checked.value().key_digest);
    EXPECT_EQ(other.value().key_digest.size(), 64u);
}

// The sequence number tells the newer of two headers of one container; each copy sound on its own
// says what it names, for a header the check refuses.
TEST(LuksHeader, TheSequenceNumberAndWhatEachSoundCopyNames) {
    luks_fixture::Header newer = honest();
    newer.seqid = 0x0102030405060708;
    EXPECT_EQ(check_luks_header(kHonest, kLuksFloor, LuksSlots::Both).value().sequence, 4u);
    EXPECT_EQ(check_luks_header(header_bytes(newer), kLuksFloor, LuksSlots::Both).value().sequence,
              0x0102030405060708u);
    const std::string digest =
        check_luks_header(kHonest, kLuksFloor, LuksSlots::Both).value().key_digest;
    const auto names = [](const std::string& bytes) {
        std::string listed;
        for (const vermilion::LuksCopyNames& copy : vermilion::sound_luks_copies(bytes)) {
            listed += copy.uuid + " " + copy.key_digest.substr(0, 8) + ";";
        }
        return listed;
    };
    const std::string honest_copy = luks_fixture::kUuid + " " + digest.substr(0, 8) + ";";
    EXPECT_EQ(names(kHonest), honest_copy + honest_copy);
    EXPECT_EQ(vermilion::sound_luks_copies(header_bytes(newer))[1].sequence, 0x0102030405060708u);
    std::string damaged = kHonest;
    damaged[5000] ^= 1; // the first copy's JSON, its checksum not made again
    EXPECT_EQ(names(damaged), honest_copy);
    damaged[16384 + 5000] ^= 1;
    EXPECT_EQ(names(damaged), "");
    EXPECT_EQ(names(kHonest.substr(0, 16384)), honest_copy);
    EXPECT_EQ(names(""), "");
    // Another UUID in one copy, a JSON area without a digest in the other: each as it is.
    const std::string other = with_field(kHonest, luks_fixture::kUuidAt, "0", 0);
    EXPECT_EQ(names(other), "0" + honest_copy.substr(1) + honest_copy);
    const std::string no_digest = luks_fixture::with_json(kHonest, "{}", 1);
    EXPECT_EQ(names(no_digest), honest_copy + luks_fixture::kUuid + " ;");
}

TEST(LuksHeader, AcceptsEachStateOfTheKeySlots) {
    const auto password =
        check_luks_header(header_bytes(honest({0})), kLuksFloor, LuksSlots::Password);
    ASSERT_TRUE(password) << password.error().message;
    EXPECT_EQ(password.value().slots, (std::vector<int>{0}));
    const auto recovery =
        check_luks_header(header_bytes(honest({1})), kLuksFloor, LuksSlots::RecoveryOnly);
    ASSERT_TRUE(recovery) << recovery.error().message;
    EXPECT_EQ(recovery.value().slots, (std::vector<int>{1}));
}

TEST(LuksHeader, LooksOnlyAtTheFirst32KiB) {
    EXPECT_EQ(refusal(kHonest + "anything after the header"), "accepted");
    EXPECT_EQ(refusal(kHonest.substr(0, 32767)), luks_not_ours_reason("a header cut short"));
    EXPECT_EQ(refusal(""), luks_not_ours_reason("a header cut short"));
}

TEST(LuksHeader, TheFingerprintChangesWithAnyByte) {
    const std::string other = with_field(kHonest, luks_fixture::kSeqidAt, big_endian(5));
    EXPECT_EQ(refusal(other), "accepted");
    EXPECT_NE(vermilion::luks_fingerprint(other), vermilion::luks_fingerprint(kHonest));
    EXPECT_EQ(vermilion::luks_fingerprint(kHonest + "x"), vermilion::luks_fingerprint(kHonest));
}

TEST(LuksHeader, RefusesWhatIsNotLuks2) {
    EXPECT_EQ(refusal(std::string(32768, '\0')), luks_not_ours_reason("not LUKS2"));
    // LUKS1 has the same magic and version 1.
    EXPECT_EQ(refusal(with_field(kHonest, luks_fixture::kVersionAt, std::string("\x00\x01", 2))),
              luks_not_ours_reason("not LUKS2"));
    EXPECT_EQ(refusal(with_field(kHonest, 0, "SKUL", 0)), luks_not_ours_reason("not LUKS2"));
}

TEST(LuksHeader, RefusesAMissingSecondCopy) {
    std::string bytes = kHonest;
    bytes.replace(16384, 16384, std::string(16384, '\0'));
    EXPECT_EQ(refusal(bytes), luks_not_ours_reason("no second header copy"));
    EXPECT_EQ(refusal(with_field(kHonest, 0, "LUKS", 1)),
              luks_not_ours_reason("no second header copy"));
}

TEST(LuksHeader, RefusesAnotherLayout) {
    const std::string layout = luks_not_ours_reason("a header layout Vermilion does not make");
    // A 64 KiB header (--luks2-metadata-size 64k) says so in both copies.
    EXPECT_EQ(refusal(with_field(kHonest, luks_fixture::kHeaderSizeAt, big_endian(65536))), layout);
    EXPECT_EQ(refusal(with_field(kHonest, luks_fixture::kHeaderOffsetAt, big_endian(16384), 0)),
              layout);
    EXPECT_EQ(refusal(with_field(kHonest, luks_fixture::kHeaderOffsetAt, big_endian(0), 1)),
              layout);
}

TEST(LuksHeader, ReadsTheChecksumAlgorithmRatherThanAssumingIt) {
    const std::string other = luks_not_ours_reason("a checksum other than SHA-256");
    EXPECT_EQ(refusal(with_field(kHonest, luks_fixture::kChecksumAlgorithmAt, "sha512")), other);
    EXPECT_EQ(refusal(with_field(kHonest, luks_fixture::kChecksumAlgorithmAt, "sha2567")), other);
    EXPECT_EQ(refusal(with_field(kHonest, luks_fixture::kChecksumAlgorithmAt,
                                 std::string("sha1\0\0", 6), 1)),
              other);
}

TEST(LuksHeader, RefusesADamagedCopy) {
    const std::string damaged = luks_not_ours_reason("a damaged header copy");
    for (const std::size_t at : {std::size_t{20}, std::size_t{5000}, std::size_t{16383}}) {
        std::string first = kHonest;
        first[at] = static_cast<char>(first[at] ^ 1);
        EXPECT_EQ(refusal(first), damaged) << at;
        std::string second = kHonest;
        second[16384 + at] = static_cast<char>(second[16384 + at] ^ 1);
        EXPECT_EQ(refusal(second), damaged) << at;
    }
    // The checksum field's last 32 bytes must be zero; they are not part of the SHA-256.
    std::string tail = kHonest;
    tail[luks_fixture::kChecksumAt + 40] = 1;
    EXPECT_EQ(refusal(tail), damaged);
}

TEST(LuksHeader, RefusesCopiesThatDiffer) {
    // Pass 2's H1: a newer second copy, sound on its own, with a null data cipher.
    const std::string null_cipher = luks_fixture::replaced(
        luks_fixture::json_text(honest()), "\"encryption\":\"aes-xts-plain64\",\"sector_size\"",
        "\"encryption\":\"cipher_null-ecb\",\"sector_size\"");
    const std::string newer = with_field(luks_fixture::with_json(kHonest, null_cipher, 1),
                                         luks_fixture::kSeqidAt, big_endian(5), 1);
    EXPECT_EQ(refusal(newer), vermilion::kLuksCopiesDifferReason);
    // Each field alone: the sequence number, the label, the UUID, the JSON, the padding.
    EXPECT_EQ(refusal(with_field(kHonest, luks_fixture::kSeqidAt, big_endian(5), 1)),
              vermilion::kLuksCopiesDifferReason);
    EXPECT_EQ(refusal(with_field(kHonest, luks_fixture::kLabelAt, "x", 0)),
              vermilion::kLuksCopiesDifferReason);
    EXPECT_EQ(refusal(with_field(kHonest, luks_fixture::kUuidAt, "c", 1)),
              vermilion::kLuksCopiesDifferReason);
    EXPECT_EQ(refusal(with_field(kHonest, 16000, "}", 0)), vermilion::kLuksCopiesDifferReason);
    EXPECT_EQ(refusal(with_field(kHonest, 600, "x", 1)), vermilion::kLuksCopiesDifferReason);
}

TEST(LuksHeader, AllowsTheFieldsThatDifferByDesign) {
    luks_fixture::Header same_salts = honest();
    same_salts.second_salt = same_salts.first_salt;
    EXPECT_EQ(refusal(header_bytes(same_salts)), "accepted");
    EXPECT_NE(kHonest.substr(luks_fixture::kSaltAt, 64),
              kHonest.substr(16384 + luks_fixture::kSaltAt, 64));
    EXPECT_EQ(refusal(kHonest), "accepted");
}

TEST(LuksHeader, RefusesALabelASubsystemAndPadding) {
    EXPECT_EQ(refusal(with_field(kHonest, luks_fixture::kLabelAt, "My secret project")),
              luks_not_ours_reason("a LUKS label"));
    EXPECT_EQ(refusal(with_field(kHonest, luks_fixture::kLabelAt + 47, "x")),
              luks_not_ours_reason("a LUKS label"));
    EXPECT_EQ(refusal(with_field(kHonest, luks_fixture::kSubsystemAt, "vermilion")),
              luks_not_ours_reason("a subsystem"));
    EXPECT_EQ(refusal(with_field(kHonest, luks_fixture::kPaddingAt, "x")),
              luks_not_ours_reason("data in its padding"));
    EXPECT_EQ(refusal(with_field(kHonest, 4095, "x")), luks_not_ours_reason("data in its padding"));
}

TEST(LuksHeader, RefusesAUuidThatIsNotOne) {
    const std::string not_one = luks_not_ours_reason("a UUID Vermilion does not make");
    const std::vector<std::string> bad = {
        std::string("x/../../etc\n", 12),
        "BD93179A-8CB3-4187-BF0B-6BDD37E38C85",
        "bd93179A-8cb3-4187-bf0b-6bdd37e38c85",
        "bd93179a8cb341874bf0b6bdd37e38c85000",
        "bd93179a-8cb3-4187-bf0b-6bdd37e38c8",
        "bd93179a-8cb3-4187-bf0b-6bdd37e38c85-",
        "bd93179a-8cb3-4187-bf0b-6bdd37e38c85 ",
        "{d93179a-8cb3-4187-bf0b-6bdd37e38c85",
        "",
    };
    for (std::string uuid : bad) {
        uuid.resize(40, '\0');
        EXPECT_EQ(refusal(with_field(kHonest, luks_fixture::kUuidAt, uuid)), not_one) << uuid;
    }
}

class LuksHeaderFile : public project_test::FolderTest {};

TEST_F(LuksHeaderFile, ReadsWithoutMovingTheOffset) {
    make_file("a.madder", kHonest + std::string(4096, 'd'));
    const int fd = ::open(at("a.madder").c_str(), O_RDONLY | O_CLOEXEC);
    ASSERT_GE(fd, 0);
    ASSERT_EQ(::lseek(fd, 123, SEEK_SET), 123);
    const auto read = vermilion::read_luks_header(fd, at("a.madder"), kLuksFloor, LuksSlots::Both);
    EXPECT_EQ(::lseek(fd, 0, SEEK_CUR), 123);
    ::close(fd);
    ASSERT_TRUE(read) << read.error().message;
    EXPECT_EQ(read.value().fingerprint, vermilion::luks_fingerprint(kHonest));
}

TEST_F(LuksHeaderFile, NamesThePathInEveryRefusal) {
    make_file("short.madder", kHonest.substr(0, 20000));
    make_file("label.madder", with_field(kHonest, luks_fixture::kLabelAt, "name"));
    for (const char* name : {"short.madder", "label.madder"}) {
        const int fd = ::open(at(name).c_str(), O_RDONLY | O_CLOEXEC);
        ASSERT_GE(fd, 0);
        const auto read = vermilion::read_luks_header(fd, at(name), kLuksFloor, LuksSlots::Both);
        ::close(fd);
        ASSERT_FALSE(read);
        const std::string reason = std::string(name) == "short.madder"
                                       ? luks_not_ours_reason("a header cut short")
                                       : luks_not_ours_reason("a LUKS label");
        EXPECT_EQ(read.error().message, "Could not open " + at(name) + ": " + reason);
    }
}

TEST_F(LuksHeaderFile, GivesTheSystemsReasonWhenTheReadFails) {
    const int fd = ::open(root_.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    ASSERT_GE(fd, 0);
    const auto read = vermilion::read_luks_header(fd, root_, kLuksFloor, LuksSlots::Both);
    ::close(fd);
    ASSERT_FALSE(read);
    EXPECT_EQ(read.error().message, "Could not read " + root_ + ": Is a directory");
}

} // namespace
