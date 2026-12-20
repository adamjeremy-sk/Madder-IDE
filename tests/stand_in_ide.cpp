// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A stand-in for Vermilion IDE in the hand-over's tests (encrypted_hand_over_test.cpp): a
// GApplication with the IDE's application ID that opens files, so GLib exports on the session bus
// exactly what it exports for the IDE. It notes each URI it is asked to open, one per line, in the
// file that VERMILION_TEST_OPENED names; with VERMILION_TEST_NO_OPEN set it opens nothing, as an
// IDE without the hand-over. It ends when it is killed, or after 30 seconds.

#include <gio/gio.h>

#include <cstdio>

#include "core/editor_program.h"

namespace {

void on_startup(GApplication* app, gpointer) {
    g_application_hold(app);
    g_timeout_add_seconds(
        30,
        [](gpointer app) {
            g_application_release(G_APPLICATION(app));
            return G_SOURCE_REMOVE;
        },
        app);
}

void on_activate(GApplication*, gpointer) {}

void on_open(GApplication*, GFile** files, int count, const char*, gpointer) {
    const char* notes = g_getenv("VERMILION_TEST_OPENED");
    std::FILE* out = notes != nullptr ? std::fopen(notes, "a") : nullptr;
    for (int i = 0; out != nullptr && i < count; ++i) {
        char* uri = g_file_get_uri(files[i]);
        std::fprintf(out, "%s\n", uri);
        g_free(uri);
    }
    if (out != nullptr) {
        std::fclose(out);
    }
}

} // namespace

int main(int argc, char** argv) {
    const bool opens = g_getenv("VERMILION_TEST_NO_OPEN") == nullptr;
    GApplication* app =
        g_application_new(vermilion::kIdeApplicationId,
                          opens ? G_APPLICATION_HANDLES_OPEN : static_cast<GApplicationFlags>(0));
    g_signal_connect(app, "startup", G_CALLBACK(on_startup), nullptr);
    g_signal_connect(app, "activate", G_CALLBACK(on_activate), nullptr);
    g_signal_connect(app, "open", G_CALLBACK(on_open), nullptr);
    const int status = g_application_run(app, argc, argv);
    g_object_unref(app);
    return status;
}
