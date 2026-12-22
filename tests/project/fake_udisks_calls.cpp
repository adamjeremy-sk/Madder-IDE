// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What the fake udisks does with each call, as the real one did in the lab (M3.2b step 6), and
// the objects it lists.

#include "fake_udisks.h"

#include <sys/sysmacros.h>
#include <unistd.h>

#include <algorithm>
#include <utility>

namespace fake_udisks {

namespace {

constexpr const char* kPrefix = "org.freedesktop.UDisks2.";
constexpr const char* kFailed = "org.freedesktop.UDisks2.Error.Failed";
constexpr const char* kNotAuthorized = "org.freedesktop.UDisks2.Error.NotAuthorized";

GVariant* byte_string(const std::string& bytes) {
    return g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, bytes.data(), bytes.size(), 1);
}

GVariant* mount_points(const std::vector<std::string>& points) {
    GVariantBuilder builder;
    g_variant_builder_init(&builder, G_VARIANT_TYPE("aay"));
    for (const std::string& point : points) {
        g_variant_builder_add_value(&builder, byte_string(bytes_of(point)));
    }
    return g_variant_builder_end(&builder);
}

// Whether the last parameter is the options and holds auth.no_user_interaction = true.
bool asks_nothing(GVariant* parameters) {
    const gsize count = g_variant_n_children(parameters);
    if (count == 0) {
        return false;
    }
    g_autoptr(GVariant) options = g_variant_get_child_value(parameters, count - 1);
    gboolean value = FALSE;
    return g_variant_is_of_type(options, G_VARIANT_TYPE_VARDICT) &&
           g_variant_lookup(options, "auth.no_user_interaction", "b", &value) && value;
}

void fail(GDBusMethodInvocation* invocation, const std::string& text, const char* name = kFailed) {
    g_dbus_method_invocation_return_dbus_error(invocation, name, text.c_str());
}

} // namespace

int FakeUdisks::number_for(const std::string& kind, int& next) const {
    int n = script_.reuse_numbers ? 0 : next;
    while (script_.reuse_numbers && objects_.count(kBlocks + kind + std::to_string(n)) != 0 &&
           !gone(kBlocks + kind + std::to_string(n))) {
        ++n;
    }
    ++next;
    return n;
}

std::string FakeUdisks::new_loop(const std::string& backing) {
    const int n = number_for("loop", next_loop_);
    remove(kBlocks + "loop" + std::to_string(n)); // one that let its file go stays until then
    const std::string object =
        add(kBlocks + "loop" + std::to_string(n), {"Block", "Loop", "Encrypted"});
    put(object, "Block", "Device", byte_string(bytes_of("/dev/loop" + std::to_string(n))));
    put(object, "Block", "DeviceNumber", g_variant_new_uint64(makedev(7, next_loop_ - 1)));
    put(object, "Block", "IdType", g_variant_new_string("crypto_LUKS"));
    put(object, "Block", "IdUUID", g_variant_new_string(""));
    put(object, "Block", "CryptoBackingDevice", g_variant_new_object_path("/"));
    put(object, "Loop", "BackingFile", byte_string(backing));
    put(object, "Loop", "Autoclear", g_variant_new_boolean(FALSE));
    put(object, "Loop", "SetupByUID", g_variant_new_uint32(::getuid()));
    return object;
}

std::string FakeUdisks::device_of(const std::string& object) const {
    GVariant* device = find(object, "Block", "Device");
    gsize size = 0;
    const char* bytes = device != nullptr
                            ? static_cast<const char*>(g_variant_get_fixed_array(device, &size, 1))
                            : nullptr;
    return size > 0 ? std::string(bytes, size - 1) : "";
}

std::string FakeUdisks::cleartext_of(const std::string& loop) const {
    for (const auto& [object, interfaces] : objects_) {
        GVariant* backing = find(object, "Block", "CryptoBackingDevice");
        if (backing != nullptr && loop == g_variant_get_string(backing, nullptr)) {
            return object;
        }
    }
    return "";
}

bool FakeUdisks::gone(const std::string& loop) const {
    GVariant* backing = find(loop, "Loop", "BackingFile");
    return backing != nullptr && g_variant_get_size(backing) == 1;
}

void FakeUdisks::let_go(const std::string& loop) {
    put(loop, "Loop", "BackingFile", byte_string(bytes_of("")));
    put(loop, "Loop", "Autoclear", g_variant_new_boolean(FALSE));
    close_file(loop);
}

void FakeUdisks::close_file(const std::string& loop) {
    const auto file = files_.find(loop);
    if (file == files_.end()) {
        return;
    }
    if (received_fd_ == file->second) {
        received_fd_ = -1;
    }
    ::close(file->second);
    files_.erase(file);
}

