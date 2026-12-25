// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Implementation of --make-default and --revert-default: mimeapps.list edited as text, GIO asked.

#include "core/default_apps.h"

#include <gio/gdesktopappinfo.h>
#include <gio/gio.h>

#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "core/default_choices.h"
#include "core/default_messages.h"
#include "core/file_rewrite.h"
#include "core/last_tabs.h"
#include "core/make_default.h"
#include "core/path_error.h"
#include "core/settings_file.h"
#include "core/translate.h"

namespace vermilion {
namespace {

using AppInfo = std::unique_ptr<GDesktopAppInfo, decltype(&g_object_unref)>;

// The desktop entry of `id`, or null when GIO finds no installed entry (it also hides one whose
// program is not on the PATH).
AppInfo find_app(const std::string& id) {
    return AppInfo(g_desktop_app_info_new(id.c_str()), &g_object_unref);
}

// All of the text of `path`, NUL bytes included: an empty string when the file is missing, `error`
// set and nullopt otherwise.
std::optional<std::string> read_text(const std::string& path, std::string& error) {
    g_autoptr(GError) failure = nullptr;
    g_autofree char* text = nullptr;
    gsize length = 0;
    if (!g_file_get_contents(path.c_str(), &text, &length, &failure)) {
        if (g_error_matches(failure, G_FILE_ERROR, G_FILE_ERROR_NOENT)) {
            return std::string();
        }
        error = read_error(path, failure->message).message + "\n";
        return std::nullopt;
    }
    return std::string(text, length);
}

// The types of kDefaultTypes whose default GIO now gives as `own_id`.
int defaults_now(const std::string& own_id) {
    int count = 0;
    for (std::string_view type : kDefaultTypes) {
        const std::string name(type);
        g_autoptr(GAppInfo) app = g_app_info_get_default_for_type(name.c_str(), FALSE);
        if (app != nullptr) {
            const char* id = g_app_info_get_id(app);
            if (id != nullptr && std::string_view(id) == own_id) {
                count++;
            }
        }
    }
    return count;
}

// The choices of the user's desktop-specific mimeapps.list files, in the order
// desktop_mimeapps_names() gives over XDG_CURRENT_DESKTOP; a file that is missing or cannot be read
// gives no choices.
std::vector<DefaultChoices> desktop_lists() {
    std::vector<DefaultChoices> lists;
    const char* desktop = g_getenv("XDG_CURRENT_DESKTOP");
    const std::string_view xdg = desktop != nullptr ? desktop : "";
    for (const std::string& name : desktop_mimeapps_names(xdg)) {
        g_autofree char* path = g_build_filename(g_get_user_config_dir(), name.c_str(), nullptr);
        std::string error;
        const std::optional<std::string> text = read_text(std::string(path), error);
        if (text.has_value()) {
            lists.push_back(read_default_choices(*text));
        } else {
            lists.emplace_back();
        }
    }
    return lists;
}

} // namespace

std::string user_mimeapps_path() {
    g_autofree char* path = g_build_filename(g_get_user_config_dir(), "mimeapps.list", nullptr);
    return std::string(path);
}

DefaultsOutcome make_default(const std::string& own_id, const char* group) {
    DefaultsOutcome outcome;
    if (find_app(own_id) == nullptr) {
        outcome.err = not_installed_message(own_id);
        outcome.status = 1;
        return outcome;
    }
    const std::string path = user_mimeapps_path();
    std::string error;
    const std::optional<std::string> text = read_text(path, error);
    if (!text.has_value()) {
        outcome.err = error;
        outcome.status = 1;
        return outcome;
    }
    const std::optional<std::string> edited = apply_make_default(*text, own_id);
    if (!edited.has_value()) {
        outcome.err = read_error(path, tr("it is not a valid mimeapps.list")).message + "\n";
        outcome.status = 1;
        return outcome;
    }
    SettingsFile state(default_state_path());
    state.load();
    const PreviousDefaults record = record_before_make_default(load_previous_defaults(state, group),
                                                               read_default_choices(*text), own_id);
    store_previous_defaults(record, state, group);
    const Status saved = state.save();
    if (!saved) {
        outcome.err = fill(tr("Could not record your earlier choices: {reason}"),
                           {{"reason", saved.error().message}}) +
                      "\n";
        outcome.status = 1;
        return outcome;
    }
    const int before = defaults_now(own_id);
    if (*edited != *text) {
        g_mkdir_with_parents(g_get_user_config_dir(), 0700);
        const Status written = rewrite_file(path, *edited);
        if (!written) {
            outcome.err = write_error(path, written.error().message).message + "\n";
            outcome.status = 1;
            return outcome;
        }
    }
    // GIO is not asked again: it would still answer from the file as it read it.
    const int after = defaults_after_make_default(
        desktop_lists(), own_id, [](const std::string& id) { return find_app(id) != nullptr; });
    outcome.out = make_default_report(before, after, static_cast<int>(kDefaultTypes.size()));
    return outcome;
}

DefaultsOutcome revert_default(const std::string& own_id, const char* group) {
    DefaultsOutcome outcome;
    const std::string path = user_mimeapps_path();
    std::string error;
    const std::optional<std::string> text = read_text(path, error);
    if (!text.has_value()) {
        outcome.err = error;
        outcome.status = 1;
        return outcome;
    }
    SettingsFile state(default_state_path());
    state.load();
    const PreviousDefaults record = load_previous_defaults(state, group);
    const std::vector<RevertStep> steps =
        plan_revert(record, read_default_choices(*text), own_id,
                    [](const std::string& id) { return find_app(id) != nullptr; });
    // apply_revert refuses only a text that is not a key file, and such a text gives no choices,
    // so no steps: the text as it is.
    const std::string edited = apply_revert(*text, steps, own_id).value_or(*text);
    if (edited != *text) {
        const Status written = rewrite_file(path, edited);
        if (!written) {
            outcome.err = write_error(path, written.error().message).message + "\n";
            outcome.status = 1;
            return outcome;
        }
    }
    int put_back = 0;
    int removed = 0;
    for (const RevertStep& step : steps) {
        if (step.action == RevertStep::Action::PutBack) {
            put_back++;
        } else {
            removed++;
        }
    }
    outcome.out = revert_default_report(put_back, removed);
    if (!record.empty()) {
        store_previous_defaults(PreviousDefaults{}, state, group);
        const Status saved = state.save();
        if (!saved) {
            outcome.err = fill(tr("Could not empty the record of your earlier choices: {reason}"),
                               {{"reason", saved.error().message}}) +
                          "\n";
            outcome.status = 1;
        }
    }
    return outcome;
}

} // namespace vermilion
