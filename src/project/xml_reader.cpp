// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The XML reader: expat's events built into a document tree, within the limits.

#include "project/xml_reader.h"

#include <expat.h>
#include <glib.h>

#include <climits>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/regular_file.h"
#include "project/xml_messages.h"

namespace madder {

namespace {

struct ParserFree {
    void operator()(XML_Parser parser) const { XML_ParserFree(parser); }
};

struct Builder {
    XML_Parser parser = nullptr;
    const XmlLimits* limits = nullptr;
    std::vector<XmlNode> open;
    XmlDocument doc;
    bool root_ended = false;
    std::size_t node_count = 0;
    bool refused = false;
    std::string reason;
    int line = 0;
    int column = 0;
};

void refuse(Builder& b, std::string reason) {
    if (b.refused) {
        return;
    }
    b.refused = true;
    b.reason = std::move(reason);
    b.line = static_cast<int>(XML_GetCurrentLineNumber(b.parser));
    b.column = static_cast<int>(XML_GetCurrentColumnNumber(b.parser)) + 1;
    XML_StopParser(b.parser, XML_FALSE);
}

bool add_node(Builder& b) {
    ++b.node_count;
    if (b.node_count > b.limits->max_nodes) {
        refuse(b, xml_too_many_nodes_reason(b.limits->max_nodes));
        return false;
    }
    return true;
}

// Gives `node` the place where expat is now, counted from 1.
void set_place(XmlNode& node, XML_Parser parser) {
    node.line = static_cast<int>(XML_GetCurrentLineNumber(parser));
    node.column = static_cast<int>(XML_GetCurrentColumnNumber(parser)) + 1;
}

void drop_layout(XmlNode& node) {
    for (const auto& child : node.children) {
        if (child.kind == XmlKind::Text && !xml_is_space(child.text)) {
            return;
        }
    }
    bool has_text = false, has_non_text = false;
    for (const auto& child : node.children) {
        if (child.kind == XmlKind::Text) {
            has_text = true;
        } else {
            has_non_text = true;
        }
    }
    if (!has_text || !has_non_text) {
        return;
    }
    std::vector<XmlNode> kept;
    for (auto& child : node.children) {
        if (child.kind != XmlKind::Text) {
            kept.push_back(std::move(child));
        }
    }
    node.children = std::move(kept);
}

void place_node(Builder& b, XmlNode node) {
    if (!b.open.empty()) {
        b.open.back().children.push_back(std::move(node));
    } else if (b.root_ended) {
        b.doc.after.push_back(std::move(node));
    } else {
        b.doc.before.push_back(std::move(node));
    }
}

void on_start_element(void* user_data, const XML_Char* name, const XML_Char** attributes) {
    Builder& b = *static_cast<Builder*>(user_data);
    if (b.refused) {
        return;
    }
    if (b.open.size() >= static_cast<std::size_t>(b.limits->max_depth)) {
        refuse(b, xml_too_deep_reason(b.limits->max_depth));
        return;
    }
    if (!add_node(b)) {
        return;
    }
    XmlNode node;
    node.kind = XmlKind::Element;
    node.name = name;
    set_place(node, b.parser);
    for (const XML_Char** p = attributes; *p != nullptr; p += 2) {
        if (!add_node(b)) {
            return;
        }
        node.attributes.push_back(XmlAttribute{p[0], p[1]});
    }
    b.open.push_back(std::move(node));
}

void on_end_element(void* user_data, const XML_Char*) {
    Builder& b = *static_cast<Builder*>(user_data);
    if (b.refused) {
        return;
    }
    XmlNode node = std::move(b.open.back());
    b.open.pop_back();
    drop_layout(node);
    if (b.open.empty()) {
        b.doc.root = std::move(node);
        b.root_ended = true;
    } else {
        b.open.back().children.push_back(std::move(node));
    }
}

void on_chars(void* user_data, const XML_Char* text, int length) {
    Builder& b = *static_cast<Builder*>(user_data);
    if (b.refused) {
        return;
    }
    if (b.open.empty()) {
        return;
    }
    XmlNode& parent = b.open.back();
    if (!parent.children.empty() && parent.children.back().kind == XmlKind::Text) {
        parent.children.back().text.append(text, static_cast<std::size_t>(length));
        return;
    }
    if (!add_node(b)) {
        return;
    }
    XmlNode node;
    node.kind = XmlKind::Text;
    node.text.assign(text, static_cast<std::size_t>(length));
    set_place(node, b.parser);
    parent.children.push_back(std::move(node));
}

void on_comment(void* user_data, const XML_Char* text) {
    Builder& b = *static_cast<Builder*>(user_data);
    if (b.refused) {
        return;
    }
    if (!add_node(b)) {
        return;
    }
    XmlNode node;
    node.kind = XmlKind::Comment;
    node.text = text;
    set_place(node, b.parser);
    place_node(b, std::move(node));
}

void on_pi(void* user_data, const XML_Char* target, const XML_Char* data) {
    Builder& b = *static_cast<Builder*>(user_data);
    if (b.refused) {
        return;
    }
    if (!add_node(b)) {
        return;
    }
    XmlNode node;
    node.kind = XmlKind::Instruction;
    node.name = target;
    node.text = (data != nullptr) ? data : "";
    set_place(node, b.parser);
    place_node(b, std::move(node));
}

void on_xml_decl(void* user_data, const XML_Char*, const XML_Char* encoding, int) {
    Builder& b = *static_cast<Builder*>(user_data);
    if (b.refused) {
        return;
    }
    if (encoding != nullptr && g_ascii_strcasecmp(encoding, "UTF-8") != 0 &&
        g_ascii_strcasecmp(encoding, "US-ASCII") != 0) {
        refuse(b, kXmlEncodingReason);
    }
}

void on_doctype(void* user_data, const XML_Char*, const XML_Char*, const XML_Char*, int) {
    Builder& b = *static_cast<Builder*>(user_data);
    if (b.refused) {
        return;
    }
    refuse(b, kXmlDoctypeReason);
}

} // namespace

Result<XmlDocument> read_xml(std::string_view bytes, const std::string& path,
                             const XmlLimits& limits) {
    if (bytes.size() > limits.max_bytes || bytes.size() > static_cast<std::size_t>(INT_MAX)) {
        return Result<XmlDocument>::err(
            {xml_read_message(path, xml_too_large_reason(limits.max_bytes))});
    }
    if (bytes.size() >= 2) {
        const unsigned char b0 = static_cast<unsigned char>(bytes[0]);
        const unsigned char b1 = static_cast<unsigned char>(bytes[1]);
        if ((b0 == 0xfe && b1 == 0xff) || (b0 == 0xff && b1 == 0xfe)) {
            return Result<XmlDocument>::err({xml_read_message(path, kXmlEncodingReason)});
        }
    }
    std::string_view data = bytes;
    if (data.size() >= 3 && static_cast<unsigned char>(data[0]) == 0xef &&
        static_cast<unsigned char>(data[1]) == 0xbb &&
        static_cast<unsigned char>(data[2]) == 0xbf) {
        data.remove_prefix(3);
    }
    std::unique_ptr<XML_ParserStruct, ParserFree> parser(XML_ParserCreate("UTF-8"));
    if (parser == nullptr) {
        return Result<XmlDocument>::err(
            {xml_read_message(path, XML_ErrorString(XML_ERROR_NO_MEMORY))});
    }
    Builder builder;
    builder.parser = parser.get();
    builder.limits = &limits;
    XML_SetUserData(parser.get(), &builder);
    XML_SetStartElementHandler(parser.get(), on_start_element);
    XML_SetEndElementHandler(parser.get(), on_end_element);
    XML_SetCharacterDataHandler(parser.get(), on_chars);
    XML_SetCommentHandler(parser.get(), on_comment);
    XML_SetProcessingInstructionHandler(parser.get(), on_pi);
    XML_SetXmlDeclHandler(parser.get(), on_xml_decl);
    XML_SetStartDoctypeDeclHandler(parser.get(), on_doctype);
    const XML_Status status =
        XML_Parse(parser.get(), data.data(), static_cast<int>(data.size()), XML_TRUE);
    if (builder.refused) {
        return Result<XmlDocument>::err(
            {xml_read_message(path, builder.line, builder.column, builder.reason)});
    }
    if (status == XML_STATUS_ERROR) {
        return Result<XmlDocument>::err(
            {xml_read_message(path, static_cast<int>(XML_GetCurrentLineNumber(parser.get())),
                              static_cast<int>(XML_GetCurrentColumnNumber(parser.get())) + 1,
                              XML_ErrorString(XML_GetErrorCode(parser.get())))});
    }
    return Result<XmlDocument>::ok(std::move(builder.doc));
}

Result<XmlDocument> read_xml_file(const std::string& path, const XmlLimits& limits) {
    vermilion::RegularFile file;
    const Status opened = file.open(path);
    if (!opened.is_ok()) {
        return Result<XmlDocument>::err(opened.error());
    }
    if (file.size() > limits.max_bytes) {
        return Result<XmlDocument>::err(
            {xml_read_message(path, xml_too_large_reason(limits.max_bytes))});
    }
    std::string text(static_cast<std::size_t>(file.size()), '\0');
    std::size_t total = 0;
    while (total < text.size()) {
        const Result<std::size_t> got = file.read(text.data() + total, text.size() - total);
        if (!got.is_ok()) {
            return Result<XmlDocument>::err(got.error());
        }
        const std::size_t n = got.value();
        if (n == 0) {
            break;
        }
        total += n;
    }
    text.resize(total);
    return read_xml(text, path, limits);
}

} // namespace madder
