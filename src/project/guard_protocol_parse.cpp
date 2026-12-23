// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The guard's messages checked as they arrive: the calls on the guard's side, and the signals and
// the answers on the IDE's side.

#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <optional>
#include <string_view>

#include "project/guard_protocol.h"
#include "project/guard_protocol_rules.h"

namespace vermilion {

namespace {

// The index of `name` in `rules`, or nothing.
template <std::size_t N>
std::optional<std::size_t> rule_of(const GuardMessageRule (&rules)[N], std::string_view name) {
    for (std::size_t i = 0; i < N; ++i) {
        if (name == rules[i].name) {
            return i;
        }
    }
    return std::nullopt;
}

std::string text_at(GVariant* tuple, gsize index) {
    GuardVariant child(g_variant_get_child_value(tuple, index));
    gsize size = 0;
    const char* value = g_variant_get_string(child.get(), &size);
    return std::string(value, size);
}

// The value of `key` in the a{sv} `dictionary`, when it is there with the type `type`.
GuardVariant lookup(GVariant* dictionary, const char* key, const char* type) {
    return GuardVariant(g_variant_lookup_value(dictionary, key, G_VARIANT_TYPE(type)));
}

bool read_text(GVariant* dictionary, const char* key, std::string& out) {
    const GuardVariant value = lookup(dictionary, key, "s");
    if (value) {
        gsize size = 0;
        const char* text = g_variant_get_string(value.get(), &size);
        out.assign(text, size);
    }
    return value != nullptr;
}

bool read_bytes(GVariant* dictionary, const char* key, std::string& out) {
    const GuardVariant value = lookup(dictionary, key, "ay");
    if (value) {
        gsize size = 0;
        const auto* data =
            static_cast<const char*>(g_variant_get_fixed_array(value.get(), &size, 1));
        out.assign(data != nullptr ? data : "", size);
    }
    return value != nullptr;
}

template <typename T>
bool read_number(GVariant* dictionary, const char* key, const char* type, T& out) {
    const GuardVariant value = lookup(dictionary, key, type);
    if (value) {
        out = static_cast<T>(*type == 'u' ? g_variant_get_uint32(value.get())
                                          : g_variant_get_uint64(value.get()));
    }
    return value != nullptr;
}

std::string missing(const char* key, const char* type) {
    return std::string("its key ") + key + " is missing or not of type " + type;
}

Result<GuardCall> refused(GuardMethod method, const std::string& reason) {
    return Result<GuardCall>::err(Error{guard_call_refusal(method, reason)});
}

Status read_ide(GVariant* dictionary, GuardIde& ide) {
    const auto wrong = [](const char* key, const char* type) {
        return Status::err(Error{guard_call_refusal(GuardMethod::Register, missing(key, type))});
    };
    if (!read_number(dictionary, "pid", "u", ide.pid)) {
        return wrong("pid", "u");
    }
    for (const auto& [key, value] : guard_ide_texts(ide)) {
        if (!read_text(dictionary, key, *value)) {
            return wrong(key, "s");
        }
    }
    for (const auto& [key, value] : guard_ide_folders(ide)) {
        if (!read_bytes(dictionary, key, *value)) {
            return wrong(key, "ay");
        }
    }
    if (!read_bytes(dictionary, "maps", ide.maps)) {
        return wrong("maps", "ay");
    }
    const GuardVariant notice = lookup(dictionary, "kde_idle_notice", "b");
    ide.kde_idle_notice = notice && g_variant_get_boolean(notice.get()) != FALSE;
    return check_guard_ide(ide);
}

Status read_container(GVariant* dictionary, GuardContainer& c) {
    const auto wrong = [](const char* key, const char* type) {
        return Status::err(
            Error{guard_call_refusal(GuardMethod::ContainerOpened, missing(key, type))});
    };
    const std::pair<const char*, std::string*> paths[] = {{"file", &c.file}, {"mount", &c.mount}};
    for (const auto& [key, value] : paths) {
        if (!read_bytes(dictionary, key, *value)) {
            return wrong(key, "ay");
        }
    }
    const std::pair<const char*, std::uint64_t*> numbers[] = {{"device", &c.device},
                                                              {"inode", &c.inode}};
    for (const auto& [key, value] : numbers) {
        if (!read_number(dictionary, key, "t", *value)) {
            return wrong(key, "t");
        }
    }
    const std::pair<const char*, std::string*> objects[] = {
        {"loop", &c.loop}, {"cleartext", &c.cleartext}, {"filesystem", &c.filesystem}};
    for (const auto& [key, value] : objects) {
        const GuardVariant object = lookup(dictionary, key, "o");
        if (!object) {
            return wrong(key, "o");
        }
        *value = g_variant_get_string(object.get(), nullptr);
    }
    const std::pair<const char*, std::string*> texts[] = {{"digits", &c.digits},
                                                          {"fs_uuid", &c.fs_uuid}};
    for (const auto& [key, value] : texts) {
        if (!read_text(dictionary, key, *value)) {
            return wrong(key, "s");
        }
    }
    return check_guard_container(c);
}

// Whether the descriptor `fd` of this process is an anonymous pipe's: its /proc/self/fd link reads
// "pipe:[INODE]". A named FIFO, which could lie on the drive or on a FUSE file system that does
// not answer, reads as its path; reading the link asks no file system, as fstat() would.
bool is_anonymous_pipe(int fd) {
    char target[32] = {};
    const std::string link = "/proc/self/fd/" + std::to_string(fd);
    const ssize_t length = ::readlink(link.c_str(), target, sizeof target);
    return length > 0 &&
           std::string_view(target, static_cast<std::size_t>(length)).substr(0, 6) == "pipe:[";
}

// Register's two descriptors, copied out of `fds`: the crash pipe's read end, the executable.
Status read_descriptors(GUnixFDList* fds, GuardCall& call) {
    const int count = fds != nullptr ? g_unix_fd_list_get_length(fds) : 0;
    if (count != 2) {
        return Status::err(Error{guard_call_refusal(
            GuardMethod::Register, "it carries " + std::to_string(count) + " descriptors, not 2")});
    }
    const gint* received = g_unix_fd_list_peek_fds(fds, nullptr);
    call.crash_pipe = GuardFd(::fcntl(received[0], F_DUPFD_CLOEXEC, 0));
    int failure = errno;
    if (call.crash_pipe.get() >= 0) {
        call.executable = GuardFd(::fcntl(received[1], F_DUPFD_CLOEXEC, 0));
        failure = errno;
    }
    if (call.crash_pipe.get() < 0 || call.executable.get() < 0) {
        return Status::err(Error{guard_call_refusal(
            GuardMethod::Register,
            std::string("its descriptors could not be copied: ") + g_strerror(failure))});
    }
    const int pipe = call.crash_pipe.get();
    if (!is_anonymous_pipe(pipe) || (::fcntl(pipe, F_GETFL) & O_ACCMODE) != O_RDONLY) {
        return Status::err(Error{guard_call_refusal(
            GuardMethod::Register, "its first descriptor is not the read end of a pipe")});
    }
    return ok_status();
}

Result<GuardSignal> signal_refused(GuardSignalKind kind, const std::string& reason) {
    return Result<GuardSignal>::err(Error{std::string("Refused the guard's signal ") +
                                          guard_signal_name(kind) + ": " + reason});
}

template <typename T>
Result<T> answer_refused(GuardMethod method, const std::string& reason) {
    return Result<T>::err(Error{std::string("Refused the guard's answer to ") +
                                guard_method_name(method) + ": " + reason});
}

} // namespace

Result<GuardCall> parse_guard_call(std::string_view method, GVariant* arguments, GUnixFDList* fds) {
    const std::optional<std::size_t> index = rule_of(kGuardMethods, method);
    if (!index) {
        return Result<GuardCall>::err(
            Error{"Refused a call to the guard: it is not one of the guard's methods"});
    }
    GuardCall call;
    call.method = static_cast<GuardMethod>(*index);
    const char* type = kGuardMethods[*index].type;
    if (arguments == nullptr || !g_variant_is_of_type(arguments, G_VARIANT_TYPE(type))) {
        return refused(call.method, std::string("its arguments are not of type ") + type);
    }
    if (g_variant_get_size(arguments) > kGuardArgumentsLimit) {
        return refused(call.method, "its arguments are too large");
    }
    if (call.method != GuardMethod::Register && fds != nullptr &&
        g_unix_fd_list_get_length(fds) != 0) {
        return refused(call.method, "it carries descriptors");
    }
    if (call.method != GuardMethod::Register && call.method != GuardMethod::Ping) {
        call.id = text_at(arguments, 0);
        if (!is_guard_id(call.id)) {
            return refused(call.method, kNotId);
        }
    }
    GuardVariant second(
        g_variant_n_children(arguments) > 1 ? g_variant_get_child_value(arguments, 1) : nullptr);
    GuardVariant first(g_variant_n_children(arguments) > 0 ? g_variant_get_child_value(arguments, 0)
                                                           : nullptr);
    for (GVariant* dictionary : {first.get(), second.get()}) {
        if (dictionary != nullptr && g_variant_is_of_type(dictionary, G_VARIANT_TYPE_VARDICT) &&
            g_variant_n_children(dictionary) > kGuardDictionaryEntries) {
            return refused(call.method, "it has more than " +
                                            std::to_string(kGuardDictionaryEntries) + " entries");
        }
    }
    Status status = ok_status();
    if (call.method == GuardMethod::Register) {
        GuardVariant dictionary(g_variant_get_child_value(arguments, 0));
        status = read_ide(dictionary.get(), call.ide);
        if (status) {
            status = read_descriptors(fds, call);
        }
    } else if (call.method == GuardMethod::ContainerOpened) {
        status = read_container(second.get(), call.container);
    } else if (call.method == GuardMethod::ContainerClosed) {
        call.digits = g_variant_get_string(second.get(), nullptr);
        if (!is_guard_digits(call.digits)) {
            return refused(call.method, std::string("its digits") + kNotDigits);
        }
    } else if (call.method == GuardMethod::SetWork) {
        call.running = g_variant_get_boolean(second.get()) != FALSE;
    } else if (call.method == GuardMethod::Answer) {
        call.serial = g_variant_get_uint32(second.get());
    }
    if (!status) {
        return Result<GuardCall>::err(status.error());
    }
    return Result<GuardCall>::ok(std::move(call));
}

Result<GuardSignal> parse_guard_signal(std::string_view name, GVariant* arguments) {
    const std::optional<std::size_t> index = rule_of(kGuardSignals, name);
    if (!index) {
        return Result<GuardSignal>::err(
            Error{"Refused a signal of the guard: it is not one of the guard's signals"});
    }
    GuardSignal signal;
    signal.kind = static_cast<GuardSignalKind>(*index);
    const char* type = kGuardSignals[*index].type;
    if (arguments == nullptr || !g_variant_is_of_type(arguments, G_VARIANT_TYPE(type))) {
        return signal_refused(signal.kind, std::string("its arguments are not of type ") + type);
    }
    signal.id = text_at(arguments, 0);
    if (!is_guard_id(signal.id)) {
        return signal_refused(signal.kind, kNotId);
    }
    if (signal.kind == GuardSignalKind::Countdown) {
        g_variant_get_child(arguments, 1, "u", &signal.seconds);
        GuardVariant names(g_variant_get_child_value(arguments, 2));
        for (gsize i = 0; i < g_variant_n_children(names.get()); ++i) {
            signal.programs.push_back(text_at(names.get(), i));
            if (!is_guard_text(signal.programs.back())) {
                return signal_refused(signal.kind, std::string("a program's name") + kNotText);
            }
        }
    } else if (signal.kind == GuardSignalKind::LockNow) {
        const std::string reason = text_at(arguments, 1);
        std::size_t i = 0;
        while (i < std::size(kGuardReasonNames) && reason != kGuardReasonNames[i]) {
            ++i;
        }
        if (i == std::size(kGuardReasonNames)) {
            return signal_refused(signal.kind, "its reason is not one the IDE knows");
        }
        signal.reason = static_cast<GuardLockReason>(i);
        g_variant_get_child(arguments, 2, "u", &signal.serial);
    } else if (signal.kind == GuardSignalKind::Locked) {
        signal.digits = text_at(arguments, 1);
        gboolean locked = FALSE;
        g_variant_get_child(arguments, 2, "b", &locked);
        signal.locked = locked != FALSE;
        signal.message = text_at(arguments, 3);
        if (!is_guard_digits(signal.digits)) {
            return signal_refused(signal.kind, std::string("its digits") + kNotDigits);
        }
        if (!is_guard_text(signal.message)) {
            return signal_refused(signal.kind, std::string("its message") + kNotText);
        }
    }
    return Result<GuardSignal>::ok(std::move(signal));
}

Result<std::string> parse_register_answer(GVariant* answer) {
    if (answer == nullptr || !g_variant_is_of_type(answer, G_VARIANT_TYPE("(s)"))) {
        return answer_refused<std::string>(GuardMethod::Register, "it is not of type (s)");
    }
    std::string id = text_at(answer, 0);
    if (!is_guard_id(id)) {
        return answer_refused<std::string>(GuardMethod::Register, kNotId);
    }
    return Result<std::string>::ok(std::move(id));
}

Result<std::uint32_t> parse_ping_answer(GVariant* answer) {
    if (answer == nullptr || !g_variant_is_of_type(answer, G_VARIANT_TYPE("(u)"))) {
        return answer_refused<std::uint32_t>(GuardMethod::Ping, "it is not of type (u)");
    }
    std::uint32_t version = 0;
    g_variant_get(answer, "(u)", &version);
    return Result<std::uint32_t>::ok(version);
}

} // namespace vermilion
