// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// One call to udisks through GDBus: its options, the secret it carries, its answer, and its error
// sorted into the kinds Vermilion tells apart. The plumbing of UdisksClient, which alone uses it.

#pragma once

#include <gio/gio.h>

#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "project/udisks_client.h"

namespace vermilion {

struct UdisksVariantUnref {
    void operator()(GVariant* value) const { g_variant_unref(value); }
};
using UdisksVariant = std::unique_ptr<GVariant, UdisksVariantUnref>;

// A call's answer, or why there is none.
struct UdisksReply {
    UdisksVariant value;
    UdisksError error; // when there is no value
};

// The options of every call: auth.no_user_interaction = true unless `may_ask`, then `extra`
// (floating values).
GVariant* udisks_options(std::initializer_list<std::pair<const char*, GVariant*>> extra = {},
                         bool may_ask = false);

// `secret` as a D-Bus string (floating), or null when it is not UTF-8 without a NUL, as a D-Bus
// string must be. The copy made to end it with a NUL is wiped; GLib's own copies cannot be.
GVariant* udisks_secret(std::string_view secret);

// Calls `method` of `interface` on udisks' `object` with `parameters` (floating; consumed), the
// open `fd` going as the handle 0 unless it is -1, and waits at most bus.timeout_ms for an
// answer of `reply_type`. The error, when there is one, is sorted (UdisksFailure) and its reason
// holds udisks' words only when they do not hold `secret`, the password the call carries.
UdisksReply udisks_call(const UdisksBus& bus, const std::string& object, const char* interface,
                        const char* method, GVariant* parameters, const char* reply_type,
                        int fd = -1, std::string_view secret = {});

// The property `name` of `interface` on `object`; kUdisksAnswerReason unless it is of `type`.
UdisksReply udisks_property(const UdisksBus& bus, const std::string& object, const char* interface,
                            const char* name, const char* type);

// All of udisks' objects at once, their interfaces and their properties: the a{oa{sa{sv}}} itself
// as the value.
UdisksReply udisks_managed_objects(const UdisksBus& bus);

// The path in a byte string (ay) that ends in its one NUL; nothing when it does not.
std::optional<std::string> udisks_path(GVariant* bytes);

} // namespace vermilion
