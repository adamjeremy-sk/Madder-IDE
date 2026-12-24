// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// One udisks call made through GDBus, its answer read and its error sorted.

#include "project/udisks_call.h"

#include <string.h>

#include <algorithm>
#include <cstring>
#include <string_view>

#include "project/luks_tool.h"

namespace vermilion {

namespace {

constexpr const char* kService = "org.freedesktop.UDisks2";
constexpr std::size_t kMostTextCharacters = 200;

// udisks' words in `error` without GDBus' prefix: printable ASCII, at most kMostTextCharacters;
// empty when they hold `secret`.
std::string udisks_text(GError* error, std::string_view secret) {
    g_dbus_error_strip_remote_error(error);
    std::string text(error->message);
    if (!secret.empty() && text.find(secret) != std::string::npos) {
        explicit_bzero(text.data(), text.size());
        explicit_bzero(error->message, std::strlen(error->message));
        return {};
    }
    text.resize(std::min(text.size(), kMostTextCharacters));
    for (char& c : text) {
        if (c < 0x20 || c > 0x7e) {
            c = '?';
        }
    }
    return text;
}

// The kind of failure `error` of `method` is, with its reason.
UdisksError sorted(GError* error, const char* method, std::string_view secret) {
    if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_TIMED_OUT)) {
        return {UdisksFailure::TimedOut, kUdisksTimedOutReason};
    }
    g_autofree char* remote = g_dbus_error_get_remote_error(error);
    const std::string name = remote != nullptr ? remote : "";
    if (name.rfind("org.freedesktop.UDisks2.Error.NotAuthorized", 0) == 0) {
        const bool dismissed = name == "org.freedesktop.UDisks2.Error.NotAuthorizedDismissed";
        return {UdisksFailure::NotAuthorized,
                dismissed ? kUdisksDismissedReason : kUdisksNotAuthorizedReason,
                name == "org.freedesktop.UDisks2.Error.NotAuthorizedCanObtain"};
    }
    if (name == "org.freedesktop.UDisks2.Error.DeviceBusy") {
        return {UdisksFailure::Busy, kUdisksBusyReason};
    }
    if (name == "org.freedesktop.DBus.Error.ServiceUnknown" ||
        name == "org.freedesktop.DBus.Error.NameHasNoOwner" ||
        name == "org.freedesktop.DBus.Error.Spawn.ServiceNotFound") {
        return {UdisksFailure::NoUdisks, kNoUdisksReason};
    }
    const std::string text = udisks_text(error, secret);
    const bool failed = name == "org.freedesktop.UDisks2.Error.Failed";
    if (failed && (text.find("Incorrect passphrase") != std::string::npos ||
                   text.find("No key available") != std::string::npos)) {
        return {UdisksFailure::WrongPassword, kLuksWrongKeyReason};
    }
    // udisks refuses a Lock of a device still in use with Failed, never DeviceBusy; libblockdev
    // gives the errno's words in the C locale.
    if (failed && std::string_view(method) == "Lock" &&
        text.find("Device or resource busy") != std::string::npos) {
        return {UdisksFailure::Busy, kUdisksBusyReason};
    }
    return {UdisksFailure::Other,
            std::string("udisks' ") + method + " failed" + (text.empty() ? "" : ": " + text)};
}

} // namespace

GVariant* udisks_options(std::initializer_list<std::pair<const char*, GVariant*>> extra,
                         bool may_ask) {
    GVariantBuilder builder;
    g_variant_builder_init(&builder, G_VARIANT_TYPE_VARDICT);
    if (!may_ask) {
        g_variant_builder_add(&builder, "{sv}", "auth.no_user_interaction",
                              g_variant_new_boolean(TRUE));
    }
    for (const auto& [name, value] : extra) {
        g_variant_builder_add(&builder, "{sv}", name, value);
    }
    return g_variant_builder_end(&builder);
}

GVariant* udisks_secret(std::string_view secret) {
    if (!g_utf8_validate_len(secret.data(), secret.size(), nullptr)) {
        return nullptr;
    }
    std::string copy(secret);
    GVariant* value = g_variant_new_string(copy.c_str());
    explicit_bzero(copy.data(), copy.size());
    return value;
}

UdisksReply udisks_call(const UdisksBus& bus, const std::string& object, const char* interface,
                        const char* method, GVariant* parameters, const char* reply_type, int fd,
                        std::string_view secret) {
    g_autoptr(GError) error = nullptr;
    g_autoptr(GUnixFDList) fds = fd >= 0 ? g_unix_fd_list_new() : nullptr;
    if (fds != nullptr && g_unix_fd_list_append(fds, fd, &error) < 0) {
        g_variant_unref(g_variant_ref_sink(parameters));
        return UdisksReply{nullptr, sorted(error, method, secret)};
    }
    GVariant* value = g_dbus_connection_call_with_unix_fd_list_sync(
        bus.connection, kService, object.c_str(), interface, method, parameters,
        G_VARIANT_TYPE(reply_type), G_DBUS_CALL_FLAGS_NONE, bus.timeout_ms, fds, nullptr, nullptr,
        &error);
    if (value == nullptr) {
        return UdisksReply{nullptr, sorted(error, method, secret)};
    }
    return UdisksReply{UdisksVariant(value), {}};
}

UdisksReply udisks_property(const UdisksBus& bus, const std::string& object, const char* interface,
                            const char* name, const char* type) {
    UdisksReply reply = udisks_call(bus, object, "org.freedesktop.DBus.Properties", "Get",
                                    g_variant_new("(ss)", interface, name), "(v)");
    if (reply.value) {
        UdisksVariant value(g_variant_get_child_value(reply.value.get(), 0));
        reply.value.reset(g_variant_get_variant(value.get()));
        if (!g_variant_is_of_type(reply.value.get(), G_VARIANT_TYPE(type))) {
            return UdisksReply{nullptr, {UdisksFailure::Other, kUdisksAnswerReason}};
        }
    }
    return reply;
}

UdisksReply udisks_managed_objects(const UdisksBus& bus) {
    UdisksReply reply =
        udisks_call(bus, "/org/freedesktop/UDisks2", "org.freedesktop.DBus.ObjectManager",
                    "GetManagedObjects", nullptr, "(a{oa{sa{sv}}})");
    if (reply.value) {
        reply.value.reset(g_variant_get_child_value(reply.value.get(), 0));
    }
    return reply;
}

std::optional<std::string> udisks_path(GVariant* bytes) {
    gsize size = 0;
    const auto* data = static_cast<const char*>(g_variant_get_fixed_array(bytes, &size, 1));
    if (size == 0 || data[size - 1] != '\0' || std::memchr(data, '\0', size - 1) != nullptr) {
        return std::nullopt;
    }
    return std::string(data, size - 1);
}

} // namespace vermilion
