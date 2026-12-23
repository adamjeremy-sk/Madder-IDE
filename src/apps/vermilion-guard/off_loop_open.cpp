// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The opening on a worker thread: the task that runs it, the timer that gives it up, and the
// closing of a handle that nobody takes any more.

#include "apps/vermilion-guard/off_loop_open.h"

#include <gio/gio.h>

#include <memory>
#include <utility>

namespace vermilion {

// What the opening's thread holds. Only the owner's thread reads or changes `owner`; the opening's
// thread reads only `open` and `context`, set before it starts.
struct OffLoopOpen::Job {
    Open open;
    CloseHandle close = nullptr;
    OffLoopOpen* owner = nullptr;    // null once the opening was answered or given up
    GMainContext* context = nullptr; // the owner's, where the answer goes
    ~Job() {
        if (context != nullptr) {
            g_main_context_unref(context);
        }
    }
};

namespace {

struct Closing {
    CloseHandle close;
    void* handle;
};

void drop(GSource*& source) {
    if (source != nullptr) {
        g_source_destroy(source);
        g_source_unref(source);
        source = nullptr;
    }
}

} // namespace

void close_off_loop(CloseHandle close, void* handle) {
    GThread* thread = g_thread_new(
        "vermilion-close",
        [](gpointer data) -> gpointer {
            const std::unique_ptr<Closing> closing(static_cast<Closing*>(data));
            closing->close(closing->handle);
            return nullptr;
        },
        std::make_unique<Closing>(Closing{close, handle}).release());
    g_thread_unref(thread); // detached: it ends by itself
}

struct OffLoopOpen::Callbacks {
    // What the opening's thread hands back to the owner's context.
    struct Answer {
        std::shared_ptr<Job> job;
        OpenedHandle opened;
    };

    // On a thread of its own, never GTask's pool, which the lock's work uses (R1d-8).
    static gpointer work(gpointer data) {
        const std::unique_ptr<std::shared_ptr<Job>> job(static_cast<std::shared_ptr<Job>*>(data));
        auto* answer = new Answer{*job, (*job)->open()};
        // A source of the owner's context, never g_main_context_invoke_full(), which runs it on
        // this thread while nobody runs that context (S3-O1).
        GSource* idle = g_idle_source_new();
        g_source_set_priority(idle, G_PRIORITY_DEFAULT);
        g_source_set_callback(idle, opened, answer,
                              [](gpointer data) { delete static_cast<Answer*>(data); });
        g_source_attach(idle, (*job)->context);
        g_source_unref(idle);
        return nullptr;
    }

    static gboolean opened(gpointer data) {
        const Answer& answer = *static_cast<Answer*>(data);
        const std::shared_ptr<Job> job = answer.job;
        if (job->owner == nullptr) {
            if (answer.opened.handle != nullptr) {
                close_off_loop(job->close, answer.opened.handle); // too late: nobody takes it
            }
            return G_SOURCE_REMOVE;
        }
        job->owner->finish(answer.opened); // last: it may destroy the owner
        return G_SOURCE_REMOVE;
    }

    static gboolean late(gpointer data) {
        auto* self = static_cast<OffLoopOpen*>(data);
        drop(self->timer_);
        self->finish(OpenedHandle{nullptr, 0, self->late_refusal_}); // last
        return G_SOURCE_REMOVE;
    }
};

OffLoopOpen::~OffLoopOpen() {
    if (job_ != nullptr) {
        job_->owner = nullptr;
    }
    drop(timer_);
}

void OffLoopOpen::start(Open open, CloseHandle close, int limit_ms, std::string late_refusal,
                        Done done) {
    late_refusal_ = std::move(late_refusal);
    done_ = std::move(done);
    job_ = std::make_shared<Job>();
    job_->open = std::move(open);
    job_->close = close;
    job_->owner = this;
    job_->context = g_main_context_ref_thread_default();
    GThread* thread = g_thread_new("vermilion-open", Callbacks::work,
                                   std::make_unique<std::shared_ptr<Job>>(job_).release());
    g_thread_unref(thread); // detached: it ends with its opening's own time limit
    timer_ = g_timeout_source_new(static_cast<guint>(limit_ms));
    g_source_set_callback(timer_, Callbacks::late, this, nullptr);
    g_source_attach(timer_, g_main_context_get_thread_default());
}

void OffLoopOpen::finish(const OpenedHandle& opened) {
    job_->owner = nullptr; // a handle that comes after the time limit is closed
    drop(timer_);
    const OpenedHandle answer = opened; // the caller's may be gone with this object
    const Done done = std::move(done_);
    if (done) {
        done(answer); // last: it may destroy this object
    }
}

} // namespace vermilion
