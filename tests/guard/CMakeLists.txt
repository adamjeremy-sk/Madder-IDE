# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# The tests of the guard's library (src/apps/vermilion-guard): the drive's users found among
# children the test starts (test_children) and in a /proc built in the test's folder, the /proc
# lines they are read from, the session's core, and programs ended. A test ends only the children it
# started itself. Then the traces of the drive's files, cleaned in a temporary home (trace_fixture)
# from thumbnails built in code (test_png), gvfs's notes and the recently used files list. Then the
# idle schedule, on timelines of input, work and the screen's lock. Then the idle sources: their
# choice over fake sources; X11 on the test's display with input made by XTest (skipped with "no
# display" without one, as the UI tests are: CI runs the tests under Xvfb and fails on that skip)
# and on a private Xvfb ended under it; GNOME against a fake Mutter on a private bus (fake_mutter,
# which needs dbus-daemon); Wayland's notices on tables, a stand-in compositor that offers version 2
# of the idle notice (test_compositor.cpp, vermilion_guard_test_compositor, with the protocol's
# server code made by wayland-scanner), and a headless sway that the test starts (skipped with
# "sway is not installed" without it). Then logind's delay locks and the person's
# sessions against a fake logind on a private bus (fake_logind, which needs dbus-daemon too), and
# the XFCE screensaver's state against a fake screensaver on another. Then the secure lock: its
# crash note, one cleaning of the traces with gvfs's daemon on the project tests' fake user manager
# (fake_systemd), the mounts inside a drive, the lock's steps and its course on the main loop, and
# the login check, against the project tests' fake udisks (fake_udisks) with a container opened on
# it (lock_fixture) and fake finders and enders that never reach a real process. Then the service:
# the crash pipe read in whole records, a pidfd's end, the IDE's facts read at registration, the
# store of each session's last input, a container checked with udisks, and the service end to end
# on a private session bus with the fake logind, the fake udisks and the IDE's own client in this
# process (service_fixture), or a stand-in IDE that crashes through the real crash handler, a
# program of its own (test_ide.cpp, vermilion_guard_test_ide).
set(TEST_IDLE_NOTIFY_HEADER ${CMAKE_CURRENT_BINARY_DIR}/ext-idle-notify-v1-server-protocol.h)
add_custom_command(OUTPUT ${TEST_IDLE_NOTIFY_HEADER}
    COMMAND ${WAYLAND_SCANNER_PROGRAM} server-header
        ${WAYLAND_PROTOCOLS_DIR}/staging/ext-idle-notify/ext-idle-notify-v1.xml
        ${TEST_IDLE_NOTIFY_HEADER}
    DEPENDS ${WAYLAND_PROTOCOLS_DIR}/staging/ext-idle-notify/ext-idle-notify-v1.xml VERBATIM)
add_executable(vermilion_guard_test_compositor test_compositor.cpp ${TEST_IDLE_NOTIFY_HEADER}
    $<TARGET_OBJECTS:vermilion_idle_notify>)
target_include_directories(vermilion_guard_test_compositor PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(vermilion_guard_test_compositor PRIVATE vermilion_warnings vermilion_noexc
    PkgConfig::WAYLAND_SERVER)

add_executable(vermilion_guard_test_ide test_ide.cpp)
target_link_libraries(vermilion_guard_test_ide PRIVATE vermilion_project vermilion_warnings
    vermilion_noexc PkgConfig::GLIB2 PkgConfig::GIO2)

add_executable(vermilion_guard_tests test_children.cpp drive_users_test.cpp drive_finder_test.cpp drive_sockets_test.cpp
    proc_lines_test.cpp session_core_test.cpp program_ending_test.cpp test_png.cpp trace_fixture.cpp
    png_text_test.cpp trace_prefixes_test.cpp thumbnail_clean_test.cpp
    gvfs_metadata_clean_test.cpp recent_clean_test.cpp guard_schedule_test.cpp
    idle_choice_test.cpp test_server.cpp idle_x11_test.cpp fake_mutter.cpp idle_gnome_test.cpp
    idle_wayland_test.cpp fake_logind.cpp logind_watch_test.cpp logind_sessions_test.cpp
    xfce_screensaver_test.cpp ../project/fake_udisks.cpp ../project/fake_udisks_calls.cpp
    ../project/fake_systemd.cpp ../project/private_bus.cpp lock_fixture.cpp crash_note_test.cpp
    trace_cleaning_test.cpp opening_test.cpp
    inner_mounts_test.cpp lock_steps_test.cpp secure_lock_test.cpp secure_lock_traces_test.cpp
    secure_lock_waits_test.cpp login_sweep_test.cpp crash_reader_test.cpp ide_facts_test.cpp
    input_store_test.cpp
    container_check_test.cpp service_fixture.cpp guard_service_test.cpp
    guard_service_session_test.cpp guard_crash_test.cpp guard_ide_test.cpp
    guard_service_locks_test.cpp guard_service_orphans_test.cpp guard_service_sleep_test.cpp
    guard_service_login_test.cpp guard_service_answers_test.cpp guard_service_openings_test.cpp random_fixture.cpp
    guard_service_random_test.cpp
    off_loop_open_test.cpp)
target_compile_definitions(vermilion_guard_tests PRIVATE
    VERMILION_GUARD_TEST_IDE="$<TARGET_FILE:vermilion_guard_test_ide>"
    VERMILION_GUARD_TEST_COMPOSITOR="$<TARGET_FILE:vermilion_guard_test_compositor>"
    VERMILION_GUARD_PROGRAM="$<TARGET_FILE:vermilion-guard>")
add_dependencies(vermilion_guard_tests vermilion_guard_test_ide vermilion_guard_test_compositor
    vermilion-guard)
target_include_directories(vermilion_guard_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/project)
target_link_libraries(vermilion_guard_tests PRIVATE
    GTest::gtest_main
    vermilion_guard
    vermilion_warnings
    PkgConfig::GLIB2
    PkgConfig::GIO2
    PkgConfig::X11
    PkgConfig::XTST
    PkgConfig::WAYLAND_CLIENT)
gtest_discover_tests(vermilion_guard_tests)
