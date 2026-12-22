// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The X11 idle source: its helper started with a pipe, the pipe read in the main loop, a helper
// that does not answer in time killed, and the helper's end turned into a stop.

#include "apps/vermilion-guard/idle_x11.h"

#include <fcntl.h>
#include <glib-unix.h>
#include <glib.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <utility>
#include <vector>

#include <X11/Xlib.h>
#include <X11/extensions/XInput2.h>
// Xlib's macro for its own int status would replace core's Status below.
#undef Status

#include "apps/vermilion-guard/x11_helper.h"

namespace vermilion {

namespace {

constexpr const char* kLostReason = "The X display closed its connection, or its helper ended";
constexpr const char* kNotLocalReason = "The IDE's X display is not a display of this computer";
constexpr const char* kLateReason = "The IDE's X display did not answer in time";
constexpr const char* kNoHelperReason = "Could not start the guard's X11 helper";

void die_with_the_guard(gpointer /*data*/) {
    ::prctl(PR_SET_PDEATHSIG, SIGKILL);
}

void drop(GSource*& source) {
    if (source != nullptr) {
        g_source_destroy(source);
        g_source_unref(source);
        source = nullptr;
    }
}

} // namespace

bool is_local_x11_display(const std::string& display) {
    const auto digits = [](const std::string& text) {
        return !text.empty() &&
               std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
    };
    if (display.size() < 2 || display[0] != ':') {
        return false;
    }
    const std::string rest = display.substr(1);
    const std::size_t dot = rest.find('.');
    return dot == std::string::npos ? digits(rest)
                                    : digits(rest.substr(0, dot)) && digits(rest.substr(dot + 1));
}

bool is_x11_raw_input(int type, bool send_event, int extension, int evtype, int xi_opcode) {
    const bool raw = evtype == XI_RawKeyPress || evtype == XI_RawButtonPress ||
                     evtype == XI_RawMotion || evtype == XI_RawTouchBegin;
    return type == GenericEvent && !send_event && extension == xi_opcode && raw;
}

struct X11IdleSource::Link {
    X11IdleSource* source = nullptr; // cut when the source goes
};

struct X11IdleSource::Callbacks {
    static void free_link(gpointer link) { delete static_cast<std::shared_ptr<Link>*>(link); }

    static X11IdleSource* source_of(gpointer link) {
        return (*static_cast<std::shared_ptr<Link>*>(link))->source;
    }

    static gboolean readable(gint /*fd*/, GIOCondition condition, gpointer self) {
        static_cast<X11IdleSource*>(self)->read_pipe((condition & (G_IO_HUP | G_IO_ERR)) != 0);
        return G_SOURCE_CONTINUE; // an ended helper has destroyed this watch already
    }

    static gboolean late(gpointer self) {
        static_cast<X11IdleSource*>(self)->give_up();
        return G_SOURCE_CONTINUE; // give_up() has destroyed this timer already
    }

    static gboolean refuse_later(gpointer self) {
        auto* source = static_cast<X11IdleSource*>(self);
        drop(source->timer_);
        source->answer(source->early_refusal_);
        return G_SOURCE_REMOVE;
    }

