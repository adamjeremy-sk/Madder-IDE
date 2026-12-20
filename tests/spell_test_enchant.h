// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Enchant for the spelling tests, the same on every machine: the test's own folder for Enchant's
// personal lists, with an enchant.ordering there that puts hunspell first, and aspell's home there.

#pragma once

#include <glib.h>

#include <filesystem>
#include <fstream>
#include <string>

namespace spell_test {

// Enchant 2 reads enchant.ordering from /usr/share/enchant-2, then /etc/enchant (2.3) or
// /etc/enchant-2 (2.8), then ENCHANT_CONFIG_DIR, a later line for a language taking the place of an
// earlier one. Ubuntu's own file puts aspell first for en_US, en_GB, en_CA and en_AU, and aspell
// keeps an added word in its own list in the home folder (~/.aspell.en.pws), where every later run
// finds it. So the test's file names hunspell first for every language the system's files name and
// for any other ("*"), as on a machine without aspell (CI), and ASPELL_CONF gives aspell the test's
// folder as its home: nothing a test adds reaches the home folder of the person who runs it.
inline void use_test_enchant(const std::string& folder) {
    std::filesystem::create_directories(folder);
    const std::string providers = ":hunspell,nuspell,aspell\n";
    std::string ordering = "*" + providers;
    for (const char* path : {"/usr/share/enchant-2/enchant.ordering",
                             "/etc/enchant/enchant.ordering", "/etc/enchant-2/enchant.ordering"}) {
        std::ifstream system(path);
        std::string line;
        while (std::getline(system, line)) {
            const std::size_t colon = line.find(':');
            if (colon != std::string::npos && colon > 0 && line.compare(0, colon, "*") != 0) {
                ordering += line.substr(0, colon) + providers;
            }
        }
    }
    std::ofstream(folder + "/enchant.ordering") << ordering;
    g_setenv("ENCHANT_CONFIG_DIR", folder.c_str(), TRUE);
    g_setenv("ASPELL_CONF", ("home-dir " + folder).c_str(), TRUE);
}

// Undoes use_test_enchant()'s settings (the folder is the test's to remove).
inline void leave_test_enchant() {
    g_unsetenv("ENCHANT_CONFIG_DIR");
    g_unsetenv("ASPELL_CONF");
}

} // namespace spell_test
