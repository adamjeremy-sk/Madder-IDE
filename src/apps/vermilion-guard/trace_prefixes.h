// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The URI prefixes that name an encrypted project's files in the traces the desktop keeps of them
// (thumbnails, recently used files), and the test of a URI against them.

#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace vermilion {

// The prefix of the URIs of the files on a drive mounted at `mount_point`: its file URI as
// g_filename_to_uri() writes it, which the desktop's programs also use, and "/"
// ("file:///run/media/someone/0f3a7c1e/"). Empty when `mount_point` is not an absolute path.
std::string drive_uri_prefix(const std::string& mount_point);

// The two places udisks mounts the container named by `digits` (container_digits()) for the
// person named `user`: /media/USER/DIGITS (where udisks keeps its mounts under /media) and
// /run/media/USER/DIGITS (elsewhere). The guard cleans the traces of both when it cannot ask where
// the drive was mounted (after a crash and a restart). None when `digits` is not eight lower-case
// hexadecimal digits, or `user` is empty, "." or "..", or holds a "/".
std::vector<std::string> drive_mount_points(const std::string& user, const std::string& digits);

// Whether `uri` names the drive's folder or a file in it, compared as paths by whole components:
// both are decoded by g_filename_from_uri() (escapes in either case; no host, "localhost" or this
// machine's name), or byte by byte when GLib refuses a "file:" URI (a slash written "%2F", S3c-4),
// and made canonical as text (no "//", "." or ".."), and `uri`'s path is the
// prefix's or under it, as written or with its links resolved one component at a time (a link's
// text is followed even when its target is gone, as a link to a drive is after the unmount; a
// path that reaches the drive is not looked at further). Links are looked at only where one into
// a drive lives: in the person's `home`, also by the names its own links give it (/var/home/ada
// where /home is a link, R3-14), and in the drive's mount base (the folder that holds the
// prefix's folder: /media/USER), under them, and in the folders that lead to them (/home, /media);
// elsewhere the path is taken as written, so a file on a network mount that does not answer
// (/net/..., /mnt/nas/...) is never looked at (C1-11). The prefix's path is taken as written (a
// mount point has no links). A URI that cannot be decoded is compared as text. A prefix that is
// not "file:///", something, and "/" (as drive_uri_prefix() makes them), or whose path is "/",
// names nothing, so an empty one never matches every URI.
bool uri_is_under(std::string_view uri, std::string_view prefix, const std::string& home = {});

// Whether `uri` names a folder that udisks named after `prefix`'s last folder when that name was
// taken, or a file in it: when the last folder of `prefix` (as uri_is_under() takes them) is a
// container's eight digits, `uri`'s path (as uri_is_under() makes it) is that folder followed by
// one or more decimal digits ("0f3a7c1e1", "0f3a7c1e12"), then "/" or its end. The whole folder
// name is compared.
bool uri_is_under_numbered(std::string_view uri, std::string_view prefix,
                           const std::string& home = {});

// Whether uri_is_under() or uri_is_under_numbered() holds for `uri` and one of `prefixes`, with
// the person's `home`.
bool uri_is_under_any(std::string_view uri, const std::vector<std::string>& prefixes,
                      const std::string& home);

} // namespace vermilion
