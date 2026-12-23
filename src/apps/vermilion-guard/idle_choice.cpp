// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The idle source's choice: the kinds to try for a desktop, the chooser that starts them in turn,
// and the IDE's own input counted beside the chosen source.

#include "apps/vermilion-guard/idle_choice.h"

#include <algorithm>
#include <utility>

#include "apps/vermilion-guard/idle_wayland.h"
#include "apps/vermilion-guard/idle_x11.h"
#include "project/guard_settings.h"

namespace vermilion {

std::vector<IdleKind> idle_kinds_to_try(const GuardIde& ide) {
    std::vector<IdleKind> kinds;
    if (ide.desktop.find("GNOME") != std::string::npos) {
        kinds.push_back(IdleKind::Gnome);
    }
    if (is_local_wayland_display(ide.wayland_display) &&
        (!is_kde_wayland(ide) || ide.kde_idle_notice)) {
        kinds.push_back(IdleKind::Wayland);
    }
    if (ide.session_type == "x11" && is_local_x11_display(ide.display)) {
        kinds.push_back(IdleKind::X11);
    }
    return kinds;
}

bool is_kde_wayland(const GuardIde& ide) {
    return ide.desktop.find("KDE") != std::string::npos && !ide.wayland_display.empty();
}

std::int64_t kde_notice_last_input_us(std::int64_t last_input_us, std::int64_t ide_input_us,
                                      int lock_minutes) {
    const std::int64_t lock_us = std::int64_t{usable_lock_minutes(lock_minutes)} * 60 * 1000000;
    return std::min(last_input_us, ide_input_us + (kKdeOwnInputUs - lock_us));
}

std::int64_t combined_last_input_us(const IdleSource* source, std::int64_t ide_input_us,
                                    std::int64_t now_us) {
    if (source == nullptr || !source->working()) {
        return ide_input_us;
    }
    return std::max(source->last_input_us(now_us), ide_input_us);
}

IdleChooser::IdleChooser(std::vector<IdleKind> kinds, IdleSourceMaker make,
                         IdleChooserEvents events)
    : kinds_(std::move(kinds)), make_(std::move(make)), events_(std::move(events)) {}

IdleChooser::~IdleChooser() {
    *alive_ = false;
}

void IdleChooser::start() {
    if (!kinds_.empty() && next_ == 0) {
        try_next();
    }
}

const IdleSource* IdleChooser::source() const {
    return chosen_ != nullptr && chosen_->working() ? chosen_.get() : nullptr;
}

std::int64_t IdleChooser::last_input_us(std::int64_t ide_input_us, std::int64_t now_us) const {
    return combined_last_input_us(source(), ide_input_us, now_us);
}

void IdleChooser::try_next() {
    if (next_ >= kinds_.size()) {
        if (events_.chosen) {
            events_.chosen(nullptr);
        }
        return;
    }
    trying_ = make_(kinds_[next_++]);
    IdleSourceEvents events;
    events.started = [this](const Status& status) { on_started(status); };
    events.stopped = [this](const std::string& reason) { on_stopped(reason); };
    trying_->start(std::move(events)); // its answer never comes from inside start()
}

void IdleChooser::on_started(const Status& status) {
    std::unique_ptr<IdleSource> tried = std::move(trying_);
    if (status.is_ok()) {
        chosen_ = std::move(tried);
        if (events_.chosen) {
            events_.chosen(chosen_.get());
        }
        return;
    }
    // The status may be the source's own: its words are copied before the source goes, which a
    // source allows inside its callbacks.
    const std::string reason = status.error().message;
    const IdleKind kind = tried->kind();
    tried.reset();
    const std::shared_ptr<bool> alive = alive_;
    if (events_.failed) {
        events_.failed(kind, reason);
    }
    if (*alive) {
        try_next();
    }
}

void IdleChooser::on_stopped(const std::string& reason) {
    if (events_.stopped) {
        events_.stopped(reason);
    }
}

} // namespace vermilion
