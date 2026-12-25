// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the file hash as SipHash-2-4: its authors' reference values, the key and the default.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>

#include "core/file_hash.h"
#include "core/hash_key.h"

namespace {

using vermilion::hash_bytes;
using vermilion::HashKey;
using vermilion::process_hash_key;
using vermilion::StreamHasher;

// The key of the reference values: the bytes 00 to 0F, read as two words with the first byte
// lowest.
constexpr HashKey kReferenceKey{0x0706050403020100ULL, 0x0F0E0D0C0B0A0908ULL};

// SipHash-2-4's 64 reference values: vectors_sip64 in vectors.h of the reference code
// (github.com/veorq/SipHash, CC0), each read as one word with the first byte lowest. Value n is
// the hash under kReferenceKey of the n bytes 00, 01, ..., n - 1.
constexpr std::uint64_t kReference[64] = {
    0x726FDB47DD0E0E31ULL, 0x74F839C593DC67FDULL, 0x0D6C8009D9A94F5AULL, 0x85676696D7FB7E2DULL,
    0xCF2794E0277187B7ULL, 0x18765564CD99A68DULL, 0xCBC9466E58FEE3CEULL, 0xAB0200F58B01D137ULL,
    0x93F5F5799A932462ULL, 0x9E0082DF0BA9E4B0ULL, 0x7A5DBBC594DDB9F3ULL, 0xF4B32F46226BADA7ULL,
    0x751E8FBC860EE5FBULL, 0x14EA5627C0843D90ULL, 0xF723CA908E7AF2EEULL, 0xA129CA6149BE45E5ULL,
    0x3F2ACC7F57C29BDBULL, 0x699AE9F52CBE4794ULL, 0x4BC1B3F0968DD39CULL, 0xBB6DC91DA77961BDULL,
    0xBED65CF21AA2EE98ULL, 0xD0F2CBB02E3B67C7ULL, 0x93536795E3A33E88ULL, 0xA80C038CCD5CCEC8ULL,
    0xB8AD50C6F649AF94ULL, 0xBCE192DE8A85B8EAULL, 0x17D835B85BBB15F3ULL, 0x2F2E6163076BCFADULL,
    0xDE4DAAACA71DC9A5ULL, 0xA6A2506687956571ULL, 0xAD87A3535C49EF28ULL, 0x32D892FAD841C342ULL,
    0x7127512F72F27CCEULL, 0xA7F32346F95978E3ULL, 0x12E0B01ABB051238ULL, 0x15E034D40FA197AEULL,
    0x314DFFBE0815A3B4ULL, 0x027990F029623981ULL, 0xCADCD4E59EF40C4DULL, 0x9ABFD8766A33735CULL,
    0x0E3EA96B5304A7D0ULL, 0xAD0C42D6FC585992ULL, 0x187306C89BC215A9ULL, 0xD4A60ABCF3792B95ULL,
    0xF935451DE4F21DF2ULL, 0xA9538F0419755787ULL, 0xDB9ACDDFF56CA510ULL, 0xD06C98CD5C0975EBULL,
    0xE612A3CB9ECBA951ULL, 0xC766E62CFCADAF96ULL, 0xEE64435A9752FE72ULL, 0xA192D576B245165AULL,
    0x0A8787BF8ECB74B2ULL, 0x81B3E73D20B49B6FULL, 0x7FA8220BA3B2ECEAULL, 0x245731C13CA42499ULL,
    0xB78DBFAF3A8D83BDULL, 0xEA1AD565322A1A0BULL, 0x60E61C23A3795013ULL, 0x6606D7E446282B93ULL,
    0x6CA4ECB15C5F91E1ULL, 0x9F626DA15C9625F3ULL, 0xE51B38608EF25F57ULL, 0x958A324CEB064572ULL,
};

// The bytes 00, 01, 02, ... (counting on from 00 after FF), `length` of them.
std::string counting_bytes(std::size_t length) {
    std::string bytes;
    for (std::size_t i = 0; i < length; ++i) {
        bytes.push_back(static_cast<char>(i % 256));
    }
    return bytes;
}

std::uint64_t keyed_hash(const HashKey& key, const std::string& bytes) {
    StreamHasher hasher(key);
    hasher.update(bytes.data(), bytes.size());
    return hasher.digest();
}

TEST(SipHash, TheSixtyFourReferenceValues) {
    for (std::size_t length = 0; length < 64; ++length) {
        EXPECT_EQ(keyed_hash(kReferenceKey, counting_bytes(length)), kReference[length])
            << "length " << length;
    }
}

TEST(SipHash, TheReferenceValuesOneByteAtATime) {
    const std::string bytes = counting_bytes(63);
    StreamHasher hasher(kReferenceKey);
    EXPECT_EQ(hasher.digest(), kReference[0]);
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        hasher.update(&bytes[i], 1);
        ASSERT_EQ(hasher.digest(), kReference[i + 1]) << "after byte " << i;
    }
}

TEST(SipHash, TheReferenceValuesInTwoBlocks) {
    for (std::size_t length = 0; length < 64; ++length) {
        const std::string bytes = counting_bytes(length);
        for (std::size_t cut = 0; cut <= length; ++cut) {
            StreamHasher hasher(kReferenceKey);
            hasher.update(bytes.data(), cut);
            hasher.update(bytes.data() + cut, length - cut);
            ASSERT_EQ(hasher.digest(), kReference[length])
                << "length " << length << ", cut " << cut;
        }
    }
}

// Longer inputs, where only the length's lowest byte goes into the last word. The values are
// OpenSSL 3.0's SipHash (openssl mac -macopt hexkey:000102030405060708090a0b0c0d0e0f -macopt
// size:8 SIPHASH), which gives the 64 reference values too.
TEST(SipHash, LongerInputsMatchOpenSsl) {
    struct Known {
        std::size_t length;
        std::uint64_t hash;
    };
    const Known known[] = {
        {64, 0xACD2C40B8502CAD8ULL},   {127, 0x9E7DB1BA81DC7E3AULL}, {128, 0xDEB79E256C8736AEULL},
        {255, 0xA9C169FEC74DB21AULL},  {256, 0x999D0526D2A7BFD7ULL}, {257, 0x8A817B8D55B29748ULL},
        {1000, 0xDB9B3ED69E31C9A6ULL},
    };
    for (const Known& k : known) {
        EXPECT_EQ(keyed_hash(kReferenceKey, counting_bytes(k.length)), k.hash)
            << "length " << k.length;
    }
}

TEST(SipHash, EveryBitOfTheKeyChangesTheHash) {
    const std::string bytes = counting_bytes(15);
    std::set<std::uint64_t> seen;
    for (int bit = 0; bit < 128; ++bit) {
        HashKey key = kReferenceKey;
        if (bit < 64) {
            key.k0 ^= std::uint64_t{1} << bit;
        } else {
            key.k1 ^= std::uint64_t{1} << (bit - 64);
        }
        seen.insert(keyed_hash(key, bytes));
    }
    EXPECT_EQ(seen.size(), 128u);
    EXPECT_EQ(seen.count(kReference[15]), 0u);
}

TEST(SipHash, TheDefaultKeyIsTheProcessKey) {
    const std::string bytes = counting_bytes(100);
    StreamHasher by_default;
    by_default.update(bytes.data(), bytes.size());
    const std::uint64_t expected = keyed_hash(process_hash_key().key, bytes);
    EXPECT_EQ(by_default.digest(), expected);
    EXPECT_EQ(hash_bytes(bytes.data(), bytes.size()), expected);
}

} // namespace
