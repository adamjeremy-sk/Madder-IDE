// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The checks the LUKS2 header's fuzz target runs on each input: the header as it is, resealed, and
// with its first copy written over the second, under every expectation and at two floors.

#include "luks_fuzz_one.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "core/result.h"
#include "luks_fixture.h"
#include "project/container_name.h"
#include "project/luks_header.h"

namespace vermilion {

namespace {

// The cheap cost's floor the tests make containers with.
constexpr LuksFloor kCheapFloor{32, 4};

// Every WHAT of luks_not_ours_reason() the check gives.
const char* const kNotOurs[] = {"a header cut short",
                                "not LUKS2",
                                "no second header copy",
                                "a header layout Vermilion does not make",
                                "a checksum other than SHA-256",
                                "a damaged header copy",
                                "a LUKS label",
                                "a subsystem",
                                "a UUID Vermilion does not make",
                                "data in its padding",
                                "a JSON area that is not plain JSON",
                                "metadata Vermilion does not make",
                                "a token",
                                "a requirement, such as an unfinished reencryption",
                                "a config Vermilion does not make",
                                "a data segment Vermilion does not make",
                                "key slots other than Vermilion's",
                                "a key slot Vermilion does not make",
                                "a digest Vermilion does not make"};

bool is_weaker(const Result<LuksHeader>& checked) {
    return !checked && (checked.error().message == luks_weaker_reason(0) ||
                        checked.error().message == luks_weaker_reason(1));
}

bool is_reason(const std::string& message) {
    for (const char* what : kNotOurs) {
        if (message == luks_not_ours_reason(what)) {
            return true;
        }
    }
    return message == kLuksCopiesDifferReason;
}

// What does not hold of the result of one check under `expect`; empty when everything does.
std::string result_fault(const Result<LuksHeader>& checked, LuksSlots expect) {
    if (!checked) {
        return is_weaker(checked) || is_reason(checked.error().message)
                   ? std::string()
                   : "a refusal that is not one of the check's reasons";
    }
    const LuksHeader& header = checked.value();
    if (!is_container_uuid(header.uuid) || header.digits != container_digits(header.uuid)) {
        return "a header passed with a UUID that is not a container's";
    }
    const std::vector<int> expected = expect == LuksSlots::Both       ? std::vector<int>{0, 1}
                                      : expect == LuksSlots::Password ? std::vector<int>{0}
                                                                      : std::vector<int>{1};
    return header.slots == expected ? std::string() : "a header passed with other key slots";
}

bool same(const Result<LuksHeader>& a, const Result<LuksHeader>& b) {
    if (a.is_ok() != b.is_ok()) {
        return false;
    }
    return a ? a.value().uuid == b.value().uuid && a.value().slots == b.value().slots
             : a.error().message == b.error().message;
}

// One way of the input at both floors, under Both, then under the others when `every` is set.
std::string header_one(std::string_view bytes, bool every) {
    int passed = 0;
    for (const LuksSlots expect : {LuksSlots::Both, LuksSlots::Password, LuksSlots::RecoveryOnly}) {
        const Result<LuksHeader> ours = check_luks_header(bytes, kLuksFloor, expect);
        const Result<LuksHeader> cheap = check_luks_header(bytes, kCheapFloor, expect);
        for (const Result<LuksHeader>* checked : {&ours, &cheap}) {
            const std::string fault = result_fault(*checked, expect);
            if (!fault.empty()) {
                return fault;
            }
        }
        if (!is_weaker(ours) && !same(ours, cheap)) {
            return "the floor decided more than whether a key slot is weaker";
        }
        passed += cheap ? 1 : 0;
        if (!every) {
            break;
        }
    }
    return passed > 1 ? "a header passed under two expectations" : std::string();
}

// What does not hold of sound_luks_copies(`bytes`): two at most, and for a header that passes,
// both, each naming its UUID and volume key.
std::string copies_fault(std::string_view bytes) {
    const std::vector<LuksCopyNames> copies = sound_luks_copies(bytes);
    if (copies.size() > 2) {
        return "more than two sound copies";
    }
    const Result<LuksHeader> checked = check_luks_header(bytes, kCheapFloor, LuksSlots::Both);
    if (!checked) {
        return {};
    }
    for (const LuksCopyNames& copy : copies) {
        if (copy.uuid != checked.value().uuid || copy.key_digest != checked.value().key_digest) {
            return "a sound copy of a header that passes names another container";
        }
    }
    return copies.size() == 2 ? std::string() : "a header that passes without two sound copies";
}

// `bytes` (at least kLuksHeaderBytes) with the first copy written over the second, but for the
// second's magic, salt and offset, then both checksums made anew.
std::string mirrored(std::string bytes) {
    std::string second = bytes.substr(0, kLuksCopyBytes);
    const std::size_t own[][2] = {
        {0, 6}, {luks_fixture::kSaltAt, 64}, {luks_fixture::kHeaderOffsetAt, 8}};
    for (const auto& [at, size] : own) {
        second.replace(at, size, bytes, kLuksCopyBytes + at, size);
    }
    bytes.replace(kLuksCopyBytes, kLuksCopyBytes, second);
    return luks_fixture::resealed(bytes);
}

} // namespace

std::string luks_fuzz_one(const std::uint8_t* data, std::size_t size) {
    const std::string raw(reinterpret_cast<const char*>(data), size);
    std::string problem = header_one(raw, false);
    if (problem.empty()) {
        problem = copies_fault(raw);
    }
    if (problem.empty() && raw.size() >= kLuksHeaderBytes) {
        problem = header_one(luks_fixture::resealed(raw), false);
    }
    if (problem.empty() && raw.size() >= kLuksHeaderBytes) {
        problem = copies_fault(luks_fixture::resealed(raw));
    }
    // The third way is the one that reaches the key slots, where the expectations differ.
    if (problem.empty() && raw.size() >= kLuksHeaderBytes) {
        problem = header_one(mirrored(raw), true);
    }
    return problem;
}

} // namespace vermilion
