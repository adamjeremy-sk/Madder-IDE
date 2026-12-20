// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of cryptsetup's command lines: each argument exactly, at Vermilion's cost and at a cheap
// one, and the cost's own values.

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "project/luks_commands.h"
#include "project/luks_header.h"

namespace {

using vermilion::ContainerCost;
using Arguments = std::vector<std::string>;

TEST(LuksCommands, TheCostIsVermilionsOwnAndMeetsTheFloor) {
    EXPECT_EQ(vermilion::kContainerCost.memory_kib, 1048576);
    EXPECT_EQ(vermilion::kContainerCost.time, 4);
    EXPECT_EQ(vermilion::kContainerCost.parallel, 4);
    EXPECT_EQ(vermilion::kContainerCost.memory_kib, vermilion::kLuksFloor.memory_kib);
    EXPECT_EQ(vermilion::kContainerCost.time, vermilion::kLuksFloor.time);
    EXPECT_EQ(vermilion::kPasswordSlot, 0);
    EXPECT_EQ(vermilion::kRecoverySlot, 1);
}

TEST(LuksCommands, TheKillTakesItsProofFromAPipe) {
    EXPECT_EQ(
        vermilion::luks_kill_password_arguments(),
        (Arguments{"luksKillSlot", "--batch-mode", "--key-file=/dev/fd/4", "/dev/fd/3", "0"}));
}

// A cost and its values as they stand on the command line.
struct CostCase {
    ContainerCost cost;
    std::string memory;
    std::string time;
    std::string parallel;
};

class LuksCommandsAtCost : public ::testing::TestWithParam<CostCase> {
protected:
    // The arguments every command that writes a key slot begins with.
    Arguments writing(const std::string& action) const {
        const CostCase& c = GetParam();
        return {action,
                "--batch-mode",
                "--pbkdf",
                "argon2id",
                "--pbkdf-memory",
                c.memory,
                "--pbkdf-force-iterations",
                c.time,
                "--pbkdf-parallel",
                c.parallel};
    }

    static Arguments with(Arguments arguments, const Arguments& more) {
        arguments.insert(arguments.end(), more.begin(), more.end());
        return arguments;
    }
};

TEST_P(LuksCommandsAtCost, Format) {
    const std::string uuid = "0f3a7c1e-5b2d-4e8f-9a6c-1d2e3f405162";
    EXPECT_EQ(vermilion::luks_format_arguments(uuid, GetParam().cost),
              with(writing("luksFormat"),
                   {"--type", "luks2", "--cipher", "aes-xts-plain64", "--key-size", "512", "--hash",
                    "sha256", "--sector-size", "4096", "--luks2-metadata-size", "16k",
                    "--luks2-keyslots-size", "16352k", "--uuid", uuid, "--key-file=/dev/fd/4",
                    "/dev/fd/3"}));
}

TEST_P(LuksCommandsAtCost, AddKey) {
    for (const int slot : {0, 1}) {
        EXPECT_EQ(vermilion::luks_add_key_arguments(slot, GetParam().cost),
                  with(writing("luksAddKey"), {"--new-key-slot", std::to_string(slot),
                                               "--key-file=/dev/fd/4", "/dev/fd/3", "/dev/fd/5"}));
    }
}

TEST_P(LuksCommandsAtCost, ChangePassword) {
    EXPECT_EQ(vermilion::luks_change_password_arguments(GetParam().cost),
              with(writing("luksChangeKey"),
                   {"--key-slot", "0", "--key-file=/dev/fd/4", "/dev/fd/3", "/dev/fd/5"}));
}

INSTANTIATE_TEST_SUITE_P(Costs, LuksCommandsAtCost,
                         ::testing::Values(CostCase{vermilion::kContainerCost, "1048576", "4", "4"},
                                           CostCase{{32, 5, 2}, "32", "5", "2"}));

} // namespace
