// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What the guard's service watches besides the IDEs: logind's sessions and their leaders, the
// screen's lock, the schedules' acts with the countdown's program names, and the input store.

#include <glib.h>

#include <algorithm>
#include <utility>

#include "apps/vermilion-guard/guard_service.h"
#include "apps/vermilion-guard/worker_task.h"

namespace vermilion {

GuardSignal guard_signal(GuardSignalKind kind, const std::string& id) {
    GuardSignal signal;
    signal.kind = kind;
    signal.id = id;
    return signal;
}

void GuardService::watch_desktop() {
    screensaver_ = std::make_unique<XfceScreenSaverWatch>(setup_.session_bus, [this](bool) {
        for (const std::string& id : ide_ids()) {
            if (WatchedIde* ide = find(id)) {
                ide->check();
            }
        }
    });
    screensaver_->start();
    if (setup_.system_bus == nullptr) {
        return;
    }
    LogindWatchEvents sleep;
    sleep.preparing = [this](LogindOperation operation) { preparing(operation); };
    sleep.over = [this](LogindOperation operation) { sleep_over(operation); };
    sleep.not_held = [](LogindOperation operation, const std::string& reason) {
        g_message("logind will not wait for the guard's locks at %s: %s",
                  logind_operation_word(operation), reason.c_str());
    };
    sleep_watch_ = std::make_unique<LogindWatch>(setup_.system_bus, std::move(sleep));
    sleep_watch_->start();
    LogindSessionsEvents on;
    on.added = [this](const LogindSession&) { login_check(true); };
    on.removed = [this](const std::string& id) {
        leaders_.erase(id);
        logged_out(id);
    };
    on.locked_hint = [this](const std::string& id, bool) { locked_hint_changed(id); };
    sessions_ = std::make_unique<LogindSessions>(setup_.system_bus, setup_.uid, std::move(on),
                                                 kLogindCallMs);
    sessions_->start();
}

void GuardService::ask_session(const std::string& id, int times) {
    WatchedIde* ide = find(id);
    if (ide == nullptr || !sessions_) {
        return;
    }
    sessions_->session_of(
        static_cast<std::uint32_t>(ide->pid()), [this, id, times](Result<LogindSession> session) {
            WatchedIde* asked = find(id);
            if (session) {
                session_known(id, session.value());
            } else if (asked != nullptr && times > 1) {
                asked->ask_session.start(setup_.times.session_ask_ms,
                                         [this, id, times] { ask_session(id, times - 1); });
            }
        });
}

void GuardService::session_known(const std::string& id, const LogindSession& session) {
    WatchedIde* ide = find(id);
    if (ide == nullptr) {
        return;
    }
    ide->session = session.id;
    use_kept_input(*ide);
    // Ubuntu keeps a session whose person logged out "closing" while a process of it lives
    // (KillUserProcesses=no), and logind tells of no such change: its leader's end is the logout.
    if (session.state == kClosingSessionState) {
        return logged_out(session.id);
    }
    if (session.leader != 0 && leaders_.count(session.id) == 0) {
        const std::string sid = session.id;
        leaders_[sid] = std::make_unique<PidWatch>(static_cast<pid_t>(session.leader), [this, sid] {
            leaders_.erase(sid);
            logged_out(sid);
        });
    }
}

// An IDE that was there before this guard comes back after a guard's restart: it counts from the
// session's last input as the guard before kept it, since the start of its source is not input
// (R1d-5). Any other counts from its registration: its person has just opened it (S3c-1). Both its
// session and its start must be known; its own input until then went unkept, and is kept now.
void GuardService::use_kept_input(WatchedIde& ide) {
    if (!ide.session || !ide.facts_read) {
        return;
    }
    const std::int64_t now = g_get_monotonic_time();
    const auto kept = inputs_.find(*ide.session);
    if (kept != inputs_.end() && kept->second <= now && ide.facts.start_time != 0 &&
        ide.facts.start_time < setup_.start_time) {
        ide.set_baseline(kept->second);
    }
    note_input(ide, ide.last_input_us(now));
}

void GuardService::logged_out(const std::string& session) {
    for (const std::string& id : ide_ids()) {
        WatchedIde* ide = find(id);
        if (ide != nullptr && ide->session == session) {
            g_message("The session of %s has ended", id.c_str());
            ide->logged_out = true;
            lock_ide(*ide, LockReason::Logout);
        }
    }
}

void GuardService::locked_hint_changed(const std::string& session) {
    for (const std::string& id : ide_ids()) {
        WatchedIde* ide = find(id);
        if (ide != nullptr && ide->session == session) {
            ide->check();
        }
    }
}

bool GuardService::screen_locked(const WatchedIde& ide) const {
    if (screensaver_ && screensaver_->locked()) {
        return true;
    }
    if (!ide.session || !sessions_) {
        return false;
    }
    const auto session = sessions_->sessions().find(*ide.session);
    return session != sessions_->sessions().end() && session->second.locked_hint;
}

void GuardService::act(WatchedIde& ide, const ScheduleAct& act) {
    using Kind = ScheduleAct::Kind;
    switch (act.kind) {
    case Kind::Countdown:
        return ide.asked ? void() : count_down(ide, act.seconds); // LockNow is out already
    case Kind::CancelCountdown:
        return emit(ide, guard_signal(GuardSignalKind::CountdownCancelled, ide.id()));
    case Kind::LockScreen:
        emit(ide, guard_signal(GuardSignalKind::CountdownCancelled, ide.id()));
        if (ide.session && sessions_) {
            const auto session = sessions_->sessions().find(*ide.session);
            if (session != sessions_->sessions().end()) {
                sessions_->lock(session->second);
            }
        }
        return;
    case Kind::Cover:
        return emit(ide, guard_signal(GuardSignalKind::Cover, ide.id()));
    case Kind::Lock:
        return lock_ide(ide, LockReason::Idle);
    case Kind::EndWorkAndLock:
        return lock_ide(ide, LockReason::WorkLimit);
    case Kind::Nothing:
        break;
    }
}

void GuardService::count_down(WatchedIde& ide, int seconds) {
    // The programs the lock would end, looked for off the main loop: the drives' holders but the
    // session's core and the IDE. The countdown is told once they are known.
    std::vector<GuardContainer> containers;
    for (const auto& [digits, container] : ide.containers) {
        containers.push_back(container);
    }
    const auto udisks = std::make_shared<UdisksClient>(
        services_.udisks.with_timeout(services_.udisks.timeout_ms()));
    const auto names = std::make_shared<std::vector<std::string>>();
    const LockTools tools = setup_.tools;
    const SessionCore session_core = core();
    const pid_t pid = ide.pid();
    const std::weak_ptr<char> alive = alive_;
    const std::string id = ide.id();
    const std::uint64_t which = ide.countdowns;
    run_on_worker(
        [containers, udisks, names, tools, session_core, pid] {
            for (const GuardContainer& container : containers) {
                const UdisksResult<DriveNow> drive =
                    find_drive_now(*udisks, container, tools.opening_number);
                if (!drive || drive.value().device == 0) {
                    continue;
                }
                const Result<DriveUsers> users =
                    tools.find_users({drive.value().device}, true); // the countdown waits for it
                if (!users) {
                    continue;
                }
                for (const DriveUser& user : users.value().users) {
                    const std::string name = guard_text(user.comm);
                    if (user.pid != pid && !is_session_core(user, session_core) &&
                        std::find(names->begin(), names->end(), name) == names->end()) {
                        names->push_back(name);
                    }
                }
            }
        },
        [this, alive, id, which, seconds, names] {
            WatchedIde* ide = alive.lock() ? find(id) : nullptr;
            if (ide == nullptr || !ide->counting_down() || ide->countdowns != which || ide->asked) {
                return; // cancelled, locked or gone meanwhile
            }
            GuardSignal signal = guard_signal(GuardSignalKind::Countdown, id);
            signal.seconds = static_cast<std::uint32_t>(seconds);
            signal.programs = *names;
            emit(*ide, signal);
        });
}

void GuardService::note_input(const WatchedIde& ide, std::int64_t last_input_us) {
    if (!ide.session || !ide.facts_read || !is_input_store_session(*ide.session)) {
        return;
    }
    std::int64_t& kept = inputs_[*ide.session];
    if (last_input_us <= kept) {
        return;
    }
    kept = last_input_us;
    if (!store_timer_.running()) {
        const std::int64_t wait_us =
            stored_us_ + std::int64_t{setup_.times.input_store_ms} * 1000 - g_get_monotonic_time();
        store_timer_.start(static_cast<int>(std::max<std::int64_t>(wait_us / 1000, 0)),
                           [this] { store_inputs(); });
    }
}

void GuardService::store_inputs() {
    stored_us_ = g_get_monotonic_time();
    const auto inputs = std::make_shared<LastInputs>(inputs_);
    const std::string folder = setup_.runtime_dir;
    run_on_worker(
        [inputs, folder] {
            const Status written = write_input_store(folder, *inputs);
            if (!written) {
                g_message("%s", written.error().message.c_str());
            }
        },
        [] {});
}

SessionCore GuardService::core() const {
    SessionCore core;
    core.user_manager = setup_.user_manager;
    if (sessions_) {
        for (const auto& [id, session] : sessions_->sessions()) {
            if (session.leader != 0) {
                core.leaders.push_back(static_cast<pid_t>(session.leader));
            }
        }
    }
    return core;
}

} // namespace vermilion
