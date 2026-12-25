// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// project.xml: its list, its name's rules and its text.

#include "project/project_file.h"

#include <glib.h>

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

#include "core/spell_language.h"
#include "project/project_format.h"
#include "project/xml_allowlist.h"
#include "project/xml_messages.h"
#include "project/xml_writer.h"

namespace madder {

namespace {

// The element of the spelling language (a name never changes).
constexpr const char* kSpellingLanguageElement = "spelling-language";

// The list of project.xml: <project format="N"> holding one <name> of at most kProjectNameLength
// and at most one <spelling-language> of at most kLanguageTagLength.
XmlElementRule project_rule() {
    XmlElementRule name;
    name.name = "name";
    name.min_count = 1;
    name.max_count = 1;
    name.value = XmlValue::Text;
    name.max_length = kProjectNameLength;

    XmlElementRule language;
    language.name = kSpellingLanguageElement;
    language.max_count = 1;
    language.value = XmlValue::Text;
    language.max_length = vermilion::kLanguageTagLength;

    XmlElementRule project;
    project.name = "project";
    project.min_count = 1;
    project.max_count = 1;
    project.value = XmlValue::None;
    XmlAttributeRule format;
    format.name = kFormatAttribute;
    format.required = true;
    format.value = XmlValue::Text;
    format.max_length = 4;
    project.attributes.push_back(format);
    project.children.push_back(name);
    project.children.push_back(language);
    return project;
}

// A name that is not is_project_name(): the reason at its element, "empty" for one of only spaces.
std::string bad_name_reason(std::string_view name) {
    if (name.empty() || xml_is_space(name)) {
        return " empty";
    }
    return " begins or ends with a space";
}

} // namespace

Result<ProjectFile> parse_project_file(std::string_view bytes, const std::string& path) {
    Result<XmlDocument> document = read_xml(bytes, path, kProjectLimits);
    if (!document.is_ok()) {
        return Result<ProjectFile>::err(document.error());
    }
    const XmlElementRule rule = project_rule();
    Result<ProjectFormat> format = check_project_xml(document.value(), rule, kProjectFormat, path);
    if (!format.is_ok()) {
        return Result<ProjectFile>::err(format.error());
    }
    const XmlNode* name = xml_child(document.value().root, "name");
    const std::string text = name == nullptr ? std::string() : xml_text_of(*name);
    if (!is_project_name(text)) {
        const int line = name == nullptr ? document.value().root.line : name->line;
        const int column = name == nullptr ? document.value().root.column : name->column;
        return Result<ProjectFile>::err(Error{xml_read_message(
            path, line, column, xml_value_subject("name") + bad_name_reason(text))});
    }
    const XmlNode* language = xml_child(document.value().root, kSpellingLanguageElement);
    const std::string tag = language == nullptr ? std::string() : xml_text_of(*language);
    if (language != nullptr && !vermilion::is_language_tag(tag)) {
        return Result<ProjectFile>::err(Error{
            xml_read_message(path, language->line, language->column,
                             xml_value_subject(kSpellingLanguageElement) + " not a language tag")});
    }
    ProjectFile out;
    out.name = text;
    out.spelling_language = tag;
    out.format = format.value().version;
    out.newer = format.value().newer;
    return Result<ProjectFile>::ok(out);
}

Result<std::string> project_file_text(const std::string& name,
                                      const std::string& spelling_language) {
    if (!is_project_name(name)) {
        return Result<std::string>::err(Error{"not a project name"});
    }
    if (!spelling_language.empty() && !vermilion::is_language_tag(spelling_language)) {
        return Result<std::string>::err(Error{"not a language tag"});
    }
    XmlNode project = xml_element("project");
    project.attributes.push_back(XmlAttribute{kFormatAttribute, std::to_string(kProjectFormat)});
    project.children.push_back(xml_element("name"));
    project.children.back().children.push_back(xml_text(name));
    if (!spelling_language.empty()) {
        project.children.push_back(xml_element(kSpellingLanguageElement));
        project.children.back().children.push_back(xml_text(spelling_language));
    }
    XmlDocument document;
    document.root = std::move(project);
    return write_xml(document);
}

bool is_project_name(std::string_view name) {
    if (name.empty()) {
        return false;
    }
    if (name.front() == ' ' || name.back() == ' ') {
        return false;
    }
    if (!xml_is_printable_text(name)) {
        return false;
    }
    const auto bytes = static_cast<gssize>(name.size());
    return static_cast<std::size_t>(g_utf8_strlen(name.data(), bytes)) <= kProjectNameLength;
}

std::string project_name_for(const std::string& folder) {
    g_autofree char* base = g_path_get_basename(folder.c_str());
    g_autofree char* display = g_filename_display_name(base);
    std::string out;
    std::size_t kept = 0;
    for (const char* p = display; *p != '\0'; p = g_utf8_next_char(p)) {
        if (kept >= kProjectNameLength) {
            break;
        }
        const char32_t c = g_utf8_get_char(p);
        const char* next = g_utf8_next_char(p);
        if (c == '/' ||
            !xml_is_printable_text(std::string_view(p, static_cast<std::size_t>(next - p)))) {
            continue;
        }
        if (c == ' ' && kept == 0) {
            continue;
        }
        out.append(p, static_cast<std::size_t>(next - p));
        ++kept;
    }
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out.empty() ? std::string("Project") : out;
}

} // namespace madder
