// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The IDE's side of Madder's guard of encrypted projects: its registration, the calls that tell
// the guard what the IDE has open, and the guard's signals for this IDE, on the IDE's main loop.

#pragma once

#include <glib.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "project/crash_pipe.h"
#include "project/guard_protocol.h"
#include "project/result.h"

typedef struct _GDBusConnection GDBusConnection;
typedef struct _GCancellable GCancellable;

namespace madder {

// The REASON of "Could not open PATH: REASON" when the guard cannot watch an encrypted project:
// it is not on the bus, it did not answer, or it is not the IDE's own version.
inline constexpr const char* kGuardNotRunningReason =
    "Madder's guard of encrypted projects is not running";
inline constexpr const char* kGuardNoAnswerReason =
    "Madder's guard of encrypted projects did not answer in time";
inline constexpr const char* kGuardVersionReason =
    "Madder's guard of encrypted projects is another version than this IDE";
// The start of the REASON when the guard refused this IDE's registration, or the IDE's own facts
// would be refused (a relative XDG folder): the rest is the refusal's words.
inline constexpr const char* kGuardRefusedIdeWords =
    "Madder's guard of encrypted projects refused this IDE: ";

// The longest ping() waits, whatever it is asked: the IDE's main loop stops meanwhile, and a
// LockNow at sleep must be answered within 1.5 s.
inline constexpr int kGuardPingMostMs = 1000;

// The IDE tells the guard of its own input at most once in this time; the rest is dropped.
inline constexpr int kGuardActivityIntervalMs = 10 * 1000;

// What the IDE does while the guard is gone.
enum class GuardGoneAction { Wait, LockAll };

// LockAll when `any_open` (an encrypted project is open) and the guard has been gone for
// `ms_since_lost` of kGuardGoneMs or more; else Wait.
GuardGoneAction guard_gone_action(std::int64_t ms_since_lost, bool any_open);

// How a variable of the environment is looked up: its value, or null when it is unset.
using GuardLookup = std::function<const char*(const char* name)>;

// The IDE's facts from its environment: its pid, its version (core/version.h, program_version()),
// DISPLAY, WAYLAND_DISPLAY, XDG_SESSION_TYPE and XDG_CURRENT_DESKTOP through `lookup` (each empty
// when unset; g_getenv() unless a test gives a table, since changing the environment while GLib's
// threads run is unsafe), and the person's four folders as GLib resolves them. No maps: the client
// reads them at each registration.
GuardIde guard_ide_from_environment(const GuardLookup& lookup = g_getenv);

// What the client tells the IDE, each on the IDE's main loop. Any of them may be left empty, and
// any may destroy the client: nothing of it is touched after the event returns.
struct GuardClientEvents {
    // A registration succeeded and `write_fd` is the write end of its new crash pipe: install the
    // crash handler on it (install_crash_handler()) before returning, since the pipe before it is
    // closed after the call.
    std::function<void(int write_fd)> crash_pipe;
    // The guard has registered this IDE, and the containers still open and the work running have
    // been sent to it (after a guard that came back, again).
    std::function<void()> registered;
    // The guard has left the bus while it had this IDE registered, or no guard answered a
    // registration that carries open containers (it left first, or never answered): once, until
    // the next registration. The IDE locks its open encrypted projects when guard_gone_action()
    // says so.
    std::function<void()> guard_lost;
    // The guard refused the container `digits` (ContainerOpened), or did not answer: it is not
    // watching it, so the IDE locks it. Also each container kept for a registration that the
    // guard refused, or answered with an id that cannot be read. `reason` is the guard's own words,
    // through guard_text().
    std::function<void(const std::string& digits, const std::string& reason)> refused;
    // The guard's signals for this IDE's registration. Those for any other registration, and
    // those parse_guard_signal() refuses, are passed over.
    std::function<void(std::uint32_t seconds, const std::vector<std::string>& programs)> countdown;
    std::function<void()> countdown_cancelled;
    std::function<void(GuardLockReason reason, std::uint32_t serial)> lock_now;
    std::function<void(const std::string& digits, bool locked, const std::string& message)> locked;
    std::function<void()> cover;
};

// The time in microseconds on a monotonic clock; g_get_monotonic_time() unless a test gives one.
using GuardClock = std::function<std::int64_t()>;

// The guard as the IDE sees it, on a session bus connection that it keeps a reference to, used
// from the IDE's main thread only. It watches the guard's name: whenever the guard appears it
// registers with a new crash pipe (make_crash_pipe(): its read end and a descriptor of
// /proc/self/exe in the fd list, both closed in the IDE once sent; the maps of /proc/self/maps,
// cut at a line to kGuardMapsLimit; its pid and folders filled in afresh, over the given ones; the
// rest, kde_idle_notice too, as given), then sends the containers still open and the work still
// running. Every call but ping() is sent without waiting for its answer, so the main loop never
// waits on the guard. The crash pipe's write end is closed with the client: install another fd
// for the crash handler first. Not copyable.
class GuardClient {
public:
    GuardClient(GDBusConnection* connection, GuardIde ide, GuardClientEvents events,
                GuardClock clock = {});
    ~GuardClient();
    GuardClient(const GuardClient&) = delete;
    GuardClient& operator=(const GuardClient&) = delete;

