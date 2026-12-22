// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The guard's names and interface, its texts made fit, and its messages built.

#include "project/guard_protocol.h"

#include <gio/gio.h>
#include <unistd.h>

#include "project/guard_protocol_rules.h"

namespace vermilion {

const char* const kGuardIntrospection = R"xml(<node>
 <interface name='io.github.adamjeremy_sk.VermilionGuard1'>
  <method name='Register'>
   <arg name='ide' type='a{sv}' direction='in'/>
   <arg name='id' type='s' direction='out'/>
  </method>
  <method name='ContainerOpened'>
   <arg name='id' type='s' direction='in'/>
   <arg name='container' type='a{sv}' direction='in'/>
  </method>
  <method name='ContainerClosed'>
   <arg name='id' type='s' direction='in'/>
   <arg name='digits' type='s' direction='in'/>
  </method>
  <method name='Activity'><arg name='id' type='s' direction='in'/></method>
  <method name='SetWork'>
   <arg name='id' type='s' direction='in'/>
   <arg name='running' type='b' direction='in'/>
  </method>
  <method name='Answer'>
   <arg name='id' type='s' direction='in'/>
   <arg name='serial' type='u' direction='in'/>
  </method>
  <method name='Ping'><arg name='version' type='u' direction='out'/></method>
  <method name='Unregister'><arg name='id' type='s' direction='in'/></method>
  <signal name='Countdown'>
   <arg name='id' type='s'/><arg name='seconds' type='u'/><arg name='programs' type='as'/>
  </signal>
  <signal name='CountdownCancelled'><arg name='id' type='s'/></signal>
  <signal name='LockNow'>
   <arg name='id' type='s'/><arg name='reason' type='s'/><arg name='serial' type='u'/>
  </signal>
  <signal name='Locked'>
   <arg name='id' type='s'/><arg name='digits' type='s'/><arg name='locked' type='b'/>
   <arg name='message' type='s'/>
  </signal>
  <signal name='Cover'><arg name='id' type='s'/></signal>
 </interface>
</node>)xml";

namespace {

GVariant* text(std::string_view value) {
    return g_variant_new_string(guard_text(value).c_str());
}

GVariant* bytes(std::string_view value) {
    return g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, value.data(), value.size(), 1);
}

GVariant* object(const std::string& path) {
    return g_variant_new_object_path(is_guard_object_path(path) ? path.c_str() : "/");
}

Status refused(GuardMethod method, const std::string& reason) {
    return Status::err(Error{guard_call_refusal(method, reason)});
}

GVariant* ide_dictionary(const GuardIde& ide) {
    GVariantBuilder builder;
    g_variant_builder_init(&builder, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&builder, "{sv}", "pid", g_variant_new_uint32(ide.pid));
    for (const auto& [key, value] : guard_ide_texts(ide)) {
        g_variant_builder_add(&builder, "{sv}", key, text(*value));
    }
    for (const auto& [key, value] : guard_ide_folders(ide)) {
        g_variant_builder_add(&builder, "{sv}", key, bytes(*value));
    }
    g_variant_builder_add(&builder, "{sv}", "maps",
                          bytes(std::string_view(ide.maps).substr(0, kGuardMapsLimit)));
    g_variant_builder_add(&builder, "{sv}", "kde_idle_notice",
                          g_variant_new_boolean(ide.kde_idle_notice));
    return g_variant_builder_end(&builder);
}

GVariant* container_dictionary(const GuardContainer& c) {
    GVariantBuilder builder;
    g_variant_builder_init(&builder, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&builder, "{sv}", "file", bytes(c.file));
    g_variant_builder_add(&builder, "{sv}", "device", g_variant_new_uint64(c.device));
    g_variant_builder_add(&builder, "{sv}", "inode", g_variant_new_uint64(c.inode));
    g_variant_builder_add(&builder, "{sv}", "loop", object(c.loop));
    g_variant_builder_add(&builder, "{sv}", "cleartext", object(c.cleartext));
    g_variant_builder_add(&builder, "{sv}", "filesystem", object(c.filesystem));
    g_variant_builder_add(&builder, "{sv}", "mount", bytes(c.mount));
    g_variant_builder_add(&builder, "{sv}", "digits", text(c.digits));
    g_variant_builder_add(&builder, "{sv}", "fs_uuid", text(c.fs_uuid));
    return g_variant_builder_end(&builder);
}

GVariant* programs(const std::vector<std::string>& names) {
    GVariantBuilder builder;
    g_variant_builder_init(&builder, G_VARIANT_TYPE_STRING_ARRAY);
    for (const std::string& name : names) {
        g_variant_builder_add_value(&builder, text(name));
    }
    return g_variant_builder_end(&builder);
}

GuardVariant owned(GVariant* value) {
    return GuardVariant(g_variant_ref_sink(value));
}

} // namespace

std::string guard_text(std::string_view text) {
    if (text.empty()) {
        return {};
    }
    g_autofree char* valid = g_utf8_make_valid(text.data(), static_cast<gssize>(text.size()));
    std::string made(valid);
    if (made.size() > kGuardTextLimit) {
        std::size_t end = kGuardTextLimit;
        while (end > 0 && (static_cast<unsigned char>(made[end]) & 0xc0) == 0x80) {
            --end;
        }
        made.resize(end);
    }
    return made;
}

