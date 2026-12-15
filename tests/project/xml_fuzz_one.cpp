// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The checks the XML fuzz target runs on each input: read, check, write, read again, write again,
// and the same for the two project files.

#include "xml_fuzz_one.h"

#include <glib.h>

#include <optional>
#include <string_view>

#include "core/result.h"
#include "project/project_file.h"
#include "project/user_file.h"
#include "project/user_seal.h"
#include "project/xml_allowlist.h"
#include "project/xml_reader.h"
#include "project/xml_tree.h"
#include "project/xml_writer.h"

namespace vermilion {

namespace {

// A project's secret number, for the seals made here.
constexpr const char* kToken = "9f2c61d0a7b84e53c1f09d2e7a6b3c48";

// A sample allowlist in the shape of a project file.
XmlElementRule sample_rule() {
    const XmlElementRule name{"name", 1, 1, XmlValue::Text, 100, {}, {}};
    const XmlElementRule folder{
        "folder", 0, 50, XmlValue::RelativePath, 4096, {{"open", false, XmlValue::Text, 5}}, {}};
    const XmlElementRule command{"command", 1, 8, XmlValue::Text, 4096, {}, {}};
    const XmlElementRule build{
        "build", 0, 4, XmlValue::None, 0, {{"name", true, XmlValue::Text, 100}}, {command}};
    return XmlElementRule{"project",
                          1,
                          1,
                          XmlValue::None,
                          0,
                          {{"format", true, XmlValue::Text, 4}},
                          {name, folder, build}};
}

// Whether a message may be shown as it is: valid UTF-8 with no control character.
bool fit_to_show(const std::string& message) {
    if (!g_utf8_validate_len(message.data(), message.size(), nullptr)) {
        return false;
    }
    for (char c : message) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u < 0x20 || u == 0x7f) {
            return false;
        }
    }
    return true;
}

// The input as project.vpf.
std::string project_file_one(std::string_view bytes) {
    const Result<ProjectFile> file = parse_project_file(bytes, "fuzz.vpf");
    if (!file.is_ok()) {
        return fit_to_show(file.error().message) ? std::string()
                                                 : "a project.vpf refusal not fit to show";
    }
    if (!is_project_name(file.value().name)) {
        return "project.vpf gave a name that is none";
    }
    const Result<std::string> text = project_file_text(file.value().name);
    if (!text.is_ok()) {
        return "project.vpf's name was not written: " + text.error().message;
    }
    const Result<ProjectFile> again = parse_project_file(text.value(), "fuzz.vpf");
    if (!again.is_ok() || again.value().name != file.value().name) {
        return "project.vpf's name did not come back";
    }
    return std::string();
}

// Whether `text` is sealed with kToken.
bool holds_own_seal(const std::string& text) {
    const std::optional<FileSeal> seal = find_seal(text);
    return seal.has_value() && is_sealed_by(*seal, kToken);
}

// The input as user.vpf.
std::string user_file_one(std::string_view bytes) {
    // Wherever a seal is found, one can be made that fits.
    if (find_seal(bytes).has_value() && !holds_own_seal(seal_text(std::string(bytes), kToken))) {
        return "a seal was not found where it was made";
    }
    const Result<UserFile> file = parse_user_file(bytes, "fuzz.vpf");
    if (!file.is_ok()) {
        return fit_to_show(file.error().message) ? std::string()
                                                 : "a user.vpf refusal not fit to show";
    }
    for (const auto* paths : {&file.value().tabs, &file.value().folders}) {
        for (const std::string& path : *paths) {
            if (!is_user_path(path)) {
                return "user.vpf gave a path it cannot hold";
            }
        }
    }
    UserFile kept = file.value();
    kept.token = kToken;
    const Result<std::string> text = user_file_text(kept);
    if (!text.is_ok()) {
        return "user.vpf was not written: " + text.error().message;
    }
    if (!holds_own_seal(text.value())) {
        return "user.vpf was written without its seal";
    }
    Result<UserFile> again = parse_user_file(text.value(), "fuzz.vpf");
    if (!again.is_ok()) {
        return "user.vpf did not read back: " + again.error().message;
    }
    again.value().token = kToken;
    // Only a file near the limit loses paths when it is laid out anew.
    if (bytes.size() <= 256 * 1024 && again.value() != kept) {
        return "user.vpf did not come back the same";
    }
    return std::string();
}

} // namespace

std::string xml_fuzz_one(const std::uint8_t* data, std::size_t size) {
    const XmlLimits limits{1024 * 1024, 32, 50000};
    const std::string_view bytes(reinterpret_cast<const char*>(data), size);
    for (const std::string& problem : {project_file_one(bytes), user_file_one(bytes)}) {
        if (!problem.empty()) {
            return problem;
        }
    }
    const Result<XmlDocument> read = read_xml(bytes, "fuzz.vpf", limits);
    if (!read.is_ok()) {
        return fit_to_show(read.error().message) ? std::string() : "a refusal not fit to show";
    }
    for (XmlUnknown mode : {XmlUnknown::Refuse, XmlUnknown::Skip}) {
        const Status checked = check_xml(read.value(), sample_rule(), mode, "fuzz.vpf");
        if (!checked.is_ok() && !fit_to_show(checked.error().message)) {
            return "an allowlist failure not fit to show";
        }
    }
    const Result<std::string> first = write_xml(read.value());
    if (!first.is_ok()) {
        return "the writer refused a tree the reader made: " + first.error().message;
    }
    const Result<XmlDocument> again = read_xml(first.value(), "fuzz.vpf", limits);
    if (!again.is_ok()) {
        return "the written text did not read back: " + again.error().message;
    }
    if (!xml_same(again.value(), read.value())) {
        return "the tree read back is not the tree written";
    }
    const Result<std::string> second = write_xml(again.value());
    if (!second.is_ok() || second.value() != first.value()) {
        return "the second writing differs from the first";
    }
    return std::string();
}

} // namespace vermilion
