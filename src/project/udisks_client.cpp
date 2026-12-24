// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The udisks calls, properties and lookups, each made through udisks_call.

#include "project/udisks_client.h"

#include <algorithm>
#include <functional>

#include "project/container_name.h"
#include "project/udisks_call.h"

namespace vermilion {

namespace {

constexpr const char* kManager = "/org/freedesktop/UDisks2/Manager";
constexpr const char* kManagerInterface = "org.freedesktop.UDisks2.Manager";
constexpr const char* kBlock = "org.freedesktop.UDisks2.Block";
constexpr const char* kLoop = "org.freedesktop.UDisks2.Loop";
constexpr const char* kEncrypted = "org.freedesktop.UDisks2.Encrypted";
constexpr const char* kFilesystem = "org.freedesktop.UDisks2.Filesystem";

UdisksStatus done(const UdisksReply& reply) {
    if (!reply.value) {
        return reply.error;
    }
    return Unit{};
}

// The string or object path that is the first of `reply`'s values.
UdisksResult<std::string> first_string(const UdisksReply& reply) {
    if (!reply.value) {
        return reply.error;
    }
    UdisksVariant value(g_variant_get_child_value(reply.value.get(), 0));
    return std::string(g_variant_get_string(value.get(), nullptr));
}

UdisksResult<std::string> path_property(const UdisksReply& reply) {
    if (!reply.value) {
        return reply.error;
    }
    std::optional<std::string> path = udisks_path(reply.value.get());
    if (!path) {
        return UdisksError{UdisksFailure::Other, kUdisksAnswerReason};
    }
    return *path;
}

// The objects, among all of udisks', whose property `name` of `interface` is of `type` and
// `matches`.
UdisksResult<std::vector<std::string>>
objects_where(const UdisksBus& bus, const char* interface, const char* name, const char* type,
              const std::function<bool(GVariant*)>& matches) {
    const UdisksReply reply = udisks_managed_objects(bus);
    if (!reply.value) {
        return reply.error;
    }
    std::vector<std::string> found;
    GVariant* objects = reply.value.get();
    GVariantIter iter;
    g_variant_iter_init(&iter, objects);
    const char* object = nullptr;
    GVariant* interfaces = nullptr;
    while (g_variant_iter_next(&iter, "{&o@a{sa{sv}}}", &object, &interfaces)) {
        UdisksVariant held(interfaces);
        UdisksVariant properties(
            g_variant_lookup_value(interfaces, interface, G_VARIANT_TYPE_VARDICT));
        UdisksVariant value(
            properties ? g_variant_lookup_value(properties.get(), name, G_VARIANT_TYPE(type))
                       : nullptr);
        if (value && matches(value.get())) {
            found.emplace_back(object);
        }
    }
    return found;
}

} // namespace

bool dbus_debug_prints_messages(const char* value) {
    // GLib's own keys (gdbusprivate.c), so "all" and the keys taken out of it read as GLib reads
    // them; "help" alone would only print the keys.
    static const GDebugKey keys[] = {{"authentication", 1}, {"transport", 2}, {"message", 4},
                                     {"payload", 8},        {"call", 16},     {"signal", 32},
                                     {"incoming", 64},      {"return", 128},  {"emission", 256},
                                     {"address", 512},      {"proxy", 1024}};
    return value != nullptr && g_ascii_strcasecmp(value, "help") != 0 &&
           (g_parse_debug_string(value, keys, G_N_ELEMENTS(keys)) & (4 | 8)) != 0;
}

void UdisksClient::Unref::operator()(GDBusConnection* connection) const {
    g_object_unref(connection);
}

UdisksClient::UdisksClient(GDBusConnection* connection, int timeout_ms)
    : connection_(G_DBUS_CONNECTION(g_object_ref(connection))), timeout_ms_(timeout_ms) {}

UdisksClient UdisksClient::with_timeout(int timeout_ms) const {
    return UdisksClient(connection_.get(), timeout_ms);
}

UdisksResult<UdisksClient> UdisksClient::system(const std::vector<std::string>& sockets) {
    const auto found = std::find_if(sockets.begin(), sockets.end(), [](const std::string& socket) {
        return g_file_test(socket.c_str(), G_FILE_TEST_EXISTS);
    });
    g_autofree char* escaped =
        found == sockets.end() ? nullptr : g_dbus_address_escape_value(found->c_str());
    const std::string address = escaped == nullptr ? "" : std::string("unix:path=") + escaped;
    g_autoptr(GDBusConnection) bus =
        address.empty()
            ? nullptr
            : g_dbus_connection_new_for_address_sync(
                  address.c_str(),
                  static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                                    G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
                  nullptr, nullptr, nullptr);
    if (bus == nullptr) {
        return UdisksError{UdisksFailure::NoUdisks, kNoUdisksReason};
    }
    return UdisksResult<UdisksClient>(UdisksClient(bus));
}

UdisksResult<std::string> UdisksClient::loop_setup(int fd) const {
    const auto attach = [fd](const UdisksBus& on, bool may_ask) {
        // No partition scan: the kernel's Atari parser has no magic number, and the header's
        // checksum can be made to hold a table it accepts (review 1, finding 1).
        GVariant* options =
            udisks_options({{"no-part-scan", g_variant_new_boolean(TRUE)}}, may_ask);
        return first_string(udisks_call(on, kManager, kManagerInterface, "LoopSetup",
                                        g_variant_new("(h@a{sv})", 0, options), "(o)", fd));
    };
    UdisksResult<std::string> loop = attach(bus(), false);
    if (loop || !loop.error().can_ask) {
        return loop;
    }
    UdisksBus patient = bus();
    patient.timeout_ms = std::max(patient.timeout_ms, kUdisksQuestionMs);
    return attach(patient, true);
}

UdisksResult<std::string> UdisksClient::unlock(const std::string& encrypted,
                                               std::string_view passphrase) const {
    GVariant* secret = udisks_secret(passphrase);
    if (secret == nullptr) {
        return UdisksError{UdisksFailure::Other, kUdisksTextReason};
    }
    return first_string(udisks_call(bus(), encrypted, kEncrypted, "Unlock",
                                    g_variant_new("(@s@a{sv})", secret, udisks_options()), "(o)",
                                    -1, passphrase));
}

UdisksStatus UdisksClient::set_label(const std::string& filesystem,
                                     const std::string& label) const {
    return done(udisks_call(bus(), filesystem, kFilesystem, "SetLabel",
                            g_variant_new("(s@a{sv})", label.c_str(), udisks_options()), "()"));
}

UdisksResult<std::string> UdisksClient::mount(const std::string& filesystem) const {
    return first_string(udisks_call(bus(), filesystem, kFilesystem, "Mount",
                                    g_variant_new("(@a{sv})", udisks_options()), "(s)"));
}

UdisksStatus UdisksClient::unmount(const std::string& filesystem) const {
    return done(udisks_call(bus(), filesystem, kFilesystem, "Unmount",
                            g_variant_new("(@a{sv})", udisks_options()), "()"));
}

UdisksStatus UdisksClient::lock(const std::string& encrypted) const {
    return done(udisks_call(bus(), encrypted, kEncrypted, "Lock",
                            g_variant_new("(@a{sv})", udisks_options()), "()"));
}

UdisksStatus UdisksClient::delete_loop(const std::string& loop) const {
    return done(udisks_call(bus(), loop, kLoop, "Delete",
                            g_variant_new("(@a{sv})", udisks_options()), "()"));
}

UdisksStatus UdisksClient::set_autoclear(const std::string& loop, bool value) const {
    return done(udisks_call(bus(), loop, kLoop, "SetAutoclear",
                            g_variant_new("(b@a{sv})", value, udisks_options()), "()"));
}

UdisksStatus UdisksClient::format_ext4(const std::string& block, const std::string& label,
                                       const std::string& uuid) const {
    GVariant* extra = udisks_options({{"take-ownership", g_variant_new_boolean(TRUE)},
                                      {"label", g_variant_new_string(label.c_str())},
                                      {"uuid", g_variant_new_string(uuid.c_str())}});
    return done(udisks_call(bus(), block, kBlock, "Format",
                            g_variant_new("(s@a{sv})", "ext4", extra), "()"));
}

UdisksStatus UdisksClient::resize_encrypted(const std::string& encrypted, std::uint64_t size,
                                            std::string_view passphrase) const {
    GVariant* secret = udisks_secret(passphrase);
    if (secret == nullptr) {
        return UdisksError{UdisksFailure::Other, kUdisksTextReason};
    }
    return done(udisks_call(bus(), encrypted, kEncrypted, "Resize",
                            g_variant_new("(t@a{sv})", static_cast<guint64>(size),
                                          udisks_options({{"passphrase", secret}})),
                            "()", -1, passphrase));
}

UdisksStatus UdisksClient::resize_filesystem(const std::string& filesystem,
                                             std::uint64_t size) const {
    return done(udisks_call(
        bus(), filesystem, kFilesystem, "Resize",
        g_variant_new("(t@a{sv})", static_cast<guint64>(size), udisks_options()), "()"));
}

UdisksResult<std::string> UdisksClient::id_type(const std::string& block) const {
    const UdisksReply reply = udisks_property(bus(), block, kBlock, "IdType", "s");
    if (!reply.value) {
        return reply.error;
    }
    return std::string(g_variant_get_string(reply.value.get(), nullptr));
}

UdisksResult<std::string> UdisksClient::id_uuid(const std::string& block) const {
    const UdisksReply reply = udisks_property(bus(), block, kBlock, "IdUUID", "s");
    if (!reply.value) {
        return reply.error;
    }
    return std::string(g_variant_get_string(reply.value.get(), nullptr));
}

UdisksResult<dev_t> UdisksClient::device_number(const std::string& block) const {
    const UdisksReply reply = udisks_property(bus(), block, kBlock, "DeviceNumber", "t");
    if (!reply.value) {
        return reply.error;
    }
    return static_cast<dev_t>(g_variant_get_uint64(reply.value.get()));
}

UdisksResult<std::string> UdisksClient::device(const std::string& block) const {
    return path_property(udisks_property(bus(), block, kBlock, "Device", "ay"));
}

UdisksResult<std::string> UdisksClient::backing_file(const std::string& loop) const {
    return path_property(udisks_property(bus(), loop, kLoop, "BackingFile", "ay"));
}

UdisksResult<std::vector<std::string>> UdisksClient::mount_points(const std::string& block) const {
    // From all objects, not a property read: udisks answers a read of a Filesystem property of a
    // block without that interface with an error (pass 3, L1).
    const UdisksReply reply = udisks_managed_objects(bus());
    if (!reply.value) {
        return reply.error;
    }
    UdisksVariant interfaces(
        g_variant_lookup_value(reply.value.get(), block.c_str(), G_VARIANT_TYPE("a{sa{sv}}")));
    UdisksVariant properties(
        interfaces ? g_variant_lookup_value(interfaces.get(), kFilesystem, G_VARIANT_TYPE_VARDICT)
                   : nullptr);
    if (!properties) {
        return std::vector<std::string>();
    }
    UdisksVariant all(
        g_variant_lookup_value(properties.get(), "MountPoints", G_VARIANT_TYPE("aay")));
    if (!all) {
        return UdisksError{UdisksFailure::Other, kUdisksAnswerReason};
    }
    std::vector<std::string> points;
    for (gsize i = 0; i < g_variant_n_children(all.get()); ++i) {
        UdisksVariant bytes(g_variant_get_child_value(all.get(), i));
        std::optional<std::string> point = udisks_path(bytes.get());
        if (!point) {
            return UdisksError{UdisksFailure::Other, kUdisksAnswerReason};
        }
        points.push_back(*point);
    }
    return points;
}

UdisksResult<std::vector<std::string>>
UdisksClient::loops_with_backing_file(const std::string& path) const {
    return objects_where(bus(), kLoop, "BackingFile", "ay", [&](GVariant* value) {
        const std::optional<std::string> backing = udisks_path(value);
        return backing && *backing == path;
    });
}

UdisksResult<std::optional<std::string>>
UdisksClient::cleartext_of(const std::string& encrypted) const {
    UdisksResult<std::vector<std::string>> found =
        objects_where(bus(), kBlock, "CryptoBackingDevice", "o", [&](GVariant* value) {
            return encrypted == g_variant_get_string(value, nullptr);
        });
    if (!found) {
        return found.error();
    }
    if (found.value().empty()) {
        return std::optional<std::string>();
    }
    return std::optional<std::string>(found.value().front());
}

UdisksResult<std::string> UdisksClient::container_uuid(const std::string& encrypted,
                                                       const std::string& cleartext) const {
    const UdisksResult<std::string> luks = id_uuid(encrypted);
    const UdisksResult<std::string> system = luks ? id_uuid(cleartext) : luks;
    if (!system) {
        return system.error();
    }
    const std::string own = container_fs_uuid(luks.value());
    return !own.empty() && system.value() == own ? luks.value() : std::string();
}

UdisksResult<std::vector<std::string>>
UdisksClient::unlocked_containers(const std::string& digits) const {
    const UdisksResult<std::vector<std::string>> named =
        objects_where(bus(), kBlock, "IdUUID", "s", [&digits](GVariant* value) {
            return container_digits(g_variant_get_string(value, nullptr)) == digits;
        });
    if (!named) {
        return named.error();
    }
    std::vector<std::string> found;
    for (const std::string& block : named.value()) {
        const UdisksResult<std::optional<std::string>> cleartext = cleartext_of(block);
        if (!cleartext) {
            return cleartext.error();
        }
        const UdisksResult<std::string> uuid = cleartext.value()
                                                   ? container_uuid(block, *cleartext.value())
                                                   : UdisksResult<std::string>(std::string());
        if (!uuid) {
            const UdisksResult<bool> there = lists(*cleartext.value());
            if (there && !there.value()) {
                continue; // locked just now
            }
            return uuid.error();
        }
        if (!uuid.value().empty()) {
            found.push_back(block);
        }
    }
    return found;
}

} // namespace vermilion
