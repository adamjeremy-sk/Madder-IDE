// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The worker's task: GTask runs the work in its pool and calls back on the caller's main context;
// the lock's pool, a GThreadPool of its own, does the same.

#include "apps/vermilion-guard/worker_task.h"

#include <gio/gio.h>

#include <memory>
#include <utility>

namespace vermilion {
namespace {

struct Work {
    std::function<void()> work;
    std::function<void()> done;
    GMainContext* context = nullptr; // the lock pool's: where `done` runs
};

// Runs a lock pool's work, then hands `done` to its context through an idle source of its own
// (never g_main_context_invoke(), which may call it on this thread while the loop is not running).
void run_lock_work(gpointer data, gpointer) {
    auto* job = static_cast<Work*>(data);
    job->work();
    GSource* idle = g_idle_source_new();
    g_source_set_priority(idle, G_PRIORITY_DEFAULT);
    g_source_set_callback(
        idle,
        [](gpointer data) -> gboolean {
            const std::function<void()> done = std::move(static_cast<Work*>(data)->done);
            done();
            return G_SOURCE_REMOVE;
        },
        job,
        [](gpointer data) {
            auto* job = static_cast<Work*>(data);
            g_main_context_unref(job->context);
            delete job;
        });
    g_source_attach(idle, job->context);
    g_source_unref(idle);
}

} // namespace

void run_on_worker(std::function<void()> work, std::function<void()> done) {
    GTask* task = g_task_new(
        nullptr, nullptr,
        [](GObject*, GAsyncResult* result, gpointer) {
            auto* job = static_cast<Work*>(g_task_get_task_data(G_TASK(result)));
            const std::function<void()> done = std::move(job->done);
            done();
        },
        nullptr);
    g_task_set_task_data(task,
                         std::make_unique<Work>(Work{std::move(work), std::move(done)}).release(),
                         [](gpointer data) { delete static_cast<Work*>(data); });
    g_task_run_in_thread(task, [](GTask* running, gpointer, gpointer data, GCancellable*) {
        static_cast<Work*>(data)->work();
        g_task_return_boolean(running, TRUE);
    });
    g_object_unref(task);
}

void run_on_lock_worker(std::function<void()> work, std::function<void()> done) {
    // Made once, never freed: no limit on its threads, which it shares with GLib's idle ones.
    static GThreadPool* const pool = g_thread_pool_new(run_lock_work, nullptr, -1, FALSE, nullptr);
    g_thread_pool_push(pool,
                       std::make_unique<Work>(Work{std::move(work), std::move(done),
                                                   g_main_context_ref_thread_default()})
                           .release(),
                       nullptr);
}

} // namespace vermilion
