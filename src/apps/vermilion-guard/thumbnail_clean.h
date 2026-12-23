// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The thumbnails the desktop made of an encrypted project's files, deleted at its lock: each one
// carries the full path of the file it shows, in plain text, outside the container.

#pragma once

#include <sys/types.h>

#include <cstddef>
#include <string>
#include <vector>

namespace vermilion {

// The folders of CACHE/thumbnails that hold thumbnails (freedesktop's thumbnail spec 0.9), and the
// folder whose every folder holds the thumbnails a program failed to make.
inline constexpr const char* kThumbnailFolders[] = {"normal", "large", "x-large", "xx-large"};
inline constexpr const char* kFailedThumbnails = "fail";
// The largest thumbnail looked at; it is read whole, since a large colour profile can put the
// texts far in, and some writers put them after the image's data.
inline constexpr off_t kLargestThumbnail = 16 * 1024 * 1024;

// Deletes the thumbnails of files on the drive, and returns how many it deleted. In
// `cache_dir`/thumbnails (the person's XDG_CACHE_HOME; the "thumbnails" folder is followed if it
// is a link, as the programs that write there follow it) it looks in the kThumbnailFolders and in
// every folder of kFailedThumbnails, each opened without following a link: a link is passed over.
// Each regular file of at most kLargestThumbnail bytes there, whatever its name (a writer that
// died before its rename leaves the thumbnail under a temporary name), is opened without following
// a link or waiting (a FIFO or a link is never opened), read whole (png_text()), and it is
// deleted when a Thumb::URI of it is under one of
// `uri_prefixes` (uri_is_under_any(), links looked at only in `home` and the drives' mount
// bases). Anything that cannot be opened, read or deleted is passed over.
// Call it once the drive is unmounted, so that no program makes new thumbnails of it afterwards.
// It reads every thumbnail, which on a large cache on a slow disk takes seconds: run it off the
// main loop.
int clean_thumbnails(const std::string& cache_dir, const std::vector<std::string>& uri_prefixes,
                     const std::string& home);

// The same in the caches of Flatpak programs, which keep thumbnails of their own in
// `home_dir`/.var/app/APP/cache/thumbnails: .var, app, each APP and its cache are opened without
// following a link (a link is passed over). Nothing when `home_dir` is empty.
int clean_app_thumbnails(const std::string& home_dir, const std::vector<std::string>& uri_prefixes);

} // namespace vermilion
