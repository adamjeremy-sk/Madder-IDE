// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The udisks calls only the guard makes: the forced unmount, a loop's owner, the person's loops and
// the file system mounted at a place, each made through udisks_call.

#include "project/udisks_client.h"

#include "project/udisks_call.h"

namespace vermilion {

namespace {

constexpr const char* kBlock = "org.freedesktop.UDisks2.Block";
constexpr const char* kLoop = "org.freedesktop.UDisks2.Loop";
constexpr const char* kFilesystem = "org.freedesktop.UDisks2.Filesystem";

// The property `name` of `interface` in `interfaces` (a{sa{sv}}), when it is of `type`.
UdisksVariant property_in(GVariant* interfaces, const char* interface, const char* name,
                          const char* type) {
    UdisksVariant properties(g_variant_lookup_value(interfaces, interface, G_VARIANT_TYPE_VARDICT));
    return UdisksVariant(properties
                             ? g_variant_lookup_value(properties.get(), name, G_VARIANT_TYPE(type))
                             : nullptr);
}

} // namespace

UdisksStatus UdisksClient::force_unmount(const std::string& filesystem) const {
    GVariant* options = udisks_options({{"force", g_variant_new_boolean(TRUE)}});
    const UdisksReply reply = udisks_call(bus(), filesystem, kFilesystem, "Unmount",
                                          g_variant_new("(@a{sv})", options), "()");
    if (!reply.value) {
        return reply.error;
    }
    return Unit{};
}

UdisksResult<std::map<std::string, std::string>> UdisksClient::cleartexts() const {
    const UdisksReply reply = udisks_managed_objects(bus());
    if (!reply.value) {
        return reply.error;
    }
    std::map<std::string, std::string> found;
    GVariantIter iter;
    g_variant_iter_init(&iter, reply.value.get());
    const char* object = nullptr;
    GVariant* interfaces = nullptr;
    while (g_variant_iter_next(&iter, "{&o@a{sa{sv}}}", &object, &interfaces)) {
        UdisksVariant held(interfaces);
        UdisksVariant backing = property_in(interfaces, kBlock, "CryptoBackingDevice", "o");
        const std::string device =
            backing ? g_variant_get_string(backing.get(), nullptr) : std::string("/");
        if (device != "/") {
            found[device] = object;
        }
    }
    return found;
}

UdisksResult<std::vector<UdisksLoop>> UdisksClient::loops_of_user(uid_t uid) const {
    const UdisksReply reply = udisks_managed_objects(bus());
    if (!reply.value) {
        return reply.error;
    }
    std::vector<UdisksLoop> found;
    GVariantIter iter;
    g_variant_iter_init(&iter, reply.value.get());
    const char* object = nullptr;
    GVariant* interfaces = nullptr;
    while (g_variant_iter_next(&iter, "{&o@a{sa{sv}}}", &object, &interfaces)) {
        UdisksVariant held(interfaces);
        UdisksVariant owner = property_in(interfaces, kLoop, "SetupByUID", "u");
        UdisksVariant backing = property_in(interfaces, kLoop, "BackingFile", "ay");
        if (!owner || g_variant_get_uint32(owner.get()) != uid || !backing) {
            continue;
        }
        std::optional<std::string> path = udisks_path(backing.get());
        if (path) {
            found.push_back({object, std::move(*path)});
        }
    }
    return found;
}

UdisksResult<std::optional<std::string>>
UdisksClient::filesystem_mounted_at(const std::string& mount_point) const {
    const UdisksReply reply = udisks_managed_objects(bus());
    if (!reply.value) {
        return reply.error;
    }
    GVariantIter iter;
    g_variant_iter_init(&iter, reply.value.get());
    const char* object = nullptr;
    GVariant* interfaces = nullptr;
    while (g_variant_iter_next(&iter, "{&o@a{sa{sv}}}", &object, &interfaces)) {
        UdisksVariant held(interfaces);
        UdisksVariant points = property_in(interfaces, kFilesystem, "MountPoints", "aay");
        for (gsize i = 0; points && i < g_variant_n_children(points.get()); ++i) {
            UdisksVariant bytes(g_variant_get_child_value(points.get(), i));
            if (udisks_path(bytes.get()) == mount_point) {
                return std::optional<std::string>(object);
            }
        }
    }
    return std::optional<std::string>();
}

UdisksResult<bool> UdisksClient::lists(const std::string& object) const {
    const UdisksReply reply = udisks_managed_objects(bus());
    if (!reply.value) {
        return reply.error;
    }
    UdisksVariant found(
        g_variant_lookup_value(reply.value.get(), object.c_str(), G_VARIANT_TYPE("a{sa{sv}}")));
    return found != nullptr;
}

} // namespace vermilion
