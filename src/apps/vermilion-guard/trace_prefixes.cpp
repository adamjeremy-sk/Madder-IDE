// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A drive's URI prefixes made from its mount point, and URIs compared with them as paths.

#include "apps/vermilion-guard/trace_prefixes.h"

#include <glib.h>
#include <unistd.h>

#include <algorithm>
#include <climits>
#include <deque>
#include <functional>
#include <optional>

#include "project/container_name.h"

namespace vermilion {
namespace {

constexpr std::string_view kFileScheme = "file:///";
constexpr std::size_t kLongestUri = 4 * PATH_MAX; // decoded by hand: a path with every byte escaped
constexpr int kMostLinks = 40;                    // as the kernel follows at most (ELOOP)

using PathTest = std::function<bool(std::string_view path)>;

// The components of `path`, empty ones and "." left out (".." kept: the caller takes it).
std::deque<std::string> components(std::string_view path) {
    std::deque<std::string> parts;
    std::size_t start = 0;
    while (start <= path.size()) {
        const std::size_t end = std::min(path.find('/', start), path.size());
        const std::string_view part = path.substr(start, end - start);
        if (!part.empty() && part != ".") {
            parts.emplace_back(part);
        }
        start = end + 1;
    }
    return parts;
}

std::string joined(const std::vector<std::string>& parts) {
    std::string path;
    for (const std::string& part : parts) {
        path += "/" + part;
    }
    return path.empty() ? "/" : path;
}

// `path` made canonical as text: no "//", "." or ".." ("/a/../b" is "/b", never above "/").
std::string canonical_path(std::string_view path) {
    std::vector<std::string> done;
    for (std::string& part : components(path)) {
        if (part != "..") {
            done.push_back(std::move(part));
        } else if (!done.empty()) {
            done.pop_back();
        }
    }
    return joined(done);
}

bool is_this_machine(const char* host) {
    return host == nullptr || host[0] == '\0' || g_ascii_strcasecmp(host, "localhost") == 0 ||
           g_ascii_strcasecmp(host, g_get_host_name()) == 0;
}

// The path of a "file:" URI that g_filename_from_uri() refuses (an escaped slash, a raw "#"): every
// %XX in it decoded, anything else as it is, for this machine or no host; no more than
// kLongestUri bytes. None for another scheme or machine, or a path that is not absolute or holds a
// NUL.
std::optional<std::string> path_by_hand(std::string_view uri) {
    constexpr std::string_view scheme = "file:";
    if (uri.size() > kLongestUri || uri.size() < scheme.size() ||
        g_ascii_strncasecmp(uri.data(), scheme.data(), scheme.size()) != 0) {
        return std::nullopt;
    }
    std::string_view rest = uri.substr(scheme.size());
    if (rest.substr(0, 2) == "//") {
        const std::size_t end = std::min(rest.find('/', 2), rest.size());
        if (!is_this_machine(std::string(rest.substr(2, end - 2)).c_str())) {
            return std::nullopt;
        }
        rest = rest.substr(end);
    }
    std::string path;
    for (std::size_t i = 0; i < rest.size(); ++i) {
        const bool escaped = rest[i] == '%' && i + 2 < rest.size() &&
                             g_ascii_isxdigit(rest[i + 1]) && g_ascii_isxdigit(rest[i + 2]);
        path.push_back(escaped ? static_cast<char>(g_ascii_xdigit_value(rest[i + 1]) * 16 +
                                                   g_ascii_xdigit_value(rest[i + 2]))
                               : rest[i]);
        i += escaped ? 2 : 0;
    }
    if (path.empty() || path.front() != '/' || path.find('\0') != std::string::npos) {
        return std::nullopt;
    }
    return path;
}

// The path `uri` names on this machine as written: decoded by g_filename_from_uri() (escapes in
// either case, any case of "file:"), or by hand when GLib refuses it (S3c-4), then made canonical
// as text. None when neither can decode it, or it names another machine.
std::optional<std::string> written_path(std::string_view uri) {
    const std::string text(uri);
    if (text.find('\0') != std::string::npos) {
        return std::nullopt;
    }
    g_autofree char* host = nullptr;
    g_autofree char* path = g_filename_from_uri(text.c_str(), &host, nullptr);
    if (path == nullptr) {
        const std::optional<std::string> by_hand = path_by_hand(uri);
        return by_hand ? std::optional<std::string>(canonical_path(*by_hand)) : std::nullopt;
    }
    if (path[0] != '/' || !is_this_machine(host)) {
        return std::nullopt;
    }
    return canonical_path(path);
}

// Whether `path` is `folder` or under it, by whole components (both canonical, `folder` not "/").
bool path_is_under(std::string_view path, std::string_view folder) {
    return path.substr(0, folder.size()) == folder &&
           (path.size() == folder.size() || path[folder.size()] == '/');
}

// Whether readlink() may look at `path`: it is one of `roots`, under one, or leads to one.
bool may_look(std::string_view path, const std::vector<std::string>& roots) {
    return std::any_of(roots.begin(), roots.end(), [&](const std::string& root) {
        return path_is_under(path, root) || path_is_under(root, path);
    });
}

// The places the person's home `home` is at: as written, and by each name its links give it on the
// way to its real one (/home/ada, then /var/home/ada where /home is a link, as on Fedora's atomic
// desktops). None when it is no absolute path or "/". It is the person's own: looking at it can
// wait only where everything of theirs would.
std::vector<std::string> home_roots(const std::string& home) {
    std::vector<std::string> roots;
    std::string at = home.empty() || home.front() != '/' ? "/" : canonical_path(home);
    while (at != "/" && static_cast<int>(roots.size()) <= kMostLinks &&
           std::find(roots.begin(), roots.end(), at) == roots.end()) {
        roots.push_back(at);
        std::string done; // the components before the first link
        const std::deque<std::string> parts = components(at);
        for (std::size_t i = 0; i < parts.size(); ++i) {
            const std::string now = done + "/" + parts[i];
            char target[PATH_MAX];
            const ssize_t length = readlink(now.c_str(), target, sizeof target);
            if (length <= 0 || length >= static_cast<ssize_t>(sizeof target)) {
                done = now;
                continue;
            }
            std::string next = (target[0] == '/' ? "" : done + "/") + std::string(target, length);
            for (std::size_t rest = i + 1; rest < parts.size(); ++rest) {
                next += "/" + parts[rest];
            }
            at = canonical_path(next);
            break;
        }
    }
    return roots;
}

// Whether `holds` is true of `path` (canonical_path()) with its links resolved one component at a
// time with readlink(): a link's text is followed whether or not its target is there (a link to a
// drive that is no longer mounted still names it), a relative one from the link's folder, at most
// kMostLinks in all (then the rest is taken as written). Only components that may_look() at with
// `roots` are looked at; the others are taken as written. `holds` is asked after each component,
// and once it is true with no ".." left to take, nothing further is looked at (the files on a
// drive are not).
bool resolves_into(const std::string& path, const PathTest& holds,
                   const std::vector<std::string>& roots) {
    std::deque<std::string> todo = components(path);
    std::vector<std::string> done;
    int links = 0;
    while (!todo.empty()) {
        std::string part = std::move(todo.front());
        todo.pop_front();
        if (part == "..") {
            if (!done.empty()) {
                done.pop_back();
            }
            continue;
        }
        done.push_back(std::move(part));
        const std::string now = joined(done);
        if (holds(now) && std::find(todo.begin(), todo.end(), "..") == todo.end()) {
            return true;
        }
        char target[PATH_MAX];
        const ssize_t length = links < kMostLinks && may_look(now, roots)
                                   ? readlink(now.c_str(), target, sizeof target)
                                   : -1;
        if (length <= 0 || length >= static_cast<ssize_t>(sizeof target)) {
            continue; // not a link, not looked at or not readable: the component as written
        }
        ++links;
        done.pop_back();
        if (target[0] == '/') {
            done.clear();
        }
        std::deque<std::string> more = components(std::string_view(target, length));
        todo.insert(todo.begin(), more.begin(), more.end());
    }
    return holds(joined(done));
}

// Whether `path` is under a folder udisks named after `folder`'s last component, a container's
// digits, followed by one or more decimal digits.
bool path_is_under_numbered(std::string_view path, std::string_view folder) {
    const std::string_view digits = folder.substr(folder.rfind('/') + 1);
    if (!is_container_digits(digits) || path.substr(0, folder.size()) != folder) {
        return false;
    }
    std::size_t end = folder.size();
    while (end < path.size() && g_ascii_isdigit(path[end])) {
        ++end;
    }
    return end > folder.size() && (end == path.size() || path[end] == '/');
}

enum class Rule { Folder, Numbered, Either };

bool rule_holds(Rule rule, std::string_view path, std::string_view folder) {
    return (rule != Rule::Numbered && path_is_under(path, folder)) ||
           (rule != Rule::Folder && path_is_under_numbered(path, folder));
}

// A prefix of the form drive_uri_prefix() makes: its text without the last "/", and its path.
struct PrefixFolder {
    std::string_view text;
    std::string path;
};

std::optional<PrefixFolder> prefix_folder(std::string_view prefix) {
    if (prefix.size() <= kFileScheme.size() ||
        prefix.substr(0, kFileScheme.size()) != kFileScheme || prefix.back() != '/') {
        return std::nullopt;
    }
    std::optional<std::string> path = written_path(prefix);
    if (!path || *path == "/") {
        return std::nullopt; // the root would name every file
    }
    return PrefixFolder{prefix.substr(0, prefix.size() - 1), std::move(*path)};
}

bool under(std::string_view uri, const std::vector<std::string_view>& prefixes, Rule rule,
           const std::string& home) {
    std::vector<PrefixFolder> folders;
    std::vector<std::string> roots = home_roots(home); // where a link into a drive lives (C1-11)
    for (const std::string_view prefix : prefixes) {
        if (std::optional<PrefixFolder> folder = prefix_folder(prefix)) {
            g_autofree char* base = g_path_get_dirname(folder->path.c_str());
            roots.push_back(std::string(base) != "/" ? base : folder->path);
            folders.push_back(std::move(*folder));
        }
    }
    const std::optional<std::string> written = written_path(uri);
    if (!written) {
        // Not a URI that names a path here: compared as text.
        return std::any_of(folders.begin(), folders.end(), [&](const PrefixFolder& folder) {
            return rule_holds(rule, uri, folder.text);
        });
    }
    const PathTest holds = [&](std::string_view path) {
        return std::any_of(folders.begin(), folders.end(), [&](const PrefixFolder& folder) {
            return rule_holds(rule, path, folder.path);
        });
    };
    return !folders.empty() && (holds(*written) || resolves_into(*written, holds, roots));
}

} // namespace

std::string drive_uri_prefix(const std::string& mount_point) {
    g_autofree char* uri = g_filename_to_uri(mount_point.c_str(), nullptr, nullptr);
    if (uri == nullptr) {
        return {};
    }
    std::string prefix(uri);
    if (prefix.back() != '/') {
        prefix.push_back('/');
    }
    return prefix;
}

std::vector<std::string> drive_mount_points(const std::string& user, const std::string& digits) {
    const bool named =
        !user.empty() && user != "." && user != ".." && user.find('/') == std::string::npos;
    if (!named || !is_container_digits(digits)) {
        return {};
    }
    return {"/media/" + user + "/" + digits, "/run/media/" + user + "/" + digits};
}

bool uri_is_under(std::string_view uri, std::string_view prefix, const std::string& home) {
    return under(uri, {prefix}, Rule::Folder, home);
}

bool uri_is_under_numbered(std::string_view uri, std::string_view prefix, const std::string& home) {
    return under(uri, {prefix}, Rule::Numbered, home);
}

bool uri_is_under_any(std::string_view uri, const std::vector<std::string>& prefixes,
                      const std::string& home) {
    return under(uri, std::vector<std::string_view>(prefixes.begin(), prefixes.end()), Rule::Either,
                 home);
}

} // namespace vermilion