    // Asks the guard whether it is there, waiting at most `timeout_ms` and never more than
    // kGuardPingMostMs: the one call that waits, made before an encrypted project opens, which the
    // IDE refuses when this fails. It fails with kGuardNotRunningReason, kGuardNoAnswerReason or
    // kGuardVersionReason (a guard of another protocol version), or kGuardRefusedIdeWords and the
    // words of check_guard_ide() when this IDE's own facts would be refused (they are never sent
    // then). When it succeeds and this IDE is not registered, a registration starts, also after
    // unregister().
    Status ping(int timeout_ms);

    // Tells the guard that `container` is open; it is sent again at every new registration until
    // container_closed(). Refused at once, and not kept, when it fails check_guard_container(), or
    // when the IDE is neither registered nor registering: with kGuardRefusedIdeWords and the
    // guard's words when the guard refused its last registration, else kGuardNotRunningReason. A
    // refusal
    // from the guard later comes through events.refused, and the container is then forgotten.
    Status container_opened(const GuardContainer& container);
    // Tells the guard that the container `digits` is closed, and forgets it.
    void container_closed(const std::string& digits);
    // Tells the guard of the IDE's input: at most once in kGuardActivityIntervalMs; the rest, and
    // any while not registered, is dropped.
    void activity();
    // Tells the guard whether work runs (a build, the agent, a terminal); sent again at every new
    // registration while it runs.
    void set_work(bool running);
    // Answers the LockNow of `serial`: the recovery copies are saved.
    void answer(std::uint32_t serial);
    // Ends the registration and forgets the containers and the work; the client registers again
    // only after a ping() that succeeds. A registration in flight is ended when its answer comes
    // (Unregister), unless the guard left meanwhile.
    void unregister();

    bool registered() const { return !id_.empty(); }
    const std::string& id() const { return id_; } // empty when not registered

private:
    struct Link;
    struct Ticket;
    struct Callbacks;

    void register_now();
    void take_registration(std::string id);
    void registration_failed(bool refused, const std::string& reason);
    void lost(bool was_registered);
    void on_vanished();
    void on_signal(const char* name, GVariant* arguments);
    void send(const GuardCall& call, const std::string& digits = {});

    GDBusConnection* connection_ = nullptr;
    GuardIde ide_;
    GuardClientEvents events_;
    GuardClock clock_;
    std::shared_ptr<Link> link_; // the callbacks reach the client through it; cut when it goes
    GCancellable* cancellable_ = nullptr;
    unsigned watch_ = 0;
    unsigned subscription_ = 0;
    std::string id_;
    bool wanted_ = true; // false after unregister(), until a ping()
    bool registering_ = false;
    bool lost_told_ = false;        // guard_lost was called since the last registration
    bool present_ = false;          // the name watch last said the guard is there
    std::string refusal_;           // why the last registration was refused; empty once registered
    std::uint64_t departures_ = 0;  // times the guard left after it was seen there
    std::uint64_t generation_ = 0;  // a registration's answer counts only in its own generation
    std::optional<CrashPipe> pipe_; // the registered one; its write end has the handler
    std::optional<CrashPipe> pending_;                 // the one a registration in flight carries
    std::map<std::string, GuardContainer> containers_; // by their digits
    bool work_ = false;
    std::optional<std::int64_t> last_activity_us_;
};

} // namespace madder
