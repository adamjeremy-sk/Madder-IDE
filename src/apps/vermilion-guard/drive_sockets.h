// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The local sockets bound on an open encrypted project's file systems, from the kernel's socket
// diagnostics: a bound socket keeps its file system busy, yet its descriptor names no file there.

#pragma once

#include <sys/types.h>

#include <cstdint>
#include <vector>

#include "core/result.h"

namespace vermilion {

// The inodes of the AF_UNIX sockets bound to a file on a file system on any of `devices`, sorted:
// the inode a descriptor of the socket gives (its /proc/PID/fd/N link reads "socket:[INODE]").
// The kernel's socket diagnostics (NETLINK_SOCK_DIAG, asking for the bound file's device) say
// where each socket is bound as the kernel holds it, so a socket is still found after its file is
// removed and after its file system is unmounted lazily. Only the sockets of this process's network
// namespace are seen. An error, "Could not list the sockets: REASON", when the kernel does not
// answer (a kernel without unix_diag, or a filter of system calls).
Result<std::vector<std::uint64_t>> bound_sockets(const std::vector<dev_t>& devices);

} // namespace vermilion
