// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The checks the XML fuzz target runs on each input: read, check, write, read again, write again.

#include "xml_fuzz_one.h"

#include <glib.h>

#include <string_view>

#include "core/result.h"
#include "project/xml_allowlist.h"
#include "project/xml_reader.h"
#include "project/xml_tree.h"
#include "project/xml_writer.h"

namespace vermilion {

namespace {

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

} // namespace

std::string xml_fuzz_one(const std::uint8_t* data, std::size_t size) {
    const XmlLimits limits{1024 * 1024, 32, 50000};
    const std::string_view bytes(reinterpret_cast<const char*>(data), size);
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
