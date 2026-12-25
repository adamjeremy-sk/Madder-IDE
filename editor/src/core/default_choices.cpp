// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Implementation of the user's default programs: mimeapps.list read and edited through GKeyFile.

#include "core/default_choices.h"

#include <glib.h>

#include <cstddef>
#include <memory>

namespace {

using KeyFile = std::unique_ptr<GKeyFile, decltype(&g_key_file_free)>;

KeyFile load_key_file(const std::string& text, GKeyFileFlags flags) {
    KeyFile key_file(g_key_file_new(), &g_key_file_free);
    const gboolean ok = g_key_file_load_from_data(key_file.get(), text.data(),
                                                  static_cast<gsize>(text.size()), flags, nullptr);
    if (!ok) {
        return KeyFile(nullptr, &g_key_file_free);
    }
    return key_file;
}

// Take `desktop_id` out of the list of `type` in `group`, dropping the key when its list is empty.
std::optional<std::string> without_id(const std::string& mimeapps_text, const char* group,
                                      std::string_view type, std::string_view desktop_id) {
    const GKeyFileFlags flags =
        static_cast<GKeyFileFlags>(G_KEY_FILE_KEEP_COMMENTS | G_KEY_FILE_KEEP_TRANSLATIONS);
    KeyFile key_file = load_key_file(mimeapps_text, flags);
    if (!key_file) {
        return std::nullopt;
    }
    const std::string type_key(type);
    gsize count = 0;
    g_auto(GStrv) ids =
        g_key_file_get_string_list(key_file.get(), group, type_key.c_str(), &count, nullptr);
    if (ids == nullptr) {
        return mimeapps_text;
    }
    std::vector<std::string> kept;
    bool removed = false;
    for (gsize i = 0; i < count; ++i) {
        if (std::string_view(ids[i]) == desktop_id) {
            removed = true;
        } else {
            kept.emplace_back(ids[i]);
        }
    }
    if (!removed) {
        return mimeapps_text;
    }
    if (kept.empty()) {
        g_key_file_remove_key(key_file.get(), group, type_key.c_str(), nullptr);
    } else {
        std::vector<const char*> kept_ptrs;
        kept_ptrs.reserve(kept.size());
        for (const auto& id : kept) {
            kept_ptrs.push_back(id.c_str());
        }
        g_key_file_set_string_list(key_file.get(), group, type_key.c_str(), kept_ptrs.data(),
                                   kept_ptrs.size());
    }
    gsize length = 0;
    g_autofree char* data = g_key_file_to_data(key_file.get(), &length, nullptr);
    return std::string(data, length);
}

} // namespace

