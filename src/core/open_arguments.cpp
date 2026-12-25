// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The files named on the command line: what each one is, the questions and refusals, the list.

#include "core/open_arguments.h"

#include <glib.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>

#include <cerrno>
#include <cstddef>
#include <memory>
#include <set>
#include <string>
#include <string_view>

#include "core/translate.h"

namespace vermilion {

namespace {

// What stat() found: a regular file, a folder, or anything else.
PathKind kind_of(mode_t mode) {
    if (S_ISREG(mode)) {
        return PathKind::File;
    }
    return S_ISDIR(mode) ? PathKind::Directory : PathKind::Other;
}

} // namespace

PathLook look_at_path(const std::string& path) {
    return look_at_path_in(path, KernelView{});
}

PathLook look_at_path_in(const std::string& path, const KernelView& kernel) {
    struct stat st;
    if (::stat(path.c_str(), &st) != 0) {
        const PathKind kind =
            errno == ENOENT || errno == ENOTDIR ? PathKind::Missing : PathKind::File;
        return PathLook{kind, std::nullopt, encrypted_place(path, kernel)};
    }
    PathLook look{kind_of(st.st_mode), std::nullopt,
                  encrypted_place(major(st.st_dev), minor(st.st_dev), kernel)};
    if (!look.place) {
        look.place = encrypted_place_by_name(path, kernel);
    }
    if (!look.place) {
        std::unique_ptr<gchar, decltype(&g_free)> folder(g_path_get_dirname(path.c_str()), &g_free);
        look.place = encrypted_place(folder.get(), kernel);
    }
    if (look.kind == PathKind::File) {
        look.size = static_cast<std::uint64_t>(st.st_size);
    }
    return look;
}

Answer parse_answer(std::string_view text) {
    auto blank = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && blank(text[begin])) {
        ++begin;
    }
    while (end > begin && blank(text[end - 1])) {
        --end;
    }
    const std::string typed(text.substr(begin, end - begin));
    std::string word = typed;
    if (g_utf8_validate(typed.c_str(), static_cast<gssize>(typed.size()), nullptr) != FALSE) {
        g_autofree char* small = g_utf8_strdown(typed.c_str(), static_cast<gssize>(typed.size()));
        word = small;
    }
    // Translators: what is typed for Yes and for No, in small letters: the letter that the question
    // "Create it? (Y/n)" shows, and the word. The English ones are always understood too.
    if (word.empty() || word == "y" || word == "yes" || word == tr_in("typed answer", "y") ||
        word == tr_in("typed answer", "yes")) {
        return Answer::Yes;
    }
    if (word == "n" || word == "no" || word == tr_in("typed answer", "n") ||
        word == tr_in("typed answer", "no")) {
        return Answer::No;
    }
    return Answer::Ask;
}

std::string missing_prompt(const std::string& name) {
    return fill(tr("'{file}' does not exist. Create it? (Y/n)"), {{"file", name}});
}

std::string directory_message(const std::string& name) {
    return fill(tr("{file} is a directory, not a file"), {{"file", name}});
}

std::string not_regular_message(const std::string& name) {
    return fill(tr("{file} is not a regular file"), {{"file", name}});
}

std::string missing_no_terminal_message(const std::string& name) {
    return fill(tr("{file} does not exist"), {{"file", name}});
}

std::string not_local_message(const std::string& name) {
    return fill(tr("Cannot open {file}: only files on this computer can be opened."),
                {{"file", name}});
}

OpenRequest make_open_request(const std::vector<ArgumentFile>& arguments,
                              const std::vector<std::optional<PathLook>>& looks) {
    OpenRequest request;
    std::set<std::string> seen;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const ArgumentFile& argument = arguments[i];
        if (!argument.path.has_value()) {
            request.messages.push_back(not_local_message(argument.name));
            continue;
        }
        const std::string& path = *argument.path;
        if (!seen.insert(path).second) {
            continue;
        }
        if (i >= looks.size() || !looks[i].has_value()) {
            request.paths.push_back(path);
            continue;
        }
        const PathLook& look = *looks[i];
        switch (look.kind) {
        case PathKind::File:
            request.paths.push_back(path);
            break;
        case PathKind::Missing:
            if (look.place) {
                request.paths.push_back(path);
            } else {
                request.missing.push_back(MissingFile{argument.name, path, request.paths.size()});
            }
            break;
        case PathKind::Directory:
            request.messages.push_back(directory_message(argument.name));
            break;
        case PathKind::Other:
            request.messages.push_back(not_regular_message(argument.name));
            break;
        }
    }
    return request;
}

std::vector<std::string> paths_to_open(const OpenRequest& request,
                                       const std::vector<bool>& created) {
    std::vector<std::string> result;
    std::size_t next = 0;
    auto handle = [&](std::size_t k) {
        if (k < created.size() && created[k]) {
            result.push_back(request.missing[k].path);
        }
    };
    for (std::size_t i = 0; i < request.paths.size(); ++i) {
        while (next < request.missing.size() && request.missing[next].position <= i) {
            handle(next);
            ++next;
        }
        result.push_back(request.paths[i]);
    }
    while (next < request.missing.size()) {
        handle(next);
        ++next;
    }
    return result;
}

} // namespace vermilion
