// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A program that reads XML through the project library, for the test LinkCheck.Probe: it needs
// expat, so check_links.sh must call it dirty, as it would call Vermilion Editor.

#include "project/xml_reader.h"

int main(int argc, char** argv) {
    const madder::XmlLimits limits{1024, 4, 16};
    const char* text = argc > 1 ? argv[1] : "<a/>";
    return madder::read_xml(text, "probe", limits).is_ok() ? 0 : 1;
}
