// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The sockets bound on a drive, asked of the kernel in one dump of its AF_UNIX sockets with the
// device of each one's bound file.

#include "apps/vermilion-guard/drive_sockets.h"

#include <glib.h>
#include <linux/netlink.h>
#include <linux/sock_diag.h>
#include <linux/unix_diag.h>
#include <sys/socket.h>
#include <sys/sysmacros.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <string>

#include "project/guard_protocol.h"

namespace vermilion {
namespace {

using Inodes = std::vector<std::uint64_t>;

// The number of this process's one request, which every answer to it carries.
constexpr std::uint32_t kRequestNumber = 1;
// The largest answer the kernel makes for a dump (netlink caps it at 32 KiB).
constexpr std::size_t kAnswerLimit = 32768;

// The request: every AF_UNIX socket in any state, with the device of its bound file.
struct Request {
    nlmsghdr header;
    unix_diag_req ask;
};

// The device of a bound file as the diagnostics give it, in the kernel's own form: 12 bits of
// major number above 20 bits of minor number.
dev_t device_of(std::uint32_t kernel) {
    return makedev(kernel >> 20, kernel & 0xfffffu);
}

// The socket's inode into `inodes` when the answer `message` (`length` bytes, its header
// included) is of a socket bound to a file on one of `devices`.
void note_socket(const char* message, std::size_t length, const std::vector<dev_t>& devices,
                 Inodes& inodes) {
    const std::size_t first = NLMSG_HDRLEN + NLMSG_ALIGN(sizeof(unix_diag_msg));
    unix_diag_msg socket{};
    if (length < first) {
        return;
    }
    std::memcpy(&socket, message + NLMSG_HDRLEN, sizeof socket);
    for (std::size_t at = first; at + sizeof(nlattr) <= length;) {
        nlattr attribute{};
        std::memcpy(&attribute, message + at, sizeof attribute);
        if (attribute.nla_len < sizeof attribute || attribute.nla_len > length - at) {
            return;
        }
        if (attribute.nla_type == UNIX_DIAG_VFS &&
            attribute.nla_len >= NLA_HDRLEN + sizeof(unix_diag_vfs)) {
            unix_diag_vfs file{};
            std::memcpy(&file, message + at + NLA_HDRLEN, sizeof file);
            const dev_t device = device_of(file.udiag_vfs_dev);
            if (std::find(devices.begin(), devices.end(), device) != devices.end()) {
                inodes.push_back(socket.udiag_ino);
            }
            return;
        }
        at += NLA_ALIGN(attribute.nla_len);
    }
}

} // namespace

Result<Inodes> bound_sockets(const std::vector<dev_t>& devices) {
    const auto failed = [](const char* reason) {
        return Result<Inodes>::err({std::string("Could not list the sockets: ") + reason});
    };
    const GuardFd diagnostics(::socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_SOCK_DIAG));
    Request request{};
    request.header.nlmsg_len = sizeof request;
    request.header.nlmsg_type = SOCK_DIAG_BY_FAMILY;
    request.header.nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP;
    request.header.nlmsg_seq = kRequestNumber;
    request.ask.sdiag_family = AF_UNIX;
    request.ask.udiag_states = ~0u;
    request.ask.udiag_show = UDIAG_SHOW_VFS;
    sockaddr_nl kernel{};
    kernel.nl_family = AF_NETLINK;
    if (diagnostics.get() < 0 ||
        ::sendto(diagnostics.get(), &request, sizeof request, 0,
                 reinterpret_cast<const sockaddr*>(&kernel), sizeof kernel) < 0) {
        return failed(g_strerror(errno));
    }
    Inodes inodes;
    std::vector<char> answer(kAnswerLimit);
    for (;;) {
        sockaddr_nl sender{};
        socklen_t size = sizeof sender;
        const ssize_t got = ::recvfrom(diagnostics.get(), answer.data(), answer.size(), MSG_TRUNC,
                                       reinterpret_cast<sockaddr*>(&sender), &size);
        if (got < 0 && errno == EINTR) {
            continue;
        }
        if (got <= 0 || static_cast<std::size_t>(got) > answer.size()) {
            return failed(got < 0 ? g_strerror(errno) : "the kernel's answer was not whole");
        }
        // Each message in it, its length checked against what is left; only the kernel's count.
        const std::size_t length = sender.nl_pid == 0 ? static_cast<std::size_t>(got) : 0;
        for (std::size_t at = 0; at + sizeof(nlmsghdr) <= length;) {
            nlmsghdr header{};
            std::memcpy(&header, answer.data() + at, sizeof header);
            if (header.nlmsg_len < sizeof header || header.nlmsg_len > length - at) {
                return failed("the kernel's answer was not whole");
            }
            if (header.nlmsg_seq == kRequestNumber && header.nlmsg_type == NLMSG_DONE) {
                std::sort(inodes.begin(), inodes.end());
                return Result<Inodes>::ok(std::move(inodes));
            }
            if (header.nlmsg_seq == kRequestNumber && header.nlmsg_type == NLMSG_ERROR) {
                nlmsgerr error{};
                const bool whole = header.nlmsg_len >= NLMSG_LENGTH(sizeof error);
                std::memcpy(&error, answer.data() + at + NLMSG_HDRLEN, whole ? sizeof error : 0);
                return failed(g_strerror(whole && error.error < 0 ? -error.error : EPROTO));
            }
            if (header.nlmsg_seq == kRequestNumber && header.nlmsg_type == SOCK_DIAG_BY_FAMILY) {
                note_socket(answer.data() + at, header.nlmsg_len, devices, inodes);
            }
            at += NLMSG_ALIGN(header.nlmsg_len);
        }
    }
}

} // namespace vermilion
