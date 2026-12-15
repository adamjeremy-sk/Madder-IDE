// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A project file checked by the format version it names: strictly when known, what is listed alone
// when newer.

#include "project/project_format.h"

#include <string_view>

#include "project/xml_messages.h"

namespace vermilion {

namespace {

// The whole number of 1 to 4 digits whose first is not 0, or 0 when `text` is no such: its
// characters compared one by one, so no sign, space or other character is ever read as a digit.
int format_version(std::string_view text) {
    if (text.empty() || text.size() > 4 || text[0] == '0') {
        return 0;
    }
    int value = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') {
            return 0;
        }
        value = value * 10 + (c - '0');
    }
    return value;
}

} // namespace

Result<ProjectFormat> check_project_xml(const XmlDocument& document, const XmlElementRule& root,
                                        int known, const std::string& path) {
    const XmlNode& doc_root = document.root;
    const std::string* format =
        doc_root.name == root.name ? xml_attribute(doc_root, kFormatAttribute) : nullptr;
    if (format != nullptr) {
        const int version = format_version(*format);
        if (version == 0) {
            return Result<ProjectFormat>::err(Error{xml_read_message(
                path, doc_root.line, doc_root.column,
                xml_value_subject(root.name, kFormatAttribute) + " not a format version")});
        }
        const bool newer = version > known;
        const Status checked =
            check_xml(document, root, newer ? XmlUnknown::Skip : XmlUnknown::Refuse, path);
        if (!checked.is_ok()) {
            return Result<ProjectFormat>::err(checked.error());
        }
        ProjectFormat out;
        out.version = version;
        out.newer = newer;
        return Result<ProjectFormat>::ok(out);
    }
    const Status checked = check_xml(document, root, XmlUnknown::Refuse, path);
    if (!checked.is_ok()) {
        return Result<ProjectFormat>::err(checked.error());
    }
    return Result<ProjectFormat>::ok(ProjectFormat{});
}

} // namespace vermilion
