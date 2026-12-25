# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# The project library madder_project: Madder's own names, folders and version; the project files'
# XML, the .madder folder, the project files themselves, and the encrypted projects' LUKS2 header
# check, names,
# cryptsetup's commands, run through GIO, the recovery key, the container's file, made, filled and
# grown, the udisks calls on a D-Bus connection (with the guard's own: the forced unmount and the
# person's loops), the container opened, checked and locked, containers made and grown, and their
# passwords changed, and the recovery folder inside one; and
# the IDE's crash notes: the record and the pipe its crash handler writes, the memory maps, the
# build ID and the name map that the guard names the functions with; the guard's fixed times
# with the lock time of encrypted projects, read from settings.ini; and the messages of the guard
# on the session bus with the IDE's client of it; and the guard's install: the person's systemd
# user manager, the system bus at its fixed socket, and the guard's unit with logind's linger.
# madder and its guard link it. It reads with expat, which Vermilion Editor never links.
add_library(madder_project STATIC madder_program.cpp xml_tree.cpp xml_messages.cpp xml_reader.cpp xml_writer.cpp
    xml_allowlist.cpp folder_read.cpp folder_write.cpp project_folder.cpp project_format.cpp
    project_file.cpp project_token.cpp user_seal.cpp user_file.cpp project_list.cpp
    project_places.cpp user_store.cpp project_open.cpp project_sequence.cpp luks_header.cpp
    luks_json_text.cpp luks_json.cpp container_name.cpp luks_commands.cpp
    luks_tool.cpp recovery_key.cpp container_file.cpp container_file_system.cpp container_part.cpp udisks_call.cpp
    udisks_client.cpp udisks_guard.cpp container_checks.cpp container_session.cpp container_open.cpp
    container_keys.cpp container_make.cpp encrypted_recovery.cpp header_backup.cpp
    container_backup.cpp crash_record.cpp crash_pipe.cpp process_maps.cpp elf_build_id.cpp
    name_map.cpp guard_settings.cpp guard_protocol.cpp guard_protocol_parse.cpp guard_client.cpp
    systemd_user.cpp system_bus.cpp guard_install.cpp guard_install_lock.cpp project_dictionary.cpp)
target_include_directories(madder_project PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(madder_project
    PUBLIC vermilion_core
    PRIVATE vermilion_warnings vermilion_noexc PkgConfig::GLIB2 PkgConfig::GIO2 PkgConfig::JSONGLIB
    PkgConfig::EXPAT)
# Madder's version (the top CMakeLists.txt), for this one file, so a new version recompiles only it.
set_source_files_properties(madder_program.cpp PROPERTIES
    COMPILE_DEFINITIONS "MADDER_VERSION=\"${MADDER_VERSION}\"")