void FakeUdisks::answer(const std::string& object, const std::string& method, GVariant* parameters,
                        GDBusMethodInvocation* invocation) {
    if (method == "ObjectManager.GetManagedObjects") {
        g_dbus_method_invocation_return_value(invocation, managed_objects());
        return;
    }
    GDBusMessage* message = g_dbus_method_invocation_get_message(invocation);
    g_autofree char* printed = g_variant_print(parameters, FALSE);
    calls_.push_back({object, method, printed, asks_nothing(parameters),
                      (g_dbus_message_get_flags(message) &
                       G_DBUS_MESSAGE_FLAGS_ALLOW_INTERACTIVE_AUTHORIZATION) != 0});
    const auto job = jobs_.find(method);
    if (job != jobs_.end()) {
        const std::function<void()> run = std::move(job->second);
        jobs_.erase(job);
        run();
    }
    const auto failure = std::find_if(failures_.begin(), failures_.end(),
                                      [&](const auto& failure) { return failure[0] == method; });
    if (failure != failures_.end()) {
        fail(invocation, (*failure)[2], (*failure)[1].c_str());
        failures_.erase(failure);
        return;
    }
    const auto unlocking = unlocking_.find(object);
    if (unlocking != unlocking_.end() && method == "Encrypted.Lock") {
        unlocking->second.push_back({method, g_variant_ref(parameters), invocation});
        return;
    }
    respond(object, method, parameters, invocation);
}

void FakeUdisks::respond(const std::string& object, const std::string& method, GVariant* parameters,
                         GDBusMethodInvocation* invocation) {
    if (method == "Manager.LoopSetup") {
        return attach(parameters, invocation);
    }
    if (method == "Encrypted.Unlock") {
        return unlock(object, parameters, invocation);
    }
    GVariant* reply = nullptr;
    const std::string cleartext = cleartext_of(object);
    const char* label = nullptr;
    gboolean autoclear = FALSE;
    GVariant* points = find(cleartext, "Filesystem", "MountPoints");
    if (method == "Encrypted.Lock" && !cleartext.empty()) {
        if (points != nullptr && g_variant_n_children(points) > 0) {
            return fail(invocation, "Error locking " + device_of(cleartext) + " (" +
                                        device_of(object) +
                                        "): Failed to deactivate device: Device or resource busy");
        }
        remove(cleartext);
        g_variant_get(find(object, "Loop", "Autoclear"), "b", &autoclear);
        if (autoclear) {
            let_go(object);
        }
    } else if (method == "Loop.Delete" && gone(object)) {
        return fail(invocation, "Not authorized to perform operation",
                    "org.freedesktop.UDisks2.Error.NotAuthorizedCanObtain");
    } else if (method == "Loop.Delete" && !cleartext.empty()) {
        put(object, "Loop", "Autoclear", g_variant_new_boolean(TRUE)); // the kernel's lazy detach
    } else if (method == "Loop.Delete") {
        remove(object);
        close_file(object);
    } else if (method == "Loop.SetAutoclear") {
        g_variant_get_child(parameters, 0, "b", &autoclear);
        put(object, "Loop", "Autoclear", g_variant_new_boolean(autoclear));
        if (autoclear && cleartext.empty()) {
            let_go(object); // nothing holds it open, so it goes when udisks closes it
        }
    } else if (method == "Filesystem.SetLabel") {
        g_variant_get_child(parameters, 0, "&s", &label);
    } else if (method == "Block.Format") {
        g_autoptr(GVariant) options = g_variant_get_child_value(parameters, 1);
        const char* uuid = "";
        g_variant_lookup(options, "label", "&s", &label);
        g_variant_lookup(options, "uuid", "&s", &uuid);
        put(object, "Block", "IdType", g_variant_new_string("ext4"));
        put(object, "Block", "IdUUID", g_variant_new_string(uuid));
    } else if (method == "Filesystem.Mount") {
        const std::string point =
            !script_.mount_point.empty()
                ? script_.mount_point
                : "/run/media/" + std::string(g_get_user_name()) + "/" + labels_[object];
        put(object, "Filesystem", "MountPoints", mount_points({point}));
        reply = g_variant_new("(s)", point.c_str());
    } else if (method == "Filesystem.Unmount") {
        put(object, "Filesystem", "MountPoints", mount_points({}));
    }
    if (label != nullptr) {
        labels_[object] = label;
    }
    g_dbus_method_invocation_return_value(invocation, reply);
}

void FakeUdisks::attach(GVariant* parameters, GDBusMethodInvocation* invocation) {
    gint32 handle = -1;
    g_variant_get_child(parameters, 0, "h", &handle);
    GUnixFDList* fds =
        g_dbus_message_get_unix_fd_list(g_dbus_method_invocation_get_message(invocation));
    const int fd = fds != nullptr ? g_unix_fd_list_get(fds, handle, nullptr) : -1;
    g_autofree char* backing =
        fd >= 0 ? g_file_read_link(("/proc/self/fd/" + std::to_string(fd)).c_str(), nullptr)
                : nullptr;
    if (backing == nullptr) {
        return fail(invocation, "Error setting up loop device: no file descriptor");
    }
    const std::string loop = new_loop(bytes_of(backing));
    files_[loop] = fd;
    received_fd_ = fd;
    later(script_.loop_setup_ms, [invocation, loop] {
        g_dbus_method_invocation_return_value(invocation, g_variant_new("(o)", loop.c_str()));
    });
}

