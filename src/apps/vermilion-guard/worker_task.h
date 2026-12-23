// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Work run on a worker thread with its end told on the main loop, so that the guard's slow steps (a
// look through /proc, udisks' calls, the cleaning of the traces) never hold the main loop; the
// lock's own steps on threads of their own, which no other work can queue ahead of.

#pragma once

#include <functional>

namespace vermilion {

// Runs `work` on a worker thread (GTask's pool), then `done` on the default main context that the
// calling thread had at the call, never from inside this call. `work` uses only what it holds
// itself (captured by value or through shared pointers). `done` comes even when its caller has
// gone meanwhile, so it checks first that its object still lives (through a weak pointer).
void run_on_worker(std::function<void()> work, std::function<void()> done);

// The same on the lock's own pool, for the lock's path alone (SecureLock's steps and cleanings,
// the login check's find and cleaning): no work a peer on the bus can start (a ContainerOpened's
// check, a registration's reading) waits there, so none can hold a lock back (R2-2, R2-4). The
// pool has no limit: what it runs is bounded by the locks the guard starts itself, and a step that
// hangs in the kernel (a container on a share that does not answer) holds only its own thread.
void run_on_lock_worker(std::function<void()> work, std::function<void()> done);

} // namespace vermilion
