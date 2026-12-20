// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The JSON area of a LUKS2 header read as text: one pass by JSON's grammar that allows only what
// cryptsetup writes, then json-glib's parse, with every member counted so a name given twice is
// seen.

#include "project/luks_json_text.h"

#include <glib-object.h>
#include <json-glib/json-glib.h>

#include <cstddef>
#include <string_view>

namespace vermilion {

namespace {

constexpr int kMaxDepth = 4;
constexpr std::string_view kMaxNumber = "2147483647";

// One pass over the text, by JSON's grammar but only with what cryptsetup writes: strings of
// printable ASCII without escapes, whole numbers without sign or leading zero up to kMaxNumber,
// objects and arrays nested at most kMaxDepth deep, no white space and no literal. json-glib then
// sees only text that holds one object and that it reads without an error: it takes "{}{}" for one
// object, and on an error it leaks what it has read.
class PlainText {
public:
    explicit PlainText(std::string_view text) : text_(text) {}

    // Whether the whole text is one object.
    bool is_one_object() { return next_is('{') && value(1) && at_ == text_.size(); }

private:
    bool next_is(char c) const { return at_ < text_.size() && text_[at_] == c; }

    bool take(char c) {
        if (!next_is(c)) {
            return false;
        }
        ++at_;
        return true;
    }

    // A value at `depth`, the top object being at 1.
    bool value(int depth) {
        if (next_is('{') || next_is('[')) {
            return depth <= kMaxDepth && (next_is('{') ? object(depth) : array(depth));
        }
        return next_is('"') ? string() : number();
    }

    bool object(int depth) {
        take('{');
        if (take('}')) {
            return true;
        }
        do {
            if (!string() || !take(':') || !value(depth + 1)) {
                return false;
            }
        } while (take(','));
        return take('}');
    }

    bool array(int depth) {
        take('[');
        if (take(']')) {
            return true;
        }
        do {
            if (!value(depth + 1)) {
                return false;
            }
        } while (take(','));
        return take(']');
    }

    bool string() {
        if (!take('"')) {
            return false;
        }
        while (at_ < text_.size() && text_[at_] != '"') {
            const auto byte = static_cast<unsigned char>(text_[at_]);
            if (byte < 0x20 || byte > 0x7e || byte == '\\') {
                return false;
            }
            ++at_;
        }
        return take('"');
    }

    bool number() {
        const std::size_t start = at_;
        while (at_ < text_.size() && text_[at_] >= '0' && text_[at_] <= '9') {
            ++at_;
        }
        const std::string_view digits = text_.substr(start, at_ - start);
        const bool too_large = digits.size() > kMaxNumber.size() ||
                               (digits.size() == kMaxNumber.size() && digits > kMaxNumber);
        return !digits.empty() && !(digits.size() > 1 && digits[0] == '0') && !too_large;
    }

    std::string_view text_;
    std::size_t at_ = 0;
};

// Counts every member the parser reads, a name given twice in one object twice.
void count_member(JsonParser*, JsonObject*, const char*, gpointer count) {
    ++*static_cast<std::size_t*>(count);
}

// The members of the objects under `node` as json-glib keeps them: a name once per object.
std::size_t members_kept(JsonNode* node) {
    std::size_t count = 0;
    if (JSON_NODE_HOLDS_OBJECT(node)) {
        JsonObject* object = json_node_get_object(node);
        count = json_object_get_size(object);
        g_autoptr(GList) values = json_object_get_values(object);
        for (GList* value = values; value != nullptr; value = value->next) {
            count += members_kept(static_cast<JsonNode*>(value->data));
        }
    } else if (JSON_NODE_HOLDS_ARRAY(node)) {
        JsonArray* array = json_node_get_array(node);
        for (guint i = 0; i < json_array_get_length(array); ++i) {
            count += members_kept(json_array_get_element(array, i));
        }
    }
    return count;
}

} // namespace

bool is_plain_luks_json(std::string_view text) {
    return PlainText(text).is_one_object();
}

LuksJson parse_luks_json(std::string_view area) {
    const std::size_t end = area.find('\0');
    const bool padded = end != std::string_view::npos &&
                        area.find_first_not_of('\0', end) == std::string_view::npos;
    const std::string_view text = area.substr(0, end);
    if (area.size() != kLuksJsonBytes || !padded || !is_plain_luks_json(text)) {
        return nullptr;
    }
    g_autoptr(JsonParser) parser = json_parser_new();
    std::size_t members_read = 0;
    g_signal_connect(parser, "object-member", G_CALLBACK(count_member), &members_read);
    if (!json_parser_load_from_data(parser, text.data(), static_cast<gssize>(text.size()),
                                    nullptr)) {
        return nullptr;
    }
    LuksJson root(json_parser_steal_root(parser));
    if (root == nullptr || !JSON_NODE_HOLDS_OBJECT(root.get()) ||
        members_kept(root.get()) != members_read) {
        return nullptr;
    }
    return root;
}

} // namespace vermilion
