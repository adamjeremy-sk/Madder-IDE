# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# The guard of encrypted projects (M3.2c): its code in the static library vermilion_guard, which
# only the guard and its tests link: the programs that hold an open project's drive, the session's
# core that is never ended, and the ending of the others; and the traces of the drive's files
# that the desktop keeps (thumbnails, gvfs's notes, recently used files), cleaned at a lock; and
# the schedule that says when an idle IDE's projects lock, and the sources of idle time: X11's raw
# input, GNOME's idle monitor and the Wayland idle notice, whose displays are opened on worker
# threads with a time limit; and logind's sleep and shutdown with the guard's delay locks, the
# person's sessions with their screen locks, and the XFCE screensaver's state; and the secure lock
# of one container (its crash note, the mounts inside its drive, its holders ended, its forced
# unmount and the lock that waits, its traces cleaned), its steps run on worker threads, and the
# login check of the person's unlocked containers; and the service on the session bus: the IDEs it
# registers (their pidfds, crash pipes and facts read at registration, their containers checked
# with udisks, the last input of each session kept in the runtime folder) and every lock it
# starts. It holds no GTK. The program vermilion-guard is main.cpp over it; its install rules come
# with its package at M3.12.

# The client code of ext-idle-notify-v1 (version 2 needs wayland-protocols 1.40), made into the
# build folder: its header for idle_wayland.cpp, its C code in a library of its own, which takes
# no warning options (the code is wayland-scanner's).
set(IDLE_NOTIFY_XML ${WAYLAND_PROTOCOLS_DIR}/staging/ext-idle-notify/ext-idle-notify-v1.xml)
set(IDLE_NOTIFY_HEADER ${CMAKE_CURRENT_BINARY_DIR}/ext-idle-notify-v1-client-protocol.h)
set(IDLE_NOTIFY_CODE ${CMAKE_CURRENT_BINARY_DIR}/ext-idle-notify-v1-protocol.c)
add_custom_command(OUTPUT ${IDLE_NOTIFY_HEADER}
    COMMAND ${WAYLAND_SCANNER_PROGRAM} client-header ${IDLE_NOTIFY_XML} ${IDLE_NOTIFY_HEADER}
    DEPENDS ${IDLE_NOTIFY_XML} VERBATIM)
add_custom_command(OUTPUT ${IDLE_NOTIFY_CODE}
    COMMAND ${WAYLAND_SCANNER_PROGRAM} private-code ${IDLE_NOTIFY_XML} ${IDLE_NOTIFY_CODE}
    DEPENDS ${IDLE_NOTIFY_XML} VERBATIM)
add_library(vermilion_idle_notify OBJECT ${IDLE_NOTIFY_CODE})
target_link_libraries(vermilion_idle_notify PRIVATE PkgConfig::WAYLAND_CLIENT)

add_library(vermilion_guard STATIC drive_users.cpp drive_finder.cpp drive_sockets.cpp session_core.cpp
    program_ending.cpp png_text.cpp trace_prefixes.cpp thumbnail_clean.cpp gvfs_metadata_clean.cpp
    recent_clean.cpp guard_schedule.cpp off_loop_open.cpp idle_choice.cpp idle_x11.cpp
    idle_gnome.cpp idle_wayland.cpp logind_watch.cpp logind_sessions.cpp xfce_screensaver.cpp
    worker_task.cpp crash_note.cpp trace_cleaning.cpp inner_mounts.cpp opening.cpp ide_process.cpp
    lock_steps.cpp
    secure_lock.cpp login_sweep.cpp one_shot.cpp pid_watch.cpp crash_reader.cpp ide_facts.cpp
    input_store.cpp container_check.cpp guard_ide.cpp guard_service.cpp guard_service_ides.cpp
    guard_service_watch.cpp guard_service_locks.cpp guard_service_login.cpp wayland_limits.cpp
    x11_helper.cpp
    ${IDLE_NOTIFY_HEADER}
    $<TARGET_OBJECTS:vermilion_idle_notify>)
target_include_directories(vermilion_guard PUBLIC ${PROJECT_SOURCE_DIR}/src
    PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(vermilion_guard
    PUBLIC vermilion_project vermilion_core
    PRIVATE vermilion_warnings vermilion_noexc PkgConfig::GLIB2 PkgConfig::GIO2 PkgConfig::X11
    PkgConfig::XI PkgConfig::WAYLAND_CLIENT)

add_executable(vermilion-guard main.cpp)
target_link_libraries(vermilion-guard PRIVATE vermilion_guard vermilion_warnings vermilion_noexc
    PkgConfig::GLIB2 PkgConfig::GIO2)
