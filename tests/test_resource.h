// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The program's resource (styles, icons, schemes), registered once for a whole test program.

#pragma once

#include "vermilion_resources.h"

namespace test_resource {

// Registers the resource the first time and does nothing after that. GLib keeps the resources that
// wait to be registered in a list that runs through them, so a second registration before the first
// is used links the resource to itself, and the next look at any resource never ends and fills the
// memory (LB-24). Each suite of a program calls this; no test calls vermilion_register_resource()
// itself (TestResource.RegisteredInOnePlace checks that).
inline void register_once() {
    static const bool registered = [] {
        vermilion_register_resource();
        return true;
    }();
    (void)registered;
}

} // namespace test_resource
