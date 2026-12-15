// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// user.vpf: its list, its tabs and folders, and a text that always reads back.

#include "project/user_file.h"

#include <glib.h>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/result.h"
#include "project/project_format.h"
#include "project/project_token.h"
#include "project/user_seal.h"
#include "project/xml_allowlist.h"
#include "project/xml_messages.h"
#include "project/xml_tree.h"
#include "project/xml_writer.h"

namespace vermilion {

namespace {

// The list of format 1: everything user.vpf may hold. A rule that does not say so is not required
// and may be missing, as XmlAttributeRule and XmlElementRule begin.
XmlElementRule user_rule() {
    XmlElementRule user;
    user.name = "user";
    user.min_count = 1;
    user.max_count = 1;
    user.value = XmlValue::None;
    XmlAttributeRule format;
    format.name = "format";
    format.required = true;
    format.value = XmlValue::Text;
    format.max_length = 4;
    user.attributes.push_back(format);
    XmlAttributeRule seal;
    seal.name = "seal";
    seal.value = XmlValue::Text;
    seal.max_length = kSealDigits;
    user.attributes.push_back(seal);
    XmlElementRule tab;
    tab.name = "tab";
    tab.max_count = kUserTabs;
    tab.value = XmlValue::RelativePath;
    tab.max_length = kUserPathLength;
    XmlAttributeRule active;
    active.name = "active";
    active.value = XmlValue::Text;
    active.max_length = 3;
    tab.attributes.push_back(active);
    XmlElementRule tabs;
    tabs.name = "tabs";
    tabs.max_count = 1;
    tabs.value = XmlValue::None;
    tabs.children.push_back(tab);
    user.children.push_back(tabs);
    XmlElementRule folder;
    folder.name = "folder";
    folder.max_count = kUserFolders;
    folder.value = XmlValue::RelativePath;
    folder.max_length = kUserPathLength;
    XmlElementRule folders;
    folders.name = "folders";
    folders.max_count = 1;
    folders.value = XmlValue::None;
    folders.children.push_back(folder);
    user.children.push_back(folders);
    return user;
}

// The path `path` as the writer holds it: its own bytes, with `&` as 5 and `<` and `>` as 4.
std::size_t path_bytes(std::string_view path) {
    std::size_t bytes = 0;
    for (const char c : path) {
        if (c == '&') {
            bytes += 5;
        } else if (c == '<' || c == '>') {
            bytes += 4;
        } else {
            bytes += 1;
        }
    }
    return bytes;
}

// Adds the paths of `paths` as `<item>` children of `parent`, skipping what cannot be held,
// stopping at `limit`, and taking `*room` down by each path's room, 48 bytes and its own; the
// first that does not fit ends the list and leaves none for the next. When `active` names a place
// in `paths`, that tab alone gets the attribute active="yes".
void add_paths(XmlNode& parent, const char* item, const std::vector<std::string>& paths,
               std::size_t limit, std::size_t* room, std::optional<std::size_t> active) {
    for (std::size_t i = 0; i < paths.size() && i < limit; ++i) {
        const std::string& path = paths[i];
        if (!is_user_path(path)) {
            continue;
        }
        const std::size_t need = 48 + path_bytes(path);
        if (*room < need) {
            *room = 0;
            break;
        }
        *room -= need;
        XmlNode child = xml_element(item);
        if (active.has_value() && *active == i) {
            XmlAttribute attribute;
            attribute.name = "active";
            attribute.value = "yes";
            child.attributes.push_back(attribute);
        }
        child.children.push_back(xml_text(path));
        parent.children.push_back(std::move(child));
    }
}

} // namespace

bool operator==(const UserFile& a, const UserFile& b) {
    return a.token == b.token && a.tabs == b.tabs && a.active == b.active && a.folders == b.folders;
}

bool operator!=(const UserFile& a, const UserFile& b) {
    return !(a == b);
}

Result<UserFile> parse_user_file(std::string_view bytes, const std::string& path) {
    const Result<XmlDocument> document = read_xml(bytes, path, kUserLimits);
    if (!document.is_ok()) {
        return Result<UserFile>::err(document.error());
    }
    const Result<ProjectFormat> format =
        check_project_xml(document.value(), user_rule(), kUserFormat, path);
    if (!format.is_ok()) {
        return Result<UserFile>::err(format.error());
    }
    UserFile file;
    file.newer = format.value().newer;
    const XmlNode* tabs = xml_child(document.value().root, "tabs");
    if (tabs != nullptr) {
        bool active_seen = false;
        for (const XmlNode& child : tabs->children) {
            if (child.kind != XmlKind::Element || child.name != "tab") {
                continue;
            }
            const std::string* active = xml_attribute(child, "active");
            if (active != nullptr) {
                if (*active != "yes") {
                    return Result<UserFile>::err(
                        Error{xml_read_message(path, child.line, child.column,
                                               xml_value_subject("tab", "active") + " not yes")});
                }
                if (active_seen) {
                    return Result<UserFile>::err(Error{xml_read_message(
                        path, child.line, child.column, "more than one active <tab>")});
                }
                active_seen = true;
                file.active = file.tabs.size();
            }
            file.tabs.push_back(xml_text_of(child));
        }
    }
    const XmlNode* folders = xml_child(document.value().root, "folders");
    if (folders != nullptr) {
        for (const XmlNode& child : folders->children) {
            if (child.kind == XmlKind::Element && child.name == "folder") {
                file.folders.push_back(xml_text_of(child));
            }
        }
    }
    return Result<UserFile>::ok(std::move(file));
}

bool is_user_path(std::string_view path) {
    if (!xml_is_relative_path(path)) {
        return false;
    }
    if (!xml_is_printable_text(path)) {
        return false;
    }
    const glong length = g_utf8_strlen(path.data(), static_cast<gssize>(path.size()));
    return length >= 0 && static_cast<std::size_t>(length) <= kUserPathLength;
}

Result<std::string> user_file_text(const UserFile& file) {
    if (!is_project_token(file.token)) {
        return Result<std::string>::err(Error{"not a project's number"});
    }
    XmlNode root = xml_element("user");
    std::size_t room = kUserLimits.max_bytes - 1024;
    XmlNode tabs = xml_element("tabs");
    add_paths(tabs, "tab", file.tabs, kUserTabs, &room, file.active);
    if (!tabs.children.empty()) {
        root.children.push_back(std::move(tabs));
    }
    XmlNode folders = xml_element("folders");
    add_paths(folders, "folder", file.folders, kUserFolders, &room, std::nullopt);
    if (!folders.children.empty()) {
        root.children.push_back(std::move(folders));
    }
    XmlAttribute format;
    format.name = "format";
    format.value = std::to_string(kUserFormat);
    root.attributes.push_back(format);
    XmlAttribute seal;
    seal.name = "seal";
    seal.value = kNoSeal;
    root.attributes.push_back(seal);
    XmlDocument document;
    document.root = std::move(root);
    Result<std::string> text = write_xml(document);
    if (!text.is_ok()) {
        return Result<std::string>::err(text.error());
    }
    return Result<std::string>::ok(seal_text(std::move(text.value()), file.token));
}

} // namespace vermilion
