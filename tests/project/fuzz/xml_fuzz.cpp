// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The libFuzzer target of the project files' XML (VERMILION_FUZZ): every input goes through
// xml_fuzz_one, and anything it finds stops the run.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "xml_fuzz_one.h"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string found = vermilion::xml_fuzz_one(data, size);
    if (!found.empty()) {
        std::fprintf(stderr, "xml_fuzz_one: %s\n", found.c_str());
        std::abort();
    }
    return 0;
}
