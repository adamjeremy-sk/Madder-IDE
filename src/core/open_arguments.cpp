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

PathKind classify_path(const std::string& path) {
    struct stat st;
    if (::stat(path.c_str(), &st) != 0) {
        return errno == ENOENT || errno == ENOTDIR ? PathKind::Missing : PathKind::File;
    }
    return kind_of(st.st_mode);
}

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
    std::string word;
    word.reserve(end - begin);
    for (std::size_t i = begin; i < end; ++i) {
        char c = text[i];
        if (c >= 'A' && c <= 'Z') {
            c = char(c + ('a' - 'A'));
        }
        word.push_back(c);
    }
    if (word.empty() || word == "y" || word == "yes") {
        return Answer::Yes;
    }
    if (word == "n" || word == "no") {
        return Answer::No;
    }
    return Answer::Ask;
}

std::string missing_prompt(const std::string& name) {
    return "'" + name + "' does not exist. Create it? (Y/n)";
}

std::string directory_message(const std::string& name) {
    return name + " is a directory, not a file";
}

std::string not_regular_message(const std::string& name) {
    return name + " is not a regular file";
}

std::string missing_no_terminal_message(const std::string& name) {
    return name + " does not exist";
}

std::string not_local_message(const std::string& name) {
    return "Cannot open " + name + ": only files on this computer can be opened.";
}

OpenRequest make_open_request(const std::vector<ArgumentFile>& arguments,
                              const KernelView& kernel) {
    OpenRequest request;
    std::set<std::string> seen;
    for (const ArgumentFile& argument : arguments) {
        if (!argument.path.has_value()) {
            request.messages.push_back(not_local_message(argument.name));
            continue;
        }
        const std::string& path = *argument.path;
        if (!seen.insert(path).second) {
            continue;
        }
        switch (classify_path(path)) {
        case PathKind::File:
            request.paths.push_back(path);
            break;
        case PathKind::Missing:
            if (encrypted_place(path, kernel)) {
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
