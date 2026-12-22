// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The idle source of an X11 desktop: XInput2's raw input events on the IDE's display, which a
// screensaver's reset (XResetScreenSaver) does not move, read by a helper process of its own.

#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "apps/vermilion-guard/idle_source.h"
#include "apps/vermilion-guard/off_loop_open.h"

typedef struct _GSource GSource;
typedef int GPid;

namespace vermilion {

// Whether `display` names a display of this computer, ":N" or ":N.M" (digits only): the only
// names the X11 source opens. A host before the colon would reach over the network. Pure.
bool is_local_x11_display(const std::string& display);

// The most events the source handles at one wakeup of the main loop.
inline constexpr int kX11EventsPerWakeup = 256;

// Whether an event read from the display is input: a GenericEvent (`type`) of XInput (`extension`
// is the display's XInput opcode `xi_opcode`) whose `evtype` is one of the four raw events the
// source selects, and that no other client sent (`send_event`). Its data is never fetched: the
// event itself is the input. Pure.
bool is_x11_raw_input(int type, bool send_event, int extension, int evtype, int xi_opcode);

// The program that the X11 source starts as its helper: the guard's own, as the kernel has it
// (so a guard replaced on disk by an update still starts its own version).
inline constexpr const char* kOwnProgram = "/proc/self/exe";

// The idle source of an X11 session. Xlib cannot be made safe against its server inside the
// guard (a crafted event aborts the process through an assertion in its XCB layer, R1d-4), so the
// display is never opened here: start() refuses a display name that is_local_x11_display() does
// not accept, and otherwise starts `helper` (the guard's own program) with kX11HelperOption and
// the name, its environment cleared but for HOME and XAUTHORITY (Xlib's own lookup of the
// display's authorization), its descriptors but for the write end of a pipe (kX11HelperFd; 0, 1
// and 2 are /dev/null), and PR_SET_PDEATHSIG, so it ends with the guard. The helper
// (run_x11_helper()) opens the display, asks for XInput 2.2, needs 2.0 at least, and selects on
// the root window the raw key presses, button presses and motions of every master device, and from
// 2.2 the raw touch beginnings: they come whichever window has the focus and, from 2.1, during
// another program's grab too. Its first byte says whether it started (x11_helper_refusal()); a
// helper that has not answered within `limit_ms` is killed and the source refused, so nothing
// waits on a display that never answers. After that the pipe is read in the main loop, where
// reading never waits, and the time an Input byte is read is the last input (the helper writes at
// most one a wakeup, judged by is_x11_raw_input(), at most kX11EventsPerWakeup events a wakeup).
// The pipe's end or the helper's end, for any reason (a lost display, a crafted event, a kill), is
// the source stopping; it is never started again. Before any input, the last input is the time
// start() was called. Destroying the source closes the pipe and kills the helper if it has not
// ended; the helper is reaped from the main loop whenever it ends, and no other process is ever
// signalled.
class X11IdleSource final : public IdleSource {
public:
    explicit X11IdleSource(std::string display, int limit_ms = kDisplayOpenMs,
                           std::string helper = kOwnProgram);
    ~X11IdleSource() override;
    X11IdleSource(const X11IdleSource&) = delete;
    X11IdleSource& operator=(const X11IdleSource&) = delete;

    IdleKind kind() const override { return IdleKind::X11; }
    // A refusal says which step failed: a name not of this computer, a helper that could not be
    // started, a display that could not be opened or did not answer in time, no XInput 2, or the
    // selection refused.
    void start(IdleSourceEvents events) override;
    bool working() const override { return working_; }
    std::int64_t last_input_us(std::int64_t now_us) const override;

private:
    struct Link;
    struct Callbacks;
    friend struct Callbacks;

    bool spawn_helper();
    void read_pipe(bool hung_up);
    void give_up();                          // the time limit passed before the first byte
    void ended();                            // the pipe or the helper ended
    void answer(const std::string& refusal); // `started`, once (empty: ok)

    std::string name_;
    int limit_ms_ = kDisplayOpenMs;
    std::string helper_;
    std::shared_ptr<Link> link_; // the child watch reaches the source through it; cut when it goes
    GPid pid_ = 0;               // the helper, once started
    bool exited_ = false;        // the helper has been reaped
    int pipe_ = -1;              // the pipe's read end
    GSource* watch_ = nullptr;   // the pipe in the main loop
    GSource* timer_ = nullptr;   // the time limit, or the early refusal
    std::string early_refusal_;
    IdleSourceEvents events_;
    bool answered_ = false;
    bool working_ = false;
    std::int64_t last_input_us_ = 0;
};

} // namespace vermilion
