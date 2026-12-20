// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the LUKS2 header check's JSON area: its text, and the exact shape of Vermilion's
// metadata, each refusal one edit away from an honest header built by luks_fixture.

#include "project/luks_json.h"

#include <gtest/gtest.h>
#include <json-glib/json-glib.h>

#include <string>
#include <vector>

#include "luks_fixture.h"
#include "project/luks_header.h"
#include "project/luks_json_text.h"

namespace {

using luks_fixture::header_bytes;
using luks_fixture::honest;
using vermilion::kLuksFloor;
using vermilion::luks_not_ours_reason;
using vermilion::LuksFloor;
using vermilion::LuksSlots;

// The reason the header of `header` with the JSON area `area` is refused with; "accepted" when it
// passes.
std::string refusal_of(const luks_fixture::Header& header, const std::string& area,
                       LuksSlots expect, const LuksFloor& floor = kLuksFloor) {
    const std::string bytes = luks_fixture::with_json(header_bytes(header), area);
    const auto checked = vermilion::check_luks_header(bytes, floor, expect);
    return checked ? "accepted" : checked.error().message;
}

std::string refusal_of(const luks_fixture::Header& header, LuksSlots expect = LuksSlots::Both) {
    return refusal_of(header, luks_fixture::json_text(header), expect);
}

const std::string kNotPlain = luks_not_ours_reason("a JSON area that is not plain JSON");
const std::string kMetadata = luks_not_ours_reason("metadata Vermilion does not make");
const std::string kConfig = luks_not_ours_reason("a config Vermilion does not make");
const std::string kSegment = luks_not_ours_reason("a data segment Vermilion does not make");
const std::string kSlots = luks_not_ours_reason("key slots other than Vermilion's");
const std::string kSlot = luks_not_ours_reason("a key slot Vermilion does not make");
const std::string kDigest = luks_not_ours_reason("a digest Vermilion does not make");
const std::string kWeaker = vermilion::luks_weaker_reason(0);

// One edit of the honest JSON text of key slot 0 alone, and what the check says of it.
struct Edit {
    std::string from;
    std::string to;
    std::string reason;
};

const std::string kKdf0 = "\"kdf\":{\"type\":\"argon2id\",\"time\":4,\"memory\":1048576,\"cpus\":4,"
                          "\"salt\":\"" +
                          luks_fixture::kSlotSalt0 + "\"}";

const std::vector<Edit> kEdits = {
    // The text: only what cryptsetup writes, so json-glib and json-c cannot read it differently.
    {"{\"keyslots\"", "{ \"keyslots\"", kNotPlain},
    {"\"tokens\":{},", "\"tokens\":{},\n", kNotPlain},
    {"\"dynamic\"", "\"dyn\\u0061mic\"", kNotPlain},
    {"Qd/1", "Qd\\/1", kNotPlain},
    {"\"dynamic\"", "\"dynamic\xc3\xa9\"", kNotPlain},
    {"\"dynamic\"", "\"dynamic\xff\"", kNotPlain},
    {"\"dynamic\"", "\"dyna\tmic\"", kNotPlain},
    {"\"iv_tweak\":\"0\"", "\"iv_tweak\":'0'", kNotPlain},
    {"\"sector_size\":4096", "\"sector_size\":0x1000", kNotPlain},
    {"\"sector_size\":4096", "\"sector_size\":04096", kNotPlain},
    // json-glib reads 04 as 4 and 010 as 8 (octal), where another parser may read 10 or refuse.
    {"\"cpus\":4", "\"cpus\":04", kNotPlain},
    {"\"time\":4", "\"time\":010", kNotPlain},
    {"\"sector_size\":4096", "\"sector_size\":+4096", kNotPlain},
    {"\"sector_size\":4096", "\"sector_size\":-4096", kNotPlain},
    {"\"sector_size\":4096", "\"sector_size\":4096.0", kNotPlain},
    {"\"sector_size\":4096", "\"sector_size\":4.096e3", kNotPlain},
    {"\"iterations\":1000", "\"iterations\":2147483648", kNotPlain},
    {"\"iterations\":1000", "\"iterations\":99999999999999999999", kNotPlain},
    {"\"tokens\":{}", "\"tokens\":{},\"x\":true", kNotPlain},
    {"\"tokens\":{}", "\"tokens\":null", kNotPlain},
    {"\"tokens\":{}", "\"tokens\":/**/{}", kNotPlain},
    {"\"tokens\":{}", "\"tokens\":{\"a\":{\"b\":{\"c\":{}}}}", kNotPlain},
    // A name twice: json-glib keeps the last, so the first could say anything to another parser.
    {"\"tokens\":{}", "\"tokens\":{},\"tokens\":{}", kNotPlain},
    {"\"encryption\":\"aes-xts-plain64\",\"sector_size\"",
     "\"encryption\":\"cipher_null-ecb\",\"encryption\":\"aes-xts-plain64\",\"sector_size\"",
     kNotPlain},
    {"\"time\":4", "\"time\":1,\"time\":4", kNotPlain},
    // The top, the tokens and the config.
    {"\"tokens\":{}", "\"tokens\":{},\"vermilion\":{}", kMetadata},
    {",\"config\":{\"json_size\":\"12288\",\"keyslots_size\":\"16744448\"}", "", kMetadata},
    {"\"tokens\":{}", "\"tokens\":[]", kMetadata},
    {"\"tokens\":{}",
     "\"tokens\":{\"0\":{\"type\":\"luks2-keyring\",\"keyslots\":[\"0\"],\"key_description\":"
     "\"v\"}}",
     luks_not_ours_reason("a token")},
    {"\"keyslots_size\":\"16744448\"}",
     "\"keyslots_size\":\"16744448\",\"requirements\":{\"mandatory\":[\"online-reencrypt-v2\"]}}",
     luks_not_ours_reason("a requirement, such as an unfinished reencryption")},
    {"\"keyslots_size\":\"16744448\"}",
     "\"keyslots_size\":\"16744448\",\"flags\":[\"allow-discards\"]}", kConfig},
    {"\"json_size\":\"12288\"", "\"json_size\":\"61440\"", kConfig},
    {"\"json_size\":\"12288\"", "\"json_size\":12288", kConfig},
    {"\"keyslots_size\":\"16744448\"", "\"keyslots_size\":\"16740352\"", kConfig},
    {"\"keyslots_size\":\"16744448\"", "\"keyslots_size\":\"016744448\"", kConfig},
    // The data segment.
    {"\"encryption\":\"aes-xts-plain64\",\"sector_size\"",
     "\"encryption\":\"cipher_null-ecb\",\"sector_size\"", kSegment},
    {"\"sector_size\":4096", "\"sector_size\":512", kSegment},
    {"\"sector_size\":4096", "\"sector_size\":\"4096\"", kSegment},
    {"\"offset\":\"16777216\"", "\"offset\":\"33554432\"", kSegment},
    {"\"offset\":\"16777216\"", "\"offset\":16777216", kSegment},
    {"\"size\":\"dynamic\"", "\"size\":\"1048576\"", kSegment},
    {"\"iv_tweak\":\"0\"", "\"iv_tweak\":\"8\"", kSegment},
    {"\"type\":\"crypt\"", "\"type\":\"linear\"", kSegment},
    {"\"segments\":{\"0\":", "\"segments\":{\"1\":", kSegment},
    {"\"sector_size\":4096}",
     "\"sector_size\":4096,\"integrity\":{\"type\":\"hmac(sha256)\",\"journal_encryption\":"
     "\"none\",\"journal_integrity\":\"none\"}}",
     kSegment},
    {"\"sector_size\":4096}", "\"sector_size\":4096,\"flags\":[\"backup-previous\"]}", kSegment},
    {"\"sector_size\":4096}}", "\"sector_size\":4096},\"1\":{}}", kSegment},
    // The key slot.
    {"\"keyslots\":{\"0\":", "\"keyslots\":{\"00\":", kSlots},
    {"\"0\":{\"type\":\"luks2\"", "\"0\":{\"type\":\"luks2\",\"priority\":2", kSlot},
    {"\"0\":{\"type\":\"luks2\"", "\"0\":{\"type\":\"luks2\",\"priority\":0", kSlot},
    {"\"0\":{\"type\":\"luks2\"", "\"0\":{\"type\":\"luks2\",\"vermilion\":\"x\"", kSlot},
    {"\"0\":{\"type\":\"luks2\"", "\"0\":{\"type\":\"reencrypt\"", kSlot},
    {"\"luks2\",\"key_size\":64", "\"luks2\",\"key_size\":32", kSlot},
    {"\"luks2\",\"key_size\":64", "\"luks2\",\"key_size\":\"64\"", kSlot},
    {"\"stripes\":4000", "\"stripes\":4001", kSlot},
    {"\"stripes\":4000,\"hash\":\"sha256\"", "\"stripes\":4000,\"hash\":\"sha1\"", kSlot},
    {"\"type\":\"luks1\"", "\"type\":\"luks2\"", kSlot},
    {"\"type\":\"raw\"", "\"type\":\"datashift\"", kSlot},
    {"\"encryption\":\"aes-xts-plain64\",\"key_size\":64}",
     "\"encryption\":\"cipher_null-ecb\",\"key_size\":64}", kSlot},
    {"\"aes-xts-plain64\",\"key_size\":64}", "\"aes-xts-plain64\",\"key_size\":32}", kSlot},
    {"\"size\":\"258048\"", "\"size\":\"262144\"", kSlot},
    {"\"offset\":\"32768\"", "\"offset\":\"32769\"", kSlot},
    {"\"offset\":\"32768\"", "\"offset\":\"0\"", kSlot},
    {"\"offset\":\"32768\"", "\"offset\":\"16523264\"", kSlot},
    {"\"offset\":\"32768\"", "\"offset\":32768", kSlot},
    {"\"offset\":\"32768\"", "\"offset\":\"032768\"", kSlot},
    {"\"offset\":\"32768\"", "\"offset\":\"16519168\"", "accepted"},
    // Its key derivation and cost.
    {"\"type\":\"argon2id\"", "\"type\":\"argon2i\"", kWeaker},
    {kKdf0,
     "\"kdf\":{\"type\":\"pbkdf2\",\"hash\":\"sha256\",\"iterations\":1000000,\"salt\":\"" +
         luks_fixture::kSlotSalt0 + "\"}",
     kWeaker},
    {"\"type\":\"argon2id\"", "\"type\":\"scrypt\"", kSlot},
    {"\"memory\":1048576", "\"memory\":1048575", kWeaker},
    {"\"time\":4", "\"time\":3", kWeaker},
    {"\"time\":4", "\"time\":0", kWeaker},
    // Ceilings at twice Vermilion's cost: a received container must not keep udisks busy.
    {"\"memory\":1048576", "\"memory\":2097152", "accepted"},
    {"\"memory\":1048576", "\"memory\":2097153", kSlot},
    {"\"memory\":1048576", "\"memory\":\"1048576\"", kSlot},
    {"\"time\":4", "\"time\":8", "accepted"},
    {"\"time\":4", "\"time\":9", kSlot},
    {"\"cpus\":4", "\"cpus\":1", "accepted"},
    {"\"cpus\":4", "\"cpus\":2", "accepted"},
    {"\"cpus\":4", "\"cpus\":0", kSlot},
    {"\"cpus\":4", "\"cpus\":5", kSlot},
    {"\"cpus\":4,", "\"cpus\":4,\"vermilion\":1,", kSlot},
    {"\"cpus\":4,", "", kSlot},
    {"Rn0=", "Rn1=", kSlot},
    {"Rn0=", "R=", kSlot},
    // The digest.
    {"\"type\":\"pbkdf2\"", "\"type\":\"pbkdf3\"", kDigest},
    {"\"hash\":\"sha256\",\"iterations\"", "\"hash\":\"sha1\",\"iterations\"", kDigest},
    {"\"hash\":\"sha256\",\"iterations\"", "\"hash\":\"sha256\",\"x\":1,\"iterations\"", kDigest},
    {"\"iterations\":1000", "\"iterations\":999", kDigest},
    {"\"iterations\":1000", "\"iterations\":\"1000\"", kDigest},
    {"\"iterations\":1000", "\"iterations\":1001", kDigest},
    {"\"iterations\":1000", "\"iterations\":2147483647", kDigest},
    {"\"keyslots\":[\"0\"]", "\"keyslots\":[\"0\",\"0\"]", kDigest},
    {"\"keyslots\":[\"0\"]", "\"keyslots\":[0]", kDigest},
    {"\"keyslots\":[\"0\"]", "\"keyslots\":[]", kDigest},
    {"\"keyslots\":[\"0\"]", "\"keyslots\":[\"0\",\"1\"]", kDigest},
    {"\"segments\":[\"0\"]", "\"segments\":[\"0\",\"1\"]", kDigest},
    {"\"segments\":[\"0\"]", "\"segments\":[]", kDigest},
    {"5A=", "5B=", kDigest},
    {"\"digests\":{\"0\":", "\"digests\":{\"1\":", kDigest},
    {"}},\"config\"", "},\"1\":{}},\"config\"", kDigest},
};

class LuksJsonEdit : public ::testing::TestWithParam<Edit> {};

TEST_P(LuksJsonEdit, SaysWhatIsWrong) {
    const luks_fixture::Header header = honest({0});
    const std::string area =
        luks_fixture::replaced(luks_fixture::json_text(header), GetParam().from, GetParam().to);
    EXPECT_EQ(refusal_of(header, area, LuksSlots::Password), GetParam().reason)
        << GetParam().from << " -> " << GetParam().to;
}

INSTANTIATE_TEST_SUITE_P(Each, LuksJsonEdit, ::testing::ValuesIn(kEdits));

TEST(LuksJson, TheHonestTextsArePlain) {
    EXPECT_EQ(refusal_of(honest()), "accepted");
    EXPECT_EQ(refusal_of(honest({0}), LuksSlots::Password), "accepted");
    EXPECT_EQ(refusal_of(honest({1}), LuksSlots::RecoveryOnly), "accepted");
}

TEST(LuksJson, RefusesAnAreaThatIsNotOneNulEndedText) {
    const luks_fixture::Header header = honest();
    const std::string json = luks_fixture::json_text(header);
    const std::string no_nul = json + std::string(12288 - json.size(), '}');
    EXPECT_EQ(refusal_of(header, no_nul, LuksSlots::Both), kNotPlain);
    EXPECT_EQ(refusal_of(header, json + std::string("\0x", 2), LuksSlots::Both), kNotPlain);
    EXPECT_EQ(refusal_of(header, json + std::string(100, '\0') + "x", LuksSlots::Both), kNotPlain);
    EXPECT_EQ(refusal_of(header, json + "}", LuksSlots::Both), kNotPlain);
    // json-glib reads two values as one and keeps the last; cryptsetup reads the first.
    EXPECT_EQ(refusal_of(header, "{}" + json, LuksSlots::Both), kNotPlain);
    EXPECT_EQ(refusal_of(header, json + "{}", LuksSlots::Both), kNotPlain);
    EXPECT_EQ(refusal_of(header, "2" + json, LuksSlots::Both), kNotPlain);
    EXPECT_EQ(refusal_of(header, json.substr(0, json.size() - 1), LuksSlots::Both), kNotPlain);
    EXPECT_EQ(refusal_of(header, "", LuksSlots::Both), kNotPlain);
    EXPECT_EQ(refusal_of(header, "[]", LuksSlots::Both), kNotPlain);
    EXPECT_EQ(refusal_of(header, "\"keyslots\"", LuksSlots::Both), kNotPlain);
    EXPECT_EQ(refusal_of(header, "{}", LuksSlots::Both), kMetadata);
}

TEST(LuksJson, HoldsTheKeySlotsToTheOnesExpected) {
    EXPECT_EQ(refusal_of(honest({0, 1, 2})), kSlots);
    EXPECT_EQ(refusal_of(honest({0})), kSlots);
    EXPECT_EQ(refusal_of(honest({1})), kSlots);
    EXPECT_EQ(refusal_of(honest(), LuksSlots::Password), kSlots);
    EXPECT_EQ(refusal_of(honest({1}), LuksSlots::Password), kSlots);
    EXPECT_EQ(refusal_of(honest(), LuksSlots::RecoveryOnly), kSlots);
    EXPECT_EQ(refusal_of(honest({0}), LuksSlots::RecoveryOnly), kSlots);
}

TEST(LuksJson, ChecksEveryKeySlotsCost) {
    luks_fixture::Header header = honest();
    header.slots[1].memory = 524288;
    EXPECT_EQ(refusal_of(header), vermilion::luks_weaker_reason(1));
    header = honest();
    header.slots[1].time = 2;
    EXPECT_EQ(refusal_of(header), vermilion::luks_weaker_reason(1));
}

TEST(LuksJson, UsesTheFloorItIsGiven) {
    luks_fixture::Header header = honest();
    for (luks_fixture::Slot& slot : header.slots) {
        slot.memory = 32;
    }
    const std::string json = luks_fixture::json_text(header);
    EXPECT_EQ(refusal_of(header), kWeaker);
    EXPECT_EQ(refusal_of(header, json, LuksSlots::Both, LuksFloor{32, 4}), "accepted");
    EXPECT_EQ(refusal_of(header, json, LuksSlots::Both, LuksFloor{64, 4}), kWeaker);
    EXPECT_EQ(refusal_of(header, json, LuksSlots::Both, LuksFloor{32, 5}), kWeaker);
}

TEST(LuksJson, KeepsTheAreasApart) {
    luks_fixture::Header header = honest();
    header.slots[1].area_offset = 32768;
    EXPECT_EQ(refusal_of(header), kSlot);
    header.slots[1].area_offset = 32768 + 4096;
    EXPECT_EQ(refusal_of(header), kSlot);
    header.slots[1].area_offset = 290816;
    header.slots[0].area_offset = 290816 + 4096;
    EXPECT_EQ(refusal_of(header), kSlot);
    header.slots[0].area_offset = 290816 + 258048;
    EXPECT_EQ(refusal_of(header), "accepted");
    header.slots[0].area_offset = 290816 - 258048;
    EXPECT_EQ(refusal_of(header), "accepted");
}

TEST(LuksJson, AcceptsTheStatesAChangeAndAResetLeave) {
    // luksChangeKey writes slot 0 anew after slot 1, in a new area; a reset lists slot 1 first.
    luks_fixture::Header changed = honest({1, 0});
    changed.slots[1].area_offset = 548864;
    changed.digest_slots = {0, 1};
    EXPECT_EQ(refusal_of(changed), "accepted");
    luks_fixture::Header reset = honest({1, 0});
    EXPECT_EQ(refusal_of(reset), "accepted");
}

TEST(LuksJson, HoldsTheDigestToTheKeySlotsThereAre) {
    luks_fixture::Header header = honest();
    header.digest_slots = {0};
    EXPECT_EQ(refusal_of(header), kDigest);
    header.digest_slots = {1, 1};
    EXPECT_EQ(refusal_of(header), kDigest);
    header.digest_slots = {0, 1, 2};
    EXPECT_EQ(refusal_of(header), kDigest);
}

TEST(LuksJsonText, ParsesOnlyTheTextCryptsetupWrites) {
    std::string area = luks_fixture::json_text(honest());
    area.resize(vermilion::kLuksJsonBytes, '\0');
    const vermilion::LuksJson root = vermilion::parse_luks_json(area);
    ASSERT_NE(root, nullptr);
    ASSERT_TRUE(JSON_NODE_HOLDS_OBJECT(root.get()));
    EXPECT_EQ(json_object_get_size(json_node_get_object(root.get())), 5u);
    const auto parsed = [](std::string text) {
        text.resize(vermilion::kLuksJsonBytes, '\0');
        return vermilion::parse_luks_json(text) != nullptr;
    };
    EXPECT_TRUE(parsed("{\"a\":[\"0\",{\"b\":2147483647}]}"));
    EXPECT_FALSE(parsed("{\"a\":1,\"a\":1}"));
    EXPECT_FALSE(parsed("{\"a\":{\"b\":1},\"c\":{\"b\":1,\"b\":1}}"));
    EXPECT_FALSE(parsed("{\"a\":04}"));
    EXPECT_FALSE(parsed("{\"a\":[[[[]]]]}"));
    EXPECT_TRUE(parsed("{\"a\":[[[]]]}"));
    EXPECT_FALSE(parsed("{} "));
    for (const char* bad :
         {"{}{}", "2{}", "{\"a\":1 \"b\":2}", "{,}", "{\"a\"}", "{\"a\":[1,2}", "{\"a\":{\"b\":1]}",
          "{\"a\":}", "{\"a\":1,}", "{\"a\":[1,]}", "{\"a\":[,1]}", "{\"a\":1,,\"b\":2}", "{1:2}",
          "{\"a\":\"b}", "{\"a\":\"\"\"}", "{\"a\"::1}"}) {
        EXPECT_FALSE(parsed(bad)) << bad;
        EXPECT_FALSE(vermilion::is_plain_luks_json(bad)) << bad;
    }
    EXPECT_TRUE(parsed("{\"\":\"\",\"a\":[],\"b\":{},\"c\":0}"));
    // json-glib refuses these too, but it leaks what it read when it does, so it never sees them.
    for (const char* bad : {"[]", "\"a\"", "2", "{\"a\":1", "{\"a\":[1", "{\"a\":{}",
                            "{\"a\":\"b\"", "{\"a\":-1}", "{\"a\": 1}"}) {
        EXPECT_FALSE(vermilion::is_plain_luks_json(bad)) << bad;
    }
    EXPECT_TRUE(vermilion::is_plain_luks_json("{\"a\":[\"0\",{\"b\":{}}],\"c\":0}"));
    EXPECT_FALSE(parsed("[]"));
    EXPECT_FALSE(parsed(""));
    EXPECT_EQ(vermilion::parse_luks_json("{}"), nullptr);
}

TEST(LuksJson, ChecksTheAreaOnItsOwn) {
    const std::string json = luks_fixture::json_text(honest({0}));
    std::string area = json;
    area.resize(vermilion::kLuksJsonBytes, '\0');
    const auto slots = vermilion::check_luks_json(area, kLuksFloor, LuksSlots::Password);
    ASSERT_TRUE(slots) << slots.error().message;
    EXPECT_EQ(slots.value(), (std::vector<int>{0}));
    EXPECT_FALSE(vermilion::check_luks_json(json, kLuksFloor, LuksSlots::Password));
}

} // namespace