bool is_guard_text(std::string_view text) {
    return text.size() <= kGuardTextLimit &&
           (text.empty() || g_utf8_validate_len(text.data(), text.size(), nullptr));
}

GuardFd& GuardFd::operator=(GuardFd&& other) noexcept {
    if (this != &other) {
        reset();
        fd_ = std::exchange(other.fd_, -1);
    }
    return *this;
}

void GuardFd::reset() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

void GuardVariantUnref::operator()(GVariant* value) const {
    g_variant_unref(value);
}

const char* guard_lock_reason_name(GuardLockReason reason) {
    return kGuardReasonNames[static_cast<std::size_t>(reason)];
}

const char* guard_method_name(GuardMethod method) {
    return kGuardMethods[static_cast<std::size_t>(method)].name;
}

const char* guard_signal_name(GuardSignalKind kind) {
    return kGuardSignals[static_cast<std::size_t>(kind)].name;
}

Status check_guard_ide(const GuardIde& ide) {
    if (ide.pid == 0) {
        return refused(GuardMethod::Register, "its pid is 0");
    }
    for (const auto& [key, value] : guard_ide_texts(ide)) {
        if (!is_guard_text(*value)) {
            return refused(GuardMethod::Register, std::string("its ") + key + kNotText);
        }
    }
    for (const auto& [key, value] : guard_ide_folders(ide)) {
        if (!is_guard_path(*value)) {
            return refused(GuardMethod::Register, std::string("its ") + key + kNotPath);
        }
    }
    if (ide.maps.size() > kGuardMapsLimit) {
        return refused(GuardMethod::Register, "its maps are longer than 1 MiB");
    }
    return ok_status();
}

Status check_guard_container(const GuardContainer& c) {
    const auto wrong = [](const char* key, const char* what) {
        return refused(GuardMethod::ContainerOpened, std::string("its ") + key + what);
    };
    if (!is_guard_path(c.file)) {
        return wrong("file", kNotPath);
    }
    if (!is_guard_path(c.mount)) {
        return wrong("mount", kNotPath);
    }
    if (!is_canonical_guard_path(c.file) || !is_canonical_guard_path(c.mount)) {
        return wrong(is_canonical_guard_path(c.file) ? "mount" : "file", kNotCanonical);
    }
    const std::pair<const char*, const std::string*> objects[] = {
        {"loop", &c.loop}, {"cleartext", &c.cleartext}, {"filesystem", &c.filesystem}};
    for (const auto& [key, value] : objects) {
        if (!is_guard_object_path(*value)) {
            return wrong(key, " is not an object path");
        }
    }
    if (!is_guard_digits(c.digits)) {
        return wrong("digits", kNotDigits);
    }
    if (!c.fs_uuid.empty() && !is_container_uuid(c.fs_uuid)) {
        return wrong("fs_uuid", " is not a UUID");
    }
    return ok_status();
}

GuardVariant guard_call_arguments(const GuardCall& call) {
    switch (call.method) {
    case GuardMethod::Register:
        return owned(g_variant_new("(@a{sv})", ide_dictionary(call.ide)));
    case GuardMethod::ContainerOpened:
        return owned(
            g_variant_new("(@s@a{sv})", text(call.id), container_dictionary(call.container)));
    case GuardMethod::ContainerClosed:
        return owned(g_variant_new("(@s@s)", text(call.id), text(call.digits)));
    case GuardMethod::SetWork:
        return owned(g_variant_new("(@sb)", text(call.id), static_cast<gboolean>(call.running)));
    case GuardMethod::Answer:
        return owned(g_variant_new("(@su)", text(call.id), call.serial));
    case GuardMethod::Ping:
        return owned(g_variant_new("()"));
    case GuardMethod::Activity:
    case GuardMethod::Unregister:
        break;
    }
    return owned(g_variant_new("(@s)", text(call.id)));
}

GuardVariant guard_signal_arguments(const GuardSignal& signal) {
    switch (signal.kind) {
    case GuardSignalKind::Countdown:
        return owned(
            g_variant_new("(@su@as)", text(signal.id), signal.seconds, programs(signal.programs)));
    case GuardSignalKind::LockNow:
        return owned(g_variant_new("(@ssu)", text(signal.id), guard_lock_reason_name(signal.reason),
                                   signal.serial));
    case GuardSignalKind::Locked:
        return owned(g_variant_new("(@s@sb@s)", text(signal.id), text(signal.digits),
                                   static_cast<gboolean>(signal.locked), text(signal.message)));
    case GuardSignalKind::CountdownCancelled:
    case GuardSignalKind::Cover:
        break;
    }
    return owned(g_variant_new("(@s)", text(signal.id)));
}

GuardVariant guard_register_answer(const std::string& id) {
    return owned(g_variant_new("(@s)", text(id)));
}

GuardVariant guard_ping_answer() {
    return owned(g_variant_new("(u)", kGuardProtocolVersion));
}

} // namespace vermilion
