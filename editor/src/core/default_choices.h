// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The user's own default programs: the [Default Applications] group of their mimeapps.list, read
// and edited as text (GIO writes the same file).

#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vermilion {

// The group of mimeapps.list that names the user's default program for a type.
inline constexpr const char* kDefaultApplicationsGroup = "Default Applications";

// The group of mimeapps.list that lists the programs added for a type. GIO adds the program it
// makes a type's default there too, and falls back to this list when the type has no default.
inline constexpr const char* kAddedAssociationsGroup = "Added Associations";

// The group of mimeapps.list that lists the programs taken away from a type. GIO takes the program
// it makes a type's default out of it.
inline constexpr const char* kRemovedAssociationsGroup = "Removed Associations";

// For each type, the desktop IDs listed for it, in order (GIO opens with the first one that is
// installed). std::less<> lets a std::string_view look a type up.
using DefaultChoices = std::map<std::string, std::vector<std::string>, std::less<>>;

// The user's choices in the text of a mimeapps.list: each key of kDefaultApplicationsGroup is a
// type, its value a key-file string list of desktop IDs ("a.desktop;b.desktop;"). Empty IDs are
// dropped, and a type left with none is left out, as is a type whose value GLib cannot read (a bad
// escape such as "\q"). A text that is not a key file, or that has no such group, gives no
// choices.
DefaultChoices read_default_choices(const std::string& mimeapps_text);

// The first desktop ID listed for `type`, or an empty string when there is none.
std::string first_choice(const DefaultChoices& choices, std::string_view type);

// The text of a mimeapps.list with `desktop_id` taken out of the list of `type` in
// kDefaultApplicationsGroup, every time it is there; the key goes when its list is left empty.
// Comments, other groups and other keys stay. When `desktop_id` is not in that list, the group or
// the key is missing, or GLib cannot read the key's value, the text comes back unchanged, byte for
// byte. nullopt when the text is not a key file.
std::optional<std::string> without_default(const std::string& mimeapps_text, std::string_view type,
                                           std::string_view desktop_id);

// As without_default, for the list of `type` in kAddedAssociationsGroup.
std::optional<std::string> without_association(const std::string& mimeapps_text,
                                               std::string_view type, std::string_view desktop_id);

// As without_default, for the list of `type` in kRemovedAssociationsGroup.
std::optional<std::string> without_removed_association(const std::string& mimeapps_text,
                                                       std::string_view type,
                                                       std::string_view desktop_id);

// The text of a mimeapps.list in which the list of `type` in kAddedAssociationsGroup holds
// `desktop_id`: added at the end of the list (where GIO adds the program it makes a type's
// default), the key and the group added when they are missing; a value GLib cannot read counts as
// an empty list. Comments, other groups and other keys stay. When the list already holds
// `desktop_id`, the text comes back unchanged, byte for byte. nullopt when the text is not a key
// file.
std::optional<std::string> with_association(const std::string& mimeapps_text, std::string_view type,
                                            std::string_view desktop_id);

// The names of the user's desktop-specific mimeapps.list files, which GIO reads before
// mimeapps.list in the same folder: "<desktop>-mimeapps.list" for each name in
// `xdg_current_desktop` (the value of XDG_CURRENT_DESKTOP, names separated by ':'), in order and in
// lower case. A name that is empty or holds anything but ASCII letters, digits, '-' and '_' is
// skipped, as GIO skips it.
std::vector<std::string> desktop_mimeapps_names(std::string_view xdg_current_desktop);

// The text of a mimeapps.list in which `desktop_id` is the default of `type`: the key of `type` in
// kDefaultApplicationsGroup holds `desktop_id` alone ("type=id", as GIO writes it), and the group
// is added when it is missing. Comments, other groups and other keys stay. When the key already
// lists `desktop_id` alone, the text comes back unchanged, byte for byte. nullopt when the text is
// not a key file.
std::optional<std::string> with_default(const std::string& mimeapps_text, std::string_view type,
                                        std::string_view desktop_id);

} // namespace vermilion