    // The helper ended: reaped here, whether or not its source still lives.
    static void exited(GPid pid, gint status, gpointer link) {
        g_spawn_close_pid(pid);
        if (X11IdleSource* source = source_of(link)) {
            if (WIFSIGNALED(status)) {
                g_message("The guard's X11 helper ended by signal %d", WTERMSIG(status));
            }
            source->exited_ = true;
            if (source->watch_ != nullptr) {
                source->read_pipe(true); // what it wrote before it ended comes first
            } else {
                source->ended();
            }
        }
    }
};

X11IdleSource::X11IdleSource(std::string display, int limit_ms, std::string helper)
    : name_(std::move(display)), limit_ms_(limit_ms), helper_(std::move(helper)),
      link_(std::make_shared<Link>(Link{this})) {}

X11IdleSource::~X11IdleSource() {
    link_->source = nullptr;
    drop(watch_);
    drop(timer_);
    if (pipe_ >= 0) {
        ::close(pipe_); // the helper sees the pipe end
    }
    if (pid_ > 0 && !exited_) {
        ::kill(pid_, SIGKILL); // its own child, not yet reaped: the watch below reaps it
    }
}

void X11IdleSource::start(IdleSourceEvents events) {
    events_ = std::move(events);
    last_input_us_ = g_get_monotonic_time();
    early_refusal_ = is_local_x11_display(name_) ? std::string() : std::string(kNotLocalReason);
    if (early_refusal_.empty() && !spawn_helper()) {
        early_refusal_ = kNoHelperReason;
    }
    if (!early_refusal_.empty()) { // told from the main loop, never from inside start()
        timer_ = g_idle_source_new();
        g_source_set_callback(timer_, Callbacks::refuse_later, this, nullptr);
        g_source_attach(timer_, g_main_context_get_thread_default());
        return;
    }
    timer_ = g_timeout_source_new(static_cast<guint>(limit_ms_));
    g_source_set_callback(timer_, Callbacks::late, this, nullptr);
    g_source_attach(timer_, g_main_context_get_thread_default());
}

bool X11IdleSource::spawn_helper() {
    int ends[2];
    if (::pipe2(ends, O_CLOEXEC) != 0) {
        return false;
    }
    std::vector<std::string> environment; // Xlib's lookup of the display's cookie, nothing else
    for (const char* name : {"HOME", "XAUTHORITY"}) {
        if (const char* value = g_getenv(name)) {
            environment.push_back(std::string(name) + "=" + value);
        }
    }
    std::vector<char*> envp;
    for (std::string& each : environment) {
        envp.push_back(each.data());
    }
    envp.push_back(nullptr);
    const std::string option = kX11HelperOption;
    char* argv[] = {helper_.data(), const_cast<char*>(option.c_str()), name_.data(), nullptr};
    const gint source_fds[] = {ends[1]};
    const gint target_fds[] = {kX11HelperFd};
    GPid pid = 0;
    const auto flags = static_cast<GSpawnFlags>(
        G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL);
    const bool spawned = g_spawn_async_with_pipes_and_fds(
        nullptr, argv, envp.data(), flags, die_with_the_guard, nullptr, -1, -1, -1, source_fds,
        target_fds, 1, &pid, nullptr, nullptr, nullptr, nullptr);
    ::close(ends[1]);
    if (!spawned) {
        ::close(ends[0]);
        return false;
    }
    pid_ = pid;
    pipe_ = ends[0];
    ::fcntl(pipe_, F_SETFL, ::fcntl(pipe_, F_GETFL) | O_NONBLOCK);
    GSource* child = g_child_watch_source_new(pid_);
    g_source_set_callback(child, G_SOURCE_FUNC(Callbacks::exited), new std::shared_ptr<Link>(link_),
                          Callbacks::free_link);
    g_source_attach(child, g_main_context_get_thread_default());
    g_source_unref(child); // the context keeps it until the helper is reaped
    watch_ = g_unix_fd_source_new(pipe_, static_cast<GIOCondition>(G_IO_IN | G_IO_HUP | G_IO_ERR));
    g_source_set_callback(watch_, G_SOURCE_FUNC(Callbacks::readable), this, nullptr);
    g_source_attach(watch_, g_main_context_get_thread_default());
    return true;
}

std::int64_t X11IdleSource::last_input_us(std::int64_t /*now_us*/) const {
    return last_input_us_;
}

void X11IdleSource::read_pipe(bool hung_up) {
    std::string refusal;
    bool first_now = false;
    bool closed = hung_up;
    char bytes[64];
    for (int reads = 0; reads < 16; ++reads) {
        const ssize_t got = ::read(pipe_, bytes, sizeof bytes);
        if (got == 0) {
            closed = true;
            break;
        }
        if (got < 0) {
            break; // EAGAIN: all read
        }
        for (ssize_t i = 0; i < got; ++i) {
            if (!answered_ && !first_now) {
                first_now = true;
                const char* why = x11_helper_refusal(bytes[i]);
                refusal = why != nullptr ? why : "";
                working_ = why == nullptr;
            } else if (bytes[i] == kX11HelperInput && working_) {
                last_input_us_ = std::max(last_input_us_, g_get_monotonic_time());
            }
        }
    }
    if (first_now) {
        drop(timer_);
        if (closed && working_) {
            closed = false; // told once started: the next wakeup sees the end again
        }
        answer(refusal); // last: it may destroy the source
        return;
    }
    if (closed) {
        ended();
    }
}

void X11IdleSource::give_up() {
    drop(timer_);
    if (pid_ > 0 && !exited_) {
        ::kill(pid_, SIGKILL); // stuck in its opening: its own child, not yet reaped
    }
    answer(kLateReason);
}

void X11IdleSource::ended() {
    drop(watch_);
    if (!answered_) {
        drop(timer_);
        answer("The guard's X11 helper ended before it answered");
        return;
    }
    if (!working_) {
        return; // refused, or stopped already
    }
    working_ = false;
    const auto stopped = std::move(events_.stopped);
    if (stopped) {
        stopped(kLostReason); // last: it may destroy the source
    }
}

void X11IdleSource::answer(const std::string& refusal) {
    if (answered_) {
        return;
    }
    answered_ = true;
    if (!refusal.empty()) {
        working_ = false;
        drop(watch_);
    }
    const auto started = std::move(events_.started);
    if (started) {
        started(refusal.empty() ? ok_status() : Status::err(Error{refusal})); // last
    }
}

} // namespace vermilion