namespace vermilion {

DefaultChoices read_default_choices(const std::string& mimeapps_text) {
    DefaultChoices choices;
    KeyFile key_file = load_key_file(mimeapps_text, G_KEY_FILE_NONE);
    if (!key_file) {
        return choices;
    }
    g_auto(GStrv) types =
        g_key_file_get_keys(key_file.get(), kDefaultApplicationsGroup, nullptr, nullptr);
    if (types == nullptr) {
        return choices;
    }
    for (gsize i = 0; types[i] != nullptr; ++i) {
        g_auto(GStrv) ids = g_key_file_get_string_list(key_file.get(), kDefaultApplicationsGroup,
                                                       types[i], nullptr, nullptr);
        if (ids == nullptr) {
            continue;
        }
        std::vector<std::string> kept;
        for (gsize j = 0; ids[j] != nullptr; ++j) {
            if (ids[j][0] != '\0') {
                kept.emplace_back(ids[j]);
            }
        }
        if (!kept.empty()) {
            choices.emplace(types[i], std::move(kept));
        }
    }
    return choices;
}

std::string first_choice(const DefaultChoices& choices, std::string_view type) {
    const auto it = choices.find(type);
    if (it == choices.end() || it->second.empty()) {
        return std::string();
    }
    return it->second.front();
}

std::optional<std::string> without_default(const std::string& mimeapps_text, std::string_view type,
                                           std::string_view desktop_id) {
    return without_id(mimeapps_text, kDefaultApplicationsGroup, type, desktop_id);
}

std::optional<std::string> without_association(const std::string& mimeapps_text,
                                               std::string_view type, std::string_view desktop_id) {
    return without_id(mimeapps_text, kAddedAssociationsGroup, type, desktop_id);
}

std::optional<std::string> without_removed_association(const std::string& mimeapps_text,
                                                       std::string_view type,
                                                       std::string_view desktop_id) {
    return without_id(mimeapps_text, kRemovedAssociationsGroup, type, desktop_id);
}

std::optional<std::string> with_association(const std::string& mimeapps_text, std::string_view type,
                                            std::string_view desktop_id) {
    const GKeyFileFlags flags =
        static_cast<GKeyFileFlags>(G_KEY_FILE_KEEP_COMMENTS | G_KEY_FILE_KEEP_TRANSLATIONS);
    KeyFile key_file = load_key_file(mimeapps_text, flags);
    if (!key_file) {
        return std::nullopt;
    }
    const std::string type_key(type);
    const std::string id(desktop_id);
    gsize count = 0;
    g_auto(GStrv) ids = g_key_file_get_string_list(key_file.get(), kAddedAssociationsGroup,
                                                   type_key.c_str(), &count, nullptr);
    std::vector<const char*> list;
    if (ids != nullptr) {
        for (gsize i = 0; i < count; ++i) {
            if (std::string_view(ids[i]) == desktop_id) {
                return mimeapps_text;
            }
            list.push_back(ids[i]);
        }
    }
    list.push_back(id.c_str());
    g_key_file_set_string_list(key_file.get(), kAddedAssociationsGroup, type_key.c_str(),
                               list.data(), list.size());
    gsize length = 0;
    g_autofree char* data = g_key_file_to_data(key_file.get(), &length, nullptr);
    return std::string(data, length);
}

std::vector<std::string> desktop_mimeapps_names(std::string_view xdg_current_desktop) {
    std::vector<std::string> names;
    std::size_t start = 0;
    while (true) {
        const std::size_t colon = xdg_current_desktop.find(':', start);
        const std::string_view part = colon == std::string_view::npos
                                          ? xdg_current_desktop.substr(start)
                                          : xdg_current_desktop.substr(start, colon - start);
        bool safe = !part.empty();
        std::string lower;
        lower.reserve(part.size());
        for (char c : part) {
            const unsigned char uc = static_cast<unsigned char>(c);
            if (g_ascii_isalnum(uc) || c == '-' || c == '_') {
                lower += static_cast<char>(g_ascii_tolower(uc));
            } else {
                safe = false;
                break;
            }
        }
        if (safe) {
            names.emplace_back(lower + "-mimeapps.list");
        }
        if (colon == std::string_view::npos) {
            break;
        }
        start = colon + 1;
    }
    return names;
}

std::optional<std::string> with_default(const std::string& mimeapps_text, std::string_view type,
                                        std::string_view desktop_id) {
    const GKeyFileFlags flags =
        static_cast<GKeyFileFlags>(G_KEY_FILE_KEEP_COMMENTS | G_KEY_FILE_KEEP_TRANSLATIONS);
    KeyFile key_file = load_key_file(mimeapps_text, flags);
    if (!key_file) {
        return std::nullopt;
    }
    const std::string type_key(type);
    const std::string id(desktop_id);
    gsize count = 0;
    g_auto(GStrv) ids = g_key_file_get_string_list(key_file.get(), kDefaultApplicationsGroup,
                                                   type_key.c_str(), &count, nullptr);
    if (ids != nullptr && count == 1 && std::string_view(ids[0]) == desktop_id) {
        return mimeapps_text;
    }
    g_key_file_set_string(key_file.get(), kDefaultApplicationsGroup, type_key.c_str(), id.c_str());
    gsize length = 0;
    g_autofree char* data = g_key_file_to_data(key_file.get(), &length, nullptr);
    return std::string(data, length);
}

} // namespace vermilion