bool FakeUdisks::on_bus(const char* name) const {
    g_autoptr(GVariant) owned = g_dbus_connection_call_sync(
        connection_, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
        "NameHasOwner", g_variant_new("(s)", name), G_VARIANT_TYPE("(b)"), G_DBUS_CALL_FLAGS_NONE,
        -1, nullptr, nullptr);
    gboolean has = FALSE;
    if (owned != nullptr) {
        g_variant_get(owned, "(b)", &has);
    }
    return has;
}

void FakeUdisks::later(int ms, std::function<void()> job) {
    if (ms <= 0) {
        return job();
    }
    GSource* source = g_timeout_source_new(static_cast<guint>(ms));
    g_source_set_callback(
        source,
        [](gpointer data) {
            (*static_cast<std::function<void()>*>(data))();
            return G_SOURCE_REMOVE;
        },
        new std::function<void()>(std::move(job)),
        [](gpointer data) { delete static_cast<std::function<void()>*>(data); });
    g_source_attach(source, context_);
    g_source_unref(source);
}

void FakeUdisks::unlock(const std::string& loop, GVariant* parameters,
                        GDBusMethodInvocation* invocation) {
    const char* passphrase = nullptr;
    g_variant_get_child(parameters, 0, "&s", &passphrase);
    const auto& right = script_.passphrases;
    if (gone(loop)) {
        return fail(invocation,
                    "No such interface 'org.freedesktop.UDisks2.Encrypted' on object at path " +
                        loop,
                    "org.freedesktop.DBus.Error.UnknownMethod");
    }
    if (std::find(right.begin(), right.end(), passphrase) == right.end()) {
        return fail(invocation, "Error unlocking " + device_of(loop) +
                                    ": Failed to activate device: Incorrect passphrase.");
    }
    unlocking_[loop];
    later(script_.unlock_ms, [this, loop, invocation] {
        const std::string made = cleartext(loop);
        g_dbus_method_invocation_return_value(invocation, g_variant_new("(o)", made.c_str()));
        const std::vector<Held> held = std::move(unlocking_[loop]);
        unlocking_.erase(loop);
        for (const Held& call : held) {
            if (on_bus(g_dbus_method_invocation_get_sender(call.invocation))) {
                respond(loop, call.method, call.parameters, call.invocation);
            } else {
                fail(call.invocation, "Error getting the caller's credentials", kNotAuthorized);
            }
            g_variant_unref(call.parameters);
        }
    });
}

std::string FakeUdisks::cleartext(const std::string& loop) {
    const int n = number_for("dm_2d", next_cleartext_);
    const bool system = script_.cleartext_file_system;
    const std::string made = add(kBlocks + "dm_2d" + std::to_string(n),
                                 system ? std::vector<std::string>{"Block", "Filesystem"}
                                        : std::vector<std::string>{"Block"});
    put(made, "Block", "Device", byte_string(bytes_of("/dev/dm-" + std::to_string(n))));
    put(made, "Block", "DeviceNumber", g_variant_new_uint64(makedev(252, next_cleartext_ - 1)));
    put(made, "Block", "IdType",
        g_variant_new_string(system ? script_.cleartext_type.c_str() : ""));
    put(made, "Block", "IdUUID", g_variant_new_string(""));
    put(made, "Block", "CryptoBackingDevice", g_variant_new_object_path(loop.c_str()));
    if (system) {
        put(made, "Filesystem", "MountPoints", mount_points({}));
    }
    return made;
}

GVariant* FakeUdisks::managed_objects() const {
    GVariantBuilder all;
    g_variant_builder_init(&all, G_VARIANT_TYPE("a{oa{sa{sv}}}"));
    for (const auto& [object, interfaces] : objects_) {
        GVariantBuilder each;
        g_variant_builder_init(&each, G_VARIANT_TYPE("a{sa{sv}}"));
        for (const auto& [name, properties] : interfaces) {
            GVariantBuilder values;
            g_variant_builder_init(&values, G_VARIANT_TYPE_VARDICT);
            for (const auto& [property, value] : properties) {
                g_variant_builder_add(&values, "{sv}", property.c_str(), value.get());
            }
            g_variant_builder_add(&each, "{sa{sv}}", (kPrefix + name).c_str(), &values);
        }
        g_variant_builder_add(&all, "{oa{sa{sv}}}", object.c_str(), &each);
    }
    return g_variant_new("(a{oa{sa{sv}}})", &all);
}

} // namespace fake_udisks
