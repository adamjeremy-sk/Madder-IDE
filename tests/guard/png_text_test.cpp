// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of PNG's text chunks read within bounds: a thumbnail gdk-pixbuf wrote, tEXt and iTXt,
// compressed texts as Qt writes them and inflated within a limit, where reading stops, and hostile
// bytes that give none or only the chunks before them.

#include "apps/vermilion-guard/png_text.h"

#include <gtest/gtest.h>

#include <string>
#include <utility>
#include <vector>

#include "test_png.h"

namespace {

using guard_test::compressed_text_chunk;
using guard_test::international_chunk;
using guard_test::png_chunk;
using guard_test::png_image;
using guard_test::text_chunk;
using guard_test::zlib_of;
using vermilion::png_text;
using Texts = std::vector<std::pair<std::string, std::string>>;

const std::string kUri = "file:///run/media/u/0f3a7c1e/a.txt";
const std::string kSignature("\x89PNG\r\n\x1a\n", 8);

Texts texts_of(const std::string& bytes) {
    Texts texts;
    for (const vermilion::PngText& text : png_text(bytes)) {
        texts.emplace_back(text.keyword, text.text);
    }
    return texts;
}

// `count` chunks of an ancillary type no reader knows, each holding `size` bytes.
std::vector<std::string> fillers(int count, std::size_t size = 4) {
    return std::vector<std::string>(static_cast<std::size_t>(count),
                                    png_chunk("vrMf", std::string(size, 'x')));
}

TEST(PngText, AThumbnailGdkPixbufWroteGivesItsTexts) {
    EXPECT_EQ(texts_of(guard_test::kGdkPixbufThumbnail),
              (Texts{{"Thumb::URI", "file:///run/media/u/0f3a7c1e/a%20b.txt"},
                     {"Thumb::MTime", "1734650000"}}));
    // The tests' chunks are byte for byte what libpng writes.
    const std::string& real = guard_test::kGdkPixbufThumbnail;
    EXPECT_EQ(real.substr(real.size() - 12), png_chunk("IEND", ""));
    EXPECT_EQ(real.find(text_chunk("Thumb::URI", "file:///run/media/u/0f3a7c1e/a%20b.txt")), 48u);
}

TEST(PngText, ReadsTextAndInternationalTextThatIsNotCompressed) {
    const std::string image = png_image({
        text_chunk("Thumb::URI", kUri),
        png_chunk("tIME", std::string(7, '\0')),
        international_chunk("Title", "\xe6\x97\xa5\xe6\x9c\xac"),
        international_chunk("Comment", "x\x9c\x03\x00", true),
        png_chunk("zTXt", std::string("Packed\0\0x\x9c", 10)),
        text_chunk("Empty", ""),
    });
    EXPECT_EQ(texts_of(image),
              (Texts{{"Thumb::URI", kUri}, {"Title", "\xe6\x97\xa5\xe6\x9c\xac"}, {"Empty", ""}}));
}

TEST(PngText, HostileBytesGiveNoneOrTheChunksBeforeThem) {
    const std::string uri = text_chunk("Thumb::URI", kUri);
    const std::string mtime = text_chunk("Thumb::MTime", "1");
    const std::string full = png_image({uri, mtime});
    const std::string cut = full.substr(0, full.find(mtime) + 20);
    const std::string head = kSignature + png_chunk("IHDR", std::string(13, '\0'));
    const Texts found = {{"Thumb::URI", kUri}};
    const std::vector<std::pair<std::string, Texts>> cases = {
        {"", {}},
        {"not a PNG at all", {}},
        {kSignature, {}},
        {"\x89PNG\r\n\x1a\r" + full.substr(8), {}},
        {full.substr(1), {}},
        // Reading goes on past the image's data, and stops at its end.
        {head + png_chunk("IDAT", "x") + uri, found},
        {head + png_chunk("IEND", "") + uri, {}},
        // A chunk that runs past the bytes ends the reading; those before it stay.
        {cut, found},
        {head + uri + std::string("\xff\xff\xff\xfftEXt", 8) + mtime, found},
        {head + uri + std::string("\x7f\xff\xff\xf0", 4), found},
        {head + uri + "\0\0\0\x05tEXtab", found},
        // Malformed text chunks are passed over.
        {head + text_chunk("", kUri) + uri, found},
        {head + png_chunk("tEXt", "no keyword end") + uri, found},
        {head + text_chunk(std::string(80, 'k'), "x") + uri, found},
        {head + text_chunk(std::string(79, 'k'), "x"), {{std::string(79, 'k'), "x"}}},
        {head + png_chunk("iTXt", std::string("Title\0\0\0en", 10)) + uri, found},
        {head + png_chunk("iTXt", std::string("Title\0\0", 7)) + uri, found},
        {head + png_chunk("iTXt", std::string("Title\0", 6)) + uri, found},
        {head + png_chunk("iTXt", std::string("Title\0\0\0\0\0ok", 12)) + uri,
         {{"Title", "ok"}, {"Thumb::URI", kUri}}},
    };
    for (std::size_t i = 0; i < cases.size(); ++i) {
        EXPECT_EQ(texts_of(cases[i].first), cases[i].second) << "case " << i;
    }
}

TEST(PngText, ReadsCompressedTextAsQtWritesIt) {
    // Qt compresses every text of 40 characters or more: zTXt for Latin-1, else a compressed iTXt.
    const std::string long_uri = "file:///run/media/u/0f3a7c1e/src/thumbnailed%20file.png";
    const std::string unicode_uri = "file:///run/media/u/0f3a7c1e/\xe6\x97\xa5\xe6\x9c\xac.png";
    const std::string image = png_image({
        compressed_text_chunk("Thumb::URI", long_uri),
        international_chunk("Thumb::URI", zlib_of(unicode_uri), true),
        compressed_text_chunk("Empty", ""),
    });
    EXPECT_EQ(texts_of(image),
              (Texts{{"Thumb::URI", long_uri}, {"Thumb::URI", unicode_uri}, {"Empty", ""}}));
}

TEST(PngText, ACompressedTextIsReadWholeAndWithinItsLimit) {
    const std::string limit(vermilion::kPngInflatedLimit, 'u');
    const std::string stream = zlib_of(kUri);
    const std::string bomb = zlib_of(std::string(1024 * 1024, '\0')); // about 1 KiB
    const std::string after = text_chunk("After", "read");
    struct Row {
        std::string chunk;
        bool read;
    };
    const Row rows[] = {
        {compressed_text_chunk("Limit", limit), true},
        {compressed_text_chunk("Past", limit + "u"), false},
        {png_chunk("zTXt", std::string("Bomb\0\0", 6) + bomb), false},
        {png_chunk("zTXt", std::string("Cut\0\0", 5) + stream.substr(0, stream.size() - 1)), false},
        {png_chunk("zTXt", std::string("Method\0\1", 8) + stream), false},
        {png_chunk("zTXt", std::string("Garbage\0\0", 9) + "not a zlib stream"), false},
        {png_chunk("zTXt", std::string("Nothing\0", 8)), false},
        {international_chunk("Flag", stream, false).replace(8 + 5, 1, "\2"), false},
    };
    for (const Row& row : rows) {
        const Texts texts = texts_of(png_image({row.chunk, after}));
        ASSERT_FALSE(texts.empty());
        EXPECT_EQ(texts.size(), row.read ? 2u : 1u) << texts.front().first;
        EXPECT_EQ(texts.back(), (std::pair<std::string, std::string>{"After", "read"}));
    }
    EXPECT_EQ(texts_of(png_image({compressed_text_chunk("Limit", limit)})).at(0).second, limit);
}

TEST(PngText, ReadsTextsAfterTheImagesDataUntilIend) {
    const std::string head = kSignature + png_chunk("IHDR", std::string(13, '\0'));
    const std::string image = head + text_chunk("Before", "a") + png_chunk("IDAT", "data") +
                              png_chunk("IDAT", "more") + text_chunk("After", "b") +
                              png_chunk("IEND", "") + text_chunk("Past", "c");
    EXPECT_EQ(texts_of(image), (Texts{{"Before", "a"}, {"After", "b"}}));
    std::vector<std::string> many;
    for (std::size_t i = 0; i <= vermilion::kPngTexts; ++i) {
        many.push_back(text_chunk("T" + std::to_string(i), "t"));
    }
    EXPECT_EQ(texts_of(png_image(many)).size(), vermilion::kPngTexts);
}

TEST(PngText, AtMostItsChunksAreRead) {
    // IHDR is the first chunk, so the last read is the one after kPngChunks - 2 fillers.
    std::vector<std::string> chunks = fillers(vermilion::kPngChunks - 2);
    chunks.push_back(text_chunk("Last", "read"));
    chunks.push_back(text_chunk("Past", "not read"));
    EXPECT_EQ(texts_of(png_image(chunks)), (Texts{{"Last", "read"}}));
}

TEST(PngText, AtMostItsBytesAreLookedAt) {
    const std::string text = text_chunk("Thumb::URI", kUri);
    const std::string head = kSignature + png_chunk("IHDR", std::string(13, '\0'));
    // One filler chunk sized so that the text chunk ends on the last byte looked at.
    const std::size_t room = vermilion::kPngLookedAt - head.size() - text.size() - 12;
    const std::string fits = head + fillers(1, room)[0] + text;
    ASSERT_EQ(fits.size(), vermilion::kPngLookedAt);
    EXPECT_EQ(texts_of(fits), (Texts{{"Thumb::URI", kUri}}));
    EXPECT_TRUE(texts_of(head + fillers(1, room + 1)[0] + text).empty());
}

TEST(PngText, EveryCutAndEveryChangedByteIsRead) {
    const std::string image = guard_test::kGdkPixbufThumbnail;
    const std::size_t end_of_uri = image.find("Thumb::MTime") - 8;
    for (std::size_t size = 0; size <= image.size(); ++size) {
        EXPECT_EQ(png_text(image.substr(0, size)).size(),
                  size < end_of_uri ? 0u : (size < end_of_uri + 35 ? 1u : 2u))
            << size;
    }
    for (std::size_t at = 0; at < image.size(); ++at) {
        for (const unsigned char change : {0x01u, 0x80u, 0xffu}) {
            std::string changed = image;
            changed[at] = static_cast<char>(changed[at] ^ change);
            EXPECT_LE(png_text(changed).size(), 2u) << at;
        }
    }
}

} // namespace
