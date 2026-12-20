// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The JSON area of a LUKS2 header held to Vermilion's shape, once luks_json_text.cpp has read it:
// the top, the tokens, the config, the data segment, the key slots and their cost, the digest.

#include "project/luks_json.h"

#include <json-glib/json-glib.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "project/luks_json_text.h"

namespace vermilion {

namespace {

constexpr std::int64_t kMaxCpus = 4;
constexpr std::uint64_t kAreaAlignment = 4096;

const char* const kNotPlain = "a JSON area that is not plain JSON";
const char* const kNotOurMetadata = "metadata Vermilion does not make";
const char* const kNotOurSlots = "key slots other than Vermilion's";
const char* const kNotOurSlot = "a key slot Vermilion does not make";

Error not_ours(std::string_view what) {
    return Error{luks_not_ours_reason(what)};
}

bool holds_type(JsonNode* node, GType type) {
    return node != nullptr && JSON_NODE_HOLDS_VALUE(node) && json_node_get_value_type(node) == type;
}

JsonObject* object_member(JsonObject* object, const char* name) {
    JsonNode* node = object == nullptr ? nullptr : json_object_get_member(object, name);
    return node != nullptr && JSON_NODE_HOLDS_OBJECT(node) ? json_node_get_object(node) : nullptr;
}

JsonArray* array_member(JsonObject* object, const char* name) {
    JsonNode* node = object == nullptr ? nullptr : json_object_get_member(object, name);
    return node != nullptr && JSON_NODE_HOLDS_ARRAY(node) ? json_node_get_array(node) : nullptr;
}

const char* string_member(JsonObject* object, const char* name) {
    JsonNode* node = object == nullptr ? nullptr : json_object_get_member(object, name);
    return holds_type(node, G_TYPE_STRING) ? json_node_get_string(node) : nullptr;
}

std::optional<std::int64_t> number_member(JsonObject* object, const char* name) {
    JsonNode* node = object == nullptr ? nullptr : json_object_get_member(object, name);
    if (!holds_type(node, G_TYPE_INT64)) {
        return std::nullopt;
    }
    return json_node_get_int(node);
}

bool is_string(JsonObject* object, const char* name, const char* want) {
    const char* text = string_member(object, name);
    return text != nullptr && std::strcmp(text, want) == 0;
}

bool is_number(JsonObject* object, const char* name, std::int64_t want) {
    return number_member(object, name) == want;
}

// Whether `object` has the members `names` and no other.
bool has_exactly(JsonObject* object, std::initializer_list<const char*> names) {
    if (object == nullptr || json_object_get_size(object) != names.size()) {
        return false;
    }
    for (const char* name : names) {
        if (!json_object_has_member(object, name)) {
            return false;
        }
    }
    return true;
}

// The value of a number written as a string: decimal digits without a leading zero.
std::optional<std::uint64_t> decimal(const char* text) {
    const std::string_view digits = text == nullptr ? std::string_view() : text;
    if (digits.empty() || digits.size() > 18 || (digits.size() > 1 && digits[0] == '0')) {
        return std::nullopt;
    }
    std::uint64_t value = 0;
    for (const char c : digits) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        value = value * 10 + static_cast<std::uint64_t>(c - '0');
    }
    return value;
}

// Whether `text` is 32 bytes in base64 as cryptsetup writes them: 43 characters and "=", the
// last character's two unused bits zero.
bool is_base64_32(const char* text) {
    static constexpr std::string_view kAlphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const std::string_view value = text == nullptr ? std::string_view() : text;
    if (value.size() != 44 || value[43] != '=') {
        return false;
    }
    for (std::size_t i = 0; i < 43; ++i) {
        if (kAlphabet.find(value[i]) == std::string_view::npos) {
            return false;
        }
    }
    return kAlphabet.find(value[42]) % 4 == 0;
}

// Why the top, its tokens, its config and its segment are not Vermilion's; empty when they are.
std::string_view section_fault(JsonObject* top) {
    JsonObject* tokens = object_member(top, "tokens");
    if (!has_exactly(top, {"keyslots", "tokens", "segments", "digests", "config"}) ||
        tokens == nullptr || object_member(top, "keyslots") == nullptr) {
        return kNotOurMetadata;
    }
    if (json_object_get_size(tokens) != 0) {
        return "a token";
    }
    JsonObject* config = object_member(top, "config");
    if (config != nullptr && json_object_has_member(config, "requirements")) {
        return "a requirement, such as an unfinished reencryption";
    }
    if (!has_exactly(config, {"json_size", "keyslots_size"}) ||
        !is_string(config, "json_size", "12288") ||
        decimal(string_member(config, "keyslots_size")) != kLuksKeyslotsBytes) {
        return "a config Vermilion does not make";
    }
    JsonObject* segments = object_member(top, "segments");
    JsonObject* segment = has_exactly(segments, {"0"}) ? object_member(segments, "0") : nullptr;
    if (!has_exactly(segment,
                     {"type", "offset", "size", "iv_tweak", "encryption", "sector_size"}) ||
        !is_string(segment, "type", "crypt") || !is_string(segment, "size", "dynamic") ||
        decimal(string_member(segment, "offset")) != kLuksDataOffset ||
        !is_string(segment, "iv_tweak", "0") ||
        !is_string(segment, "encryption", "aes-xts-plain64") ||
        !is_number(segment, "sector_size", 4096)) {
        return "a data segment Vermilion does not make";
    }
    return {};
}

enum class SlotFault { None, Weaker, NotOurs };

// Whether the key slot `slot` is Vermilion's, at `floor` or above; its area's offset goes to
// `offset`.
SlotFault slot_fault(JsonObject* slot, const LuksFloor& floor, std::uint64_t& offset) {
    JsonObject* af = object_member(slot, "af");
    JsonObject* area = object_member(slot, "area");
    if (!has_exactly(slot, {"type", "key_size", "af", "area", "kdf"}) ||
        !is_string(slot, "type", "luks2") || !is_number(slot, "key_size", kLuksKeyBytes) ||
        !has_exactly(af, {"type", "stripes", "hash"}) || !is_string(af, "type", "luks1") ||
        !is_number(af, "stripes", kLuksStripes) || !is_string(af, "hash", "sha256") ||
        !has_exactly(area, {"type", "offset", "size", "encryption", "key_size"}) ||
        !is_string(area, "type", "raw") || !is_string(area, "encryption", "aes-xts-plain64") ||
        !is_number(area, "key_size", kLuksKeyBytes) ||
        decimal(string_member(area, "size")) != kLuksSlotAreaBytes) {
        return SlotFault::NotOurs;
    }
    const std::optional<std::uint64_t> start = decimal(string_member(area, "offset"));
    if (!start || *start % kAreaAlignment != 0 || *start < kLuksHeaderBytes ||
        *start > kLuksDataOffset - kLuksSlotAreaBytes) {
        return SlotFault::NotOurs;
    }
    offset = *start;
    JsonObject* kdf = object_member(slot, "kdf");
    if (is_string(kdf, "type", "pbkdf2") || is_string(kdf, "type", "argon2i")) {
        return SlotFault::Weaker;
    }
    const std::optional<std::int64_t> time = number_member(kdf, "time");
    const std::optional<std::int64_t> memory = number_member(kdf, "memory");
    const std::optional<std::int64_t> cpus = number_member(kdf, "cpus");
    if (!has_exactly(kdf, {"type", "time", "memory", "cpus", "salt"}) ||
        !is_string(kdf, "type", "argon2id") || !is_base64_32(string_member(kdf, "salt")) || !time ||
        !memory || !cpus || *cpus < 1 || *cpus > kMaxCpus || *memory > kLuksMaxMemoryKib ||
        *time > kLuksMaxTime) {
        return SlotFault::NotOurs;
    }
    if (*memory < floor.memory_kib || *time < floor.time) {
        return SlotFault::Weaker;
    }
    return SlotFault::None;
}

// Whether `array` holds exactly the strings `names`, each once, in any order.
bool holds_names(JsonArray* array, const std::vector<std::string>& names) {
    if (array == nullptr || json_array_get_length(array) != names.size()) {
        return false;
    }
    std::vector<bool> seen(names.size(), false);
    for (guint i = 0; i < json_array_get_length(array); ++i) {
        JsonNode* node = json_array_get_element(array, i);
        std::size_t k = 0;
        while (k < names.size() && !(holds_type(node, G_TYPE_STRING) && !seen[k] &&
                                     names[k] == json_node_get_string(node))) {
            ++k;
        }
        if (k == names.size()) {
            return false;
        }
        seen[k] = true;
    }
    return true;
}

// Whether the digests are Vermilion's one digest, of segment "0" and of the key slots `names`.
bool digest_is_ours(JsonObject* top, const std::vector<std::string>& names) {
    JsonObject* digests = object_member(top, "digests");
    JsonObject* digest = has_exactly(digests, {"0"}) ? object_member(digests, "0") : nullptr;
    const std::optional<std::int64_t> iterations = number_member(digest, "iterations");
    return has_exactly(digest,
                       {"type", "keyslots", "segments", "hash", "iterations", "salt", "digest"}) &&
           is_string(digest, "type", "pbkdf2") && is_string(digest, "hash", "sha256") &&
           iterations && *iterations == kLuksDigestIterations &&
           is_base64_32(string_member(digest, "salt")) &&
           is_base64_32(string_member(digest, "digest")) &&
           holds_names(array_member(digest, "segments"), {"0"}) &&
           holds_names(array_member(digest, "keyslots"), names);
}

// The key slots `expect` names and the digest, once the rest is known to be Vermilion's.
Result<std::vector<int>> check_slots(JsonObject* top, const LuksFloor& floor, LuksSlots expect) {
    std::vector<int> slots = {0, 1};
    if (expect != LuksSlots::Both) {
        slots = {expect == LuksSlots::Password ? 0 : 1};
    }
    std::vector<std::string> names;
    JsonObject* keyslots = object_member(top, "keyslots");
    for (const int slot : slots) {
        names.push_back(std::to_string(slot));
        if (!json_object_has_member(keyslots, names.back().c_str())) {
            return Result<std::vector<int>>::err(not_ours(kNotOurSlots));
        }
    }
    if (json_object_get_size(keyslots) != slots.size()) {
        return Result<std::vector<int>>::err(not_ours(kNotOurSlots));
    }
    std::vector<std::uint64_t> offsets(slots.size(), 0);
    for (std::size_t i = 0; i < slots.size(); ++i) {
        JsonObject* slot = object_member(keyslots, names[i].c_str());
        const SlotFault fault = slot_fault(slot, floor, offsets[i]);
        if (fault == SlotFault::Weaker) {
            return Result<std::vector<int>>::err(Error{luks_weaker_reason(slots[i])});
        }
        if (fault == SlotFault::NotOurs) {
            return Result<std::vector<int>>::err(not_ours(kNotOurSlot));
        }
    }
    const bool apart = offsets.size() < 2 || offsets[0] >= offsets[1] + kLuksSlotAreaBytes ||
                       offsets[1] >= offsets[0] + kLuksSlotAreaBytes;
    if (!apart) {
        return Result<std::vector<int>>::err(not_ours(kNotOurSlot));
    }
    if (!digest_is_ours(top, names)) {
        return Result<std::vector<int>>::err(not_ours("a digest Vermilion does not make"));
    }
    return Result<std::vector<int>>::ok(slots);
}

// Adds the 32 bytes that `text` (is_base64_32()) writes to `sum`.
void add_base64(GChecksum* sum, const char* text) {
    gsize size = 0;
    g_autofree guchar* bytes = g_base64_decode(text, &size);
    g_checksum_update(sum, bytes, static_cast<gssize>(size));
}

} // namespace

std::string luks_key_digest(std::string_view area) {
    const LuksJson root = parse_luks_json(area);
    JsonObject* digests =
        root ? object_member(json_node_get_object(root.get()), "digests") : nullptr;
    JsonObject* digest = object_member(digests, "0");
    const char* salt = string_member(digest, "salt");
    const char* value = string_member(digest, "digest");
    if (!is_base64_32(salt) || !is_base64_32(value)) {
        return {};
    }
    g_autoptr(GChecksum) sum = g_checksum_new(G_CHECKSUM_SHA256);
    add_base64(sum, salt);
    add_base64(sum, value);
    return g_checksum_get_string(sum);
}

Result<std::vector<int>> check_luks_json(std::string_view area, const LuksFloor& floor,
                                         LuksSlots expect) {
    const LuksJson root = parse_luks_json(area);
    if (root == nullptr) {
        return Result<std::vector<int>>::err(not_ours(kNotPlain));
    }
    JsonObject* top = json_node_get_object(root.get());
    const std::string_view fault = section_fault(top);
    if (!fault.empty()) {
        return Result<std::vector<int>>::err(not_ours(fault));
    }
    return check_slots(top, floor, expect);
}

} // namespace vermilion
