// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the types --make-default takes over against this machine's shared-mime-info database.

#include <gtest/gtest.h>

#include <gio/gio.h>

#include <set>
#include <sstream>
#include <string>
#include <string_view>

#include "core/make_default.h"

namespace {

// What the database's files say: every type it knows by its own name ("types", one per line) and
// every alias ("aliases", an alias and its type on each line), over all its folders.
struct MimeDatabase {
    bool found = false;
    std::set<std::string> types;
    std::set<std::string> aliases;
};

// The first word of each line of `path`; nothing when the file cannot be read.
std::set<std::string> first_words(const std::string& path) {
    std::set<std::string> words;
    g_autofree char* contents = nullptr;
    if (!g_file_get_contents(path.c_str(), &contents, nullptr, nullptr)) {
        return words;
    }
    std::istringstream lines(contents);
    std::string word;
    std::string rest;
    while (lines >> word) {
        words.insert(word);
        std::getline(lines, rest);
    }
    return words;
}

MimeDatabase read_database() {
    MimeDatabase database;
    for (const char* const* dir = g_content_type_get_mime_dirs(); *dir != nullptr; ++dir) {
        const std::string folder = *dir;
        if (g_file_test((folder + "/types").c_str(), G_FILE_TEST_IS_REGULAR)) {
            database.found = true;
        }
        const std::set<std::string> types = first_words(folder + "/types");
        database.types.insert(types.begin(), types.end());
        const std::set<std::string> aliases = first_words(folder + "/aliases");
        database.aliases.insert(aliases.begin(), aliases.end());
    }
    return database;
}

} // namespace

TEST(DefaultTypesInTheMimeDatabase, EachIsKnownByItsOwnName) {
    const MimeDatabase database = read_database();
    if (!database.found) {
        GTEST_SKIP() << "no shared-mime-info database on this machine";
    }
    for (std::string_view type : vermilion::kDefaultTypes) {
        const std::string name(type);
        EXPECT_EQ(database.types.count(name), 1u) << name << " is not a type of the database";
        EXPECT_EQ(database.aliases.count(name), 0u) << name << " is an alias";
    }
}

TEST(DefaultTypesInTheMimeDatabase, EachButEmptyFilesIsAKindOfPlainText) {
    if (!read_database().found) {
        GTEST_SKIP() << "no shared-mime-info database on this machine";
    }
    for (std::string_view type : vermilion::kDefaultTypes) {
        const std::string name(type);
        if (name == "application/x-zerosize") {
            continue; // an empty file has no content, so it is no kind of text
        }
        EXPECT_TRUE(g_content_type_is_a(name.c_str(), "text/plain")) << name;
    }
}
