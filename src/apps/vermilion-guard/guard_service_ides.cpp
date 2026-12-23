// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The registrations: an IDE taken on once the bus has named its process, the containers it opens
// taken once udisks agrees, and what it closes or leaves when it unregisters.

#include <gio/gio.h>

#include <algorithm>
#include <utility>

#include "apps/vermilion-guard/guard_service.h"
#include "apps/vermilion-guard/worker_task.h"

namespace vermilion {

namespace {

void refuse(GDBusMethodInvocation* invocation, const std::string& message) {
    g_dbus_method_invocation_return_dbus_error(invocation, kGuardRefusedError,
                                               guard_text(message).c_str());
}

void answer(GDBusMethodInvocation* invocation, const GuardVariant& value = {}) {
    g_dbus_method_invocation_return_value(invocation, value.get());
}

// How many times logind is asked for an IDE's session: a call that fails (a session that ends just
// then, logind started again) would else leave the IDE's logout unknown for good.
constexpr int kSessionAsks = 3;

constexpr const char* kLockedMeanwhile =
    "Refused the guard's call ContainerOpened: it was locked meanwhile";

} // namespace

void GuardService::registered(GDBusMethodInvocation* invocation, GuardCall call, pid_t caller) {
    const auto pid = static_cast<pid_t>(call.ide.pid);
    if (caller != pid) {
        return refuse(invocation,
                      "Refused the guard's call Register: it does not come from the program it "
                      "names");
    }
    std::vector<pid_t> pids;
    for (const auto& [id, ide] : ides_) {
        pids.push_back(ide->pid());
    }
    const Status room = check_registration_room(pids, pid); // again: others may have come
    if (!room) {
        return refuse(invocation, room.error().message);
    }
    const std::string id = "ide-" + std::to_string(++next_id_);
    WatchedIdeEvents on;
    on.act = [this, id](const ScheduleAct& schedule_act) {
        if (WatchedIde* ide = find(id)) {
            act(*ide, schedule_act);
        }
    };
    on.ended = [this, id](const std::optional<CrashRecord>& crash) { ide_ended(id, crash); };
    on.input = [this, id](std::int64_t last_input_us) {
        if (WatchedIde* ide = find(id)) {
            note_input(*ide, last_input_us);
        }
    };
    on.screen_locked = [this, id] {
        const WatchedIde* ide = find(id);
        return ide != nullptr && screen_locked(*ide);
    };
    const auto maps = std::make_shared<std::string>(std::move(call.ide.maps));
    const auto exe = std::make_shared<GuardFd>(std::move(call.executable));
    const auto facts = std::make_shared<IdeFacts>();
    const std::string sender = g_dbus_method_invocation_get_sender(invocation);
    WatchedIde& ide = *(ides_[id] = std::make_unique<WatchedIde>(
                            id, sender, std::move(call.ide), std::move(call.crash_pipe),
                            setup_.idle, setup_.times, std::move(on)));
    // The executable is read for its build ID off the main loop, then closed (R1c-5).
    const std::weak_ptr<char> alive = alive_;
    run_on_worker(
        [exe, maps, facts, pid] {
            *facts = read_ide_facts(exe->get(), *maps, pid);
            exe->reset();
        },
        [this, alive, id, facts] {
            WatchedIde* known = alive.lock() ? find(id) : nullptr;
            if (known != nullptr) {
                known->facts = std::move(*facts);
                known->facts_read = true;
                use_kept_input(*known);
            }
        });
    ask_session(id, kSessionAsks);
    ide.start();
    ide.process = process_of(ide);
    answer(invocation, guard_register_answer(id));
    g_message("Registered %s for the IDE %d", id.c_str(), static_cast<int>(pid));
    for (const auto& [key, job] : locks_) { // what waits with no IDE to tell (R4-5)
        if (!job.over && !job.waits.empty() && find(job.ide) == nullptr) {
            GuardSignal signal = guard_signal(GuardSignalKind::Locked, id);
            signal.digits = job.request.container.digits;
            signal.message = job.waits;
            emit(ide, signal);
        }
    }
}

std::shared_ptr<IdeProcess> GuardService::process_of(const WatchedIde& ide) const {
    for (const auto& [key, job] : locks_) {
        const std::shared_ptr<IdeProcess>& known = job.request.ide;
        if (known && known->pid() == ide.pid() && known->is_running()) {
            known->spoke(); // it has come back: no old lock ends it (R4-3)
            return known;
        }
    }
    return std::make_shared<IdeProcess>(ide.pid(), ide.pidfd(), setup_.times.ide_left_ms);
}

void GuardService::on_opened(GDBusMethodInvocation* invocation, const std::string& id,
                             const GuardContainer& container) {
    const WatchedIde* ide = find(id); // on_call() found it
    std::deque<Opening>& queue = opening_[id];
    const std::size_t open = ide != nullptr ? ide->containers.size() : 0;
    if (open + queue.size() >= kMostContainersOfAnIde) {
        if (queue.empty()) {
            opening_.erase(id);
        }
        return refuse(invocation, "Refused the guard's call ContainerOpened: " +
                                      std::to_string(kMostContainersOfAnIde) +
                                      " encrypted projects are open in this IDE, the most there "
                                      "may be");
    }
    queue.push_back(
        {invocation, container,
         sleeping_ ? std::optional<LockReason>(sleep_reason(*sleeping_)) : std::nullopt});
    check_opening(id);
}

void GuardService::check_opening(const std::string& id) {
    const auto queue = opening_.find(id);
    if (queue == opening_.end()) {
        return;
    }
    if (queue->second.empty()) {
        opening_.erase(queue);
        check_bounds_.erase(id);
        return;
    }
    Opening* next = nullptr;
    for (Opening& each : queue->second) {
        if (each.key != 0 && !each.late) {
            return; // one at a time
        }
        next = next == nullptr && each.key == 0 ? &each : next;
    }
    if (next == nullptr) {
        return; // all are late: each is taken when it ends
    }
    const std::uint64_t key = next->key = ++next_check_;
    check_bounds_[id].start(setup_.times.login_find_ms, [this, id, key] {
        for (Opening& each : opening_[id]) {
            each.late = each.late || each.key == key;
        }
        check_opening(id);
    });
    const auto udisks = std::make_shared<UdisksClient>(
        services_.udisks.with_timeout(services_.udisks.timeout_ms()));
    const auto checked = std::make_shared<Status>(ok_status());
    const auto number = std::make_shared<std::uint64_t>(0);
    const std::weak_ptr<char> alive = alive_;
    run_on_worker(
        [udisks, container = next->container, checked, number, uid = setup_.uid,
         tools = setup_.tools, has_numbers = setup_.newest_opening != std::uint64_t{0}] {
            // Read before and after: what the check looked at is the opening of that number, not
            // one that came as this one was locked (R5-1).
            const std::uint64_t before = tools.opening_number(*udisks, container.cleartext);
            *checked = tools.check_container(container, *udisks, uid);
            *number = *checked ? tools.opening_number(*udisks, container.cleartext) : 0;
            if (*checked && (*number != before || (*number == 0 && has_numbers))) {
                *checked = Status::err(Error{kLockedMeanwhile});
            }
        },
        [this, alive, id, key, checked, number] {
            if (alive.lock()) { // else the service refused it as it stopped
                opening_checked(id, key, *checked, *number);
            }
        });
}

void GuardService::opening_checked(const std::string& id, std::uint64_t key, const Status& checked,
                                   std::uint64_t number) {
    std::deque<Opening>& waiting = opening_[id];
    const auto found = std::find_if(waiting.begin(), waiting.end(),
                                    [key](const Opening& each) { return each.key == key; });
    Opening done = *found; // there: only its own check takes it out
    done.container.opening = number;
    waiting.erase(found);
    container_checked(done, id, checked);
    check_opening(id);
    settle_sleep();
}

void GuardService::container_checked(const Opening& opening, const std::string& id,
                                     const Status& checked) {
    GDBusMethodInvocation* invocation = opening.invocation;
    const GuardContainer& container = opening.container;
    if (!checked) {
        check_later(setup_.times.login_recheck_ms); // its IDE locks it, or may have gone
        return refuse(invocation, checked.error().message);
    }
    if (opening.closed) {
        check_later(setup_.times.login_recheck_ms); // should it still be unlocked
        return answer(invocation);
    }
    WatchedIde* ide = find(id);
    if (ide == nullptr) { // it ended meanwhile: what it opened is locked
        refuse(invocation, "Refused the guard's call ContainerOpened: the IDE has ended");
        if (is_claimed(container, claimed_containers())) {
            return; // a login check has found it meanwhile: its lock runs
        }
        LockRequest request;
        request.container = container;
        request.reason = LockReason::Crash;
        request.folders = setup_.folders;
        return start_lock(std::move(request), {});
    }
    for (const auto& [other, holder] : ides_) {
        const auto open = holder->containers.find(container.digits);
        if (other != id && open != holder->containers.end() &&
            is_claimed(container, {open->second})) { // one opening, one registration (S3c-6)
            return refuse(invocation,
                          "Refused the guard's call ContainerOpened: it is open in another IDE");
        }
    }
    const bool locked = std::any_of(locks_.begin(), locks_.end(), [&](const auto& each) {
        const LockJob& job = each.second; // its opening's number is never another's
        return job.told && job.request.container.opening != 0 &&
               is_claimed(container, {job.request.container});
    });
    if (locked) { // by a lock that ended just before this check was heard of
        return refuse(invocation, kLockedMeanwhile);
    }
    const auto had = ide->containers.find(container.digits);
    const bool is_new = had == ide->containers.end() || !is_claimed(container, {had->second});
    ide->containers[container.digits] = container;
    if (is_new) {
        take_over(*ide, container);
        if (is_new_opening(*ide, container)) {
            ide->activity();
        }
    }
    if (!is_locking(container)) { // else its lock's end does it
        ide->watch_idle(true);
    }
    answer(invocation);
    g_message("%s opened the container %s", id.c_str(), container.digits.c_str());
    if (ide->logged_out) {
        lock_ide(*ide, LockReason::Logout);
    } else if (opening.at_sleep) {
        lock_ide(*ide, *opening.at_sleep);
    }
}

bool GuardService::is_new_opening(const WatchedIde& ide, const GuardContainer& container) const {
    if (container.opening != 0) {
        return container.opening > setup_.newest_opening.value_or(0);
    }
    // A kernel that numbers no disks: only an IDE that is no older than the guard repeats nothing.
    return ide.facts_read && ide.facts.start_time >= setup_.start_time;
}

void GuardService::closed(WatchedIde& ide, const std::string& digits) {
    ide.containers.erase(digits);
    if (const auto opening = opening_.find(ide.id()); opening != opening_.end()) {
        for (Opening& each : opening->second) {
            each.closed = each.closed || each.container.digits == digits;
        }
    }
    if (ide.containers.empty()) {
        if (ide.counting_down()) {
            emit(ide, guard_signal(GuardSignalKind::CountdownCancelled, ide.id()));
        }
        ide.watch_idle(false);
    }
    check_later(setup_.times.login_recheck_ms); // should it still be unlocked
}

void GuardService::unregister(const std::string& id) {
    WatchedIde* ide = find(id);
    if (ide == nullptr) {
        return;
    }
    // A registration that ends with a project open would leave it unwatched: it is locked.
    for (const auto& [digits, container] : ide->containers) {
        if (!is_locking(container)) {
            LockRequest request;
            request.container = container;
            ide->process->left();
            request.ide = ide->process;
            request.folders = ide_trace_folders(ide->ide(), setup_.folders);
            start_lock(std::move(request), {});
        }
    }
    ides_.erase(id);
    g_message("Unregistered %s", id.c_str());
    check_later(setup_.times.login_recheck_ms); // for what it unlocked and had not told of
    settle_sleep();                             // it may have waited for this IDE's answer
}

} // namespace vermilion
