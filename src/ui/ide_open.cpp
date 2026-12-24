// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Hands a file to Vermilion IDE on the session bus: the IDE's name watched, the IDE started
// without arguments when the name has no owner, then GApplication's Open called.

#include "ui/ide_open.h"

#include <gio/gio.h>

#include <memory>
#include <optional>
#include <utility>

#include "core/editor_program.h"
#include "core/encrypted_messages.h"
#include "core/translate.h"
#include "ui/gtkx/string.h"

namespace vermilion::ui {

namespace {

// Where GApplication exports its interfaces for kIdeApplicationId: its dots made slashes (GLib
// 2.80, gapplicationimpl-dbus.c, application_path_from_appid).
constexpr const char* kIdeObjectPath = "/io/github/adamjeremy_sk/VermilionIde";

// One hand-over. Every GLib registration holds a ticket (a heap copy of the shared pointer), so it
// lives until the last of them is let go; finish() ends the watch and the timer and calls `done`.
struct IdeOpen : std::enable_shared_from_this<IdeOpen> {
    using Ticket = std::shared_ptr<IdeOpen>;

    std::string uri;
    IdeOpenRules rules;
    std::function<void(const std::string&)> done;
    GDBusConnection* bus = nullptr;
    guint watch = 0;
    guint timer = 0;
    bool started = false; // the IDE was started
    bool asked = false;   // Open was called
    bool finished = false;

    ~IdeOpen() {
        if (bus != nullptr) {
            g_object_unref(bus);
        }
    }

    gpointer ticket() { return new Ticket(shared_from_this()); }
    static Ticket held(gpointer data) { return *static_cast<Ticket*>(data); }
    static void free_ticket(gpointer data) { delete static_cast<Ticket*>(data); }

    void begin() {
        GError* error = nullptr;
        bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error);
        if (bus == nullptr) {
            finish(ide_refused_reason(error->message));
            g_error_free(error);
            return;
        }
        watch =
            g_bus_watch_name_on_connection(bus, kIdeApplicationId, G_BUS_NAME_WATCHER_FLAGS_NONE,
                                           appeared, vanished, ticket(), free_ticket);
    }

    // The IDE owns its name: it is asked to open the file.
    static void appeared(GDBusConnection*, const char*, const char*, gpointer data) {
        const Ticket self = held(data);
        if (self->finished || self->asked) {
            return;
        }
        self->asked = true;
        self->stop_waiting();
        const char* uris[] = {self->uri.c_str(), nullptr};
        g_dbus_connection_call(
            self->bus, kIdeApplicationId, kIdeObjectPath, "org.gtk.Application", "Open",
            g_variant_new("(^ass@a{sv})", uris, "",
                          g_variant_new_array(G_VARIANT_TYPE("{sv}"), nullptr, 0)),
            G_VARIANT_TYPE_UNIT, G_DBUS_CALL_FLAGS_NO_AUTO_START, self->rules.wait_ms, nullptr,
            opened, self->ticket());
    }

    // No one owns the name (the first answer only): the IDE is started, with no argument.
    static void vanished(GDBusConnection*, const char*, gpointer data) {
        const Ticket self = held(data);
        if (self->finished || self->started || self->asked) {
            return;
        }
        self->started = true;
        const std::optional<std::string> ide = find_ide(self->rules.search_path);
        if (!ide) {
            self->finish(tr(kNoIdeReason));
            return;
        }
        const char* argv[] = {ide->c_str(), nullptr};
        GError* error = nullptr;
        GSubprocess* process = g_subprocess_newv(argv, G_SUBPROCESS_FLAGS_NONE, &error);
        if (process == nullptr) {
            self->finish(ide_not_started_reason(error->message));
            g_error_free(error);
            return;
        }
        g_object_unref(process); // GLib reaps it when it ends
        self->timer =
            g_timeout_add_full(G_PRIORITY_DEFAULT, static_cast<guint>(self->rules.wait_ms), silent,
                               self->ticket(), free_ticket);
    }

    static gboolean silent(gpointer data) {
        const Ticket self = held(data);
        self->timer = 0;
        self->finish(ide_not_started_reason(tr(kIdeSilentReason)));
        return G_SOURCE_REMOVE;
    }

    static void opened(GObject* source, GAsyncResult* result, gpointer data) {
        const Ticket self = held(data);
        free_ticket(data);
        GError* error = nullptr;
        GVariant* reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, &error);
        if (reply != nullptr) {
            g_variant_unref(reply);
            self->finish("");
            return;
        }
        g_dbus_error_strip_remote_error(error);
        self->finish(ide_refused_reason(error->message));
        g_error_free(error);
    }

    void stop_waiting() {
        if (watch != 0) {
            g_bus_unwatch_name(watch);
            watch = 0;
        }
        if (timer != 0) {
            g_source_remove(timer);
            timer = 0;
        }
    }

    void finish(const std::string& why) {
        if (finished) {
            return;
        }
        finished = true;
        stop_waiting();
        done(why);
    }
};

} // namespace

void open_in_ide(const std::string& path, const IdeOpenRules& rules,
                 std::function<void(const std::string& why)> done) {
    auto open = std::make_shared<IdeOpen>();
    open->uri = gtkx::take_string(g_filename_to_uri(path.c_str(), nullptr, nullptr));
    open->rules = rules;
    open->done = std::move(done);
    open->begin();
}

} // namespace vermilion::ui
