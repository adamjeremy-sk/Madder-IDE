// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The rules the guard's messages are built and checked by: each one's name and type, and the
// checks of a path, an object path, digits and an id. Only guard_protocol.cpp and
// guard_protocol_parse.cpp use it.

#pragma once

#include <gio/gio.h>

#include <array>
#include <string>
#include <string_view>
#include <utility>

#include "project/container_name.h"
#include "project/guard_protocol.h"

namespace vermilion {

// A method's or a signal's name and the type of its arguments.
struct GuardMessageRule {
    const char* name;
    const char* type;
};

// In the order of GuardMethod and GuardSignalKind.
inline constexpr GuardMessageRule kGuardMethods[] = {{"Register", "(a{sv})"},
                                                     {"ContainerOpened", "(sa{sv})"},
                                                     {"ContainerClosed", "(ss)"},
                                                     {"Activity", "(s)"},
                                                     {"SetWork", "(sb)"},
                                                     {"Answer", "(su)"},
                                                     {"Ping", "()"},
                                                     {"Unregister", "(s)"}};
inline constexpr GuardMessageRule kGuardSignals[] = {{"Countdown", "(suas)"},
                                                     {"CountdownCancelled", "(s)"},
                                                     {"LockNow", "(ssu)"},
                                                     {"Locked", "(ssbs)"},
                                                     {"Cover", "(s)"}};

// In the order of GuardLockReason.
inline constexpr const char* kGuardReasonNames[] = {"idle", "sleep", "shutdown", "logout",
                                                    "work-limit"};

// The ends of a REASON, after "its KEY".
inline constexpr const char* kNotText = " is not text of at most 256 bytes";
inline constexpr const char* kNotPath =
    " is not an absolute path of at most 4096 bytes without a NUL";
inline constexpr const char* kNotDigits = " are not a container's digits";
inline constexpr const char* kNotCanonical = " is not canonical";
inline constexpr const char* kNotId = "its id is empty or longer than 256 bytes";

// "Refused the guard's call METHOD: REASON".
inline std::string guard_call_refusal(GuardMethod method, const std::string& reason) {
    return std::string("Refused the guard's call ") +
           kGuardMethods[static_cast<std::size_t>(method)].name + ": " + reason;
}

inline bool is_guard_path(std::string_view path) {
    return !path.empty() && path.size() <= kGuardPathLimit && path.front() == '/' &&
           path.find('\0') == std::string_view::npos;
}

// A path with no empty part ("//"), no part "." or ".." and no "/" at its end: the kernel's
// own form, which the guard compares with udisks' paths.
inline bool is_canonical_guard_path(std::string_view path) {
    const std::string text = std::string(path) + "/";
    return is_guard_path(path) && path.back() != '/' && text.find("//") == std::string::npos &&
           text.find("/./") == std::string::npos && text.find("/../") == std::string::npos;
}

inline bool is_guard_object_path(const std::string& path) {
    return path.find('\0') == std::string::npos && g_variant_is_object_path(path.c_str());
}

// Eight lower-case hexadecimal digits, as container_digits() gives them.
inline bool is_guard_digits(std::string_view digits) {
    return is_container_digits(digits);
}

inline bool is_guard_id(std::string_view id) {
    return !id.empty() && is_guard_text(id);
}

// The texts of `ide` by their keys in Register's a{sv}.
template <typename Ide>
auto guard_ide_texts(Ide& ide) {
    using Text = decltype(&ide.version);
    return std::array<std::pair<const char*, Text>, 5>{{{"version", &ide.version},
                                                        {"display", &ide.display},
                                                        {"wayland_display", &ide.wayland_display},
                                                        {"session_type", &ide.session_type},
                                                        {"desktop", &ide.desktop}}};
}

// The folders of `ide` by their keys in Register's a{sv}.
template <typename Ide>
auto guard_ide_folders(Ide& ide) {
    using Path = decltype(&ide.config_dir);
    return std::array<std::pair<const char*, Path>, 4>{{{"config_dir", &ide.config_dir},
                                                        {"data_dir", &ide.data_dir},
                                                        {"cache_dir", &ide.cache_dir},
                                                        {"state_dir", &ide.state_dir}}};
}

} // namespace vermilion
