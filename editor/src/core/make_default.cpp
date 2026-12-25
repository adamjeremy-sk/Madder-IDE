// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Implementation of --make-default and --revert-default without GIO: the record and the plan.

#include "core/make_default.h"

#include <utility>

namespace vermilion {
namespace {

// The desktop ID a record holds for `type` (its first entry), or an empty string when it holds
// none.
std::string recorded_id(const PreviousDefaults& record, std::string_view type) {
    for (const PreviousDefault& entry : record) {
        if (entry.type == type) {
            return entry.desktop_id;
        }
    }
    return std::string();
}

} // namespace

std::string format_previous_defaults(const PreviousDefaults& record) {
    std::string text;
    for (const PreviousDefault& entry : record) {
        if (!text.empty()) {
            text += '\n';
        }
        text += entry.type;
        if (!entry.desktop_id.empty()) {
            text += ' ';
            text += entry.desktop_id;
        }
    }
    return text;
}

PreviousDefaults parse_previous_defaults(const std::string& text) {
    PreviousDefaults record;
    std::string::size_type start = 0;
    while (true) {
        const std::string::size_type nl = text.find('\n', start);
        const std::string line =
            nl == std::string::npos ? text.substr(start) : text.substr(start, nl - start);
        if (!line.empty() && line.front() != ' ') {
            const std::string::size_type space = line.find(' ');
            const std::string type = space == std::string::npos ? line : line.substr(0, space);
            const std::string desktop_id =
                space == std::string::npos ? std::string() : line.substr(space + 1);
            bool seen = false;
            for (const PreviousDefault& entry : record) {
                if (entry.type == type) {
                    seen = true;
                    break;
                }
            }
            if (!seen) {
                record.push_back(PreviousDefault{type, desktop_id});
            }
        }
        if (nl == std::string::npos) {
            break;
        }
        start = nl + 1;
    }
    return record;
}

PreviousDefaults load_previous_defaults(const SettingsFile& file, const char* group) {
    return parse_previous_defaults(file.get_string(group, kStatePreviousDefaults, std::string()));
}

void store_previous_defaults(const PreviousDefaults& record, SettingsFile& file,
                             const char* group) {
    file.set_string(group, kStatePreviousDefaults, format_previous_defaults(record));
}

PreviousDefaults record_before_make_default(const PreviousDefaults& earlier,
                                            const DefaultChoices& now, const std::string& own_id) {
    PreviousDefaults record;
    record.reserve(kDefaultTypes.size());
    for (std::string_view type : kDefaultTypes) {
        const std::string choice = first_choice(now, type);
        std::string id;
        if (choice == own_id) {
            const std::string before = recorded_id(earlier, type);
            if (before != own_id) {
                id = before;
            }
        } else {
            id = choice;
        }
        record.push_back(PreviousDefault{std::string(type), id});
    }
    return record;
}

std::vector<RevertStep> plan_revert(const PreviousDefaults& record, const DefaultChoices& now,
                                    const std::string& own_id,
                                    const std::function<bool(const std::string&)>& installed) {
    std::vector<RevertStep> steps;
    for (std::string_view type : kDefaultTypes) {
        if (first_choice(now, type) != own_id) {
            continue;
        }
        const std::string before = recorded_id(record, type);
        RevertStep step{std::string(type), RevertStep::Action::Remove, std::string()};
        if (!before.empty() && before != own_id && installed(before)) {
            step.action = RevertStep::Action::PutBack;
            step.desktop_id = before;
        }
        steps.push_back(step);
    }
    return steps;
}

std::optional<std::string> apply_revert(const std::string& mimeapps_text,
                                        const std::vector<RevertStep>& steps,
                                        const std::string& own_id) {
    std::optional<std::string> text = mimeapps_text;
    for (const RevertStep& step : steps) {
        if (step.action == RevertStep::Action::PutBack) {
            text = with_default(*text, step.type, step.desktop_id);
        } else {
            text = without_default(*text, step.type, own_id);
        }
        if (!text.has_value()) {
            return std::nullopt;
        }
        text = without_association(*text, step.type, own_id);
        if (!text.has_value()) {
            return std::nullopt;
        }
    }
    return text;
}

std::optional<std::string> apply_make_default(const std::string& mimeapps_text,
                                              const std::string& own_id) {
    std::string text = mimeapps_text;
    for (std::string_view type : kDefaultTypes) {
        std::optional<std::string> edited = with_default(text, type, own_id);
        if (edited.has_value()) {
            edited = with_association(*edited, type, own_id);
        }
        if (edited.has_value()) {
            edited = without_removed_association(*edited, type, own_id);
        }
        if (!edited.has_value()) {
            return std::nullopt;
        }
        text = std::move(*edited);
    }
    return text;
}

int defaults_after_make_default(const std::vector<DefaultChoices>& desktop_lists,
                                const std::string& own_id,
                                const std::function<bool(const std::string&)>& installed) {
    int count = 0;
    for (std::string_view type : kDefaultTypes) {
        bool own = true;
        bool decided = false;
        for (const DefaultChoices& list : desktop_lists) {
            const auto it = list.find(type);
            if (it == list.end()) {
                continue;
            }
            for (const std::string& id : it->second) {
                if (id == own_id) {
                    decided = true;
                    break;
                }
                if (installed(id)) {
                    own = false;
                    decided = true;
                    break;
                }
            }
            if (decided) {
                break;
            }
        }
        if (own) {
            ++count;
        }
    }
    return count;
}

} // namespace vermilion
