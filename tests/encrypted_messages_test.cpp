// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the texts about a file inside an open encrypted project (core/encrypted_messages.h).

#include <gtest/gtest.h>

#include <string>

#include "core/encrypted_messages.h"

namespace {

using vermilion::OpenQuestion;

void expect_texts(const OpenQuestion& question, const std::string& message,
                  const std::string& detail) {
    EXPECT_EQ(question.message, message);
    EXPECT_EQ(question.detail, detail);
}

TEST(EncryptedMessages, EachTextNamesTheFileAndOnlyTheDigitsOfItsProject) {
    EXPECT_EQ(vermilion::handed_over_message("a.txt"),
              "“a.txt” is in an encrypted project: Vermilion IDE opens it.");
    expect_texts(vermilion::hand_over_error("a.txt", vermilion::kNoIdeReason),
                 "Could not open “a.txt”",
                 "It is in an encrypted project, which only Vermilion IDE opens, and Vermilion "
                 "IDE is not installed.");
    expect_texts(
        vermilion::hand_over_error("a.txt", vermilion::ide_not_started_reason("Permission denied")),
        "Could not open “a.txt”",
        "It is in an encrypted project, which only Vermilion IDE opens, and Vermilion "
        "IDE could not be started: Permission denied.");
    EXPECT_EQ(vermilion::ide_refused_reason("No such name"),
              "Vermilion IDE did not take it: No such name");
    expect_texts(vermilion::encrypted_open_refusal("a.txt", {"/home/a/0f3a7c1e.pvp", "0f3a7c1e"}),
                 "Could not open “a.txt”",
                 "“a.txt” is in the encrypted project 0f3a7c1e. Open the project to "
                 "edit it.");
    // A project renamed while it is open is told by its digits.
    expect_texts(vermilion::encrypted_open_refusal("a.txt", {"/home/a/disk.img", "0f3a7c1e"}),
                 "Could not open “a.txt”",
                 "“a.txt” is in the encrypted project 0f3a7c1e. Open the project to "
                 "edit it.");
    // It could not be told whether the container is a project.
    for (const vermilion::EncryptedPlace& image :
         {vermilion::EncryptedPlace{"", "0f3a7c1e"}, vermilion::EncryptedPlace{}}) {
        expect_texts(vermilion::encrypted_open_refusal("a.txt", image), "Could not open “a.txt”",
                     "“a.txt” is in an encrypted disk image that was not opened by Vermilion.");
    }
    expect_texts(vermilion::encrypted_save_refusal("a.txt", "0f3a7c1e"), "Could not save “a.txt”",
                 "The name chosen is in the encrypted project 0f3a7c1e. Files in an encrypted "
                 "project are saved from Vermilion IDE, with the project open.");
    EXPECT_EQ(vermilion::encrypted_file_message("../a.txt", "0f3a7c1e"),
              "../a.txt is in the encrypted project 0f3a7c1e");
    EXPECT_EQ(vermilion::encrypted_copy_message("a.txt", "0f3a7c1e"),
              "“a.txt” is in the encrypted project 0f3a7c1e: its recovery copy is kept for "
              "Vermilion IDE.");
}

} // namespace
