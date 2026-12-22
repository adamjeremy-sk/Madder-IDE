# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# The project library vermilion_project: the project files' XML, the .vermilion folder, the
# project files themselves, and the encrypted projects' LUKS2 header check, names,
# cryptsetup's commands, run through GIO, the recovery key, the container's file, made, filled and
# grown, the udisks calls on a D-Bus connection, the container opened, checked and locked,
# containers made and grown, and their passwords changed, and the recovery folder inside one.
# Only vermilion-ide links it (from M3.3), and it reads with expat, which the light editor never
# links (LinkCheck.Vermilion).
add_library(vermilion_project STATIC xml_tree.cpp xml_messages.cpp xml_reader.cpp xml_writer.cpp
    xml_allowlist.cpp folder_read.cpp folder_write.cpp project_folder.cpp project_format.cpp
    project_file.cpp project_token.cpp user_seal.cpp user_file.cpp project_list.cpp
    project_places.cpp user_store.cpp project_open.cpp project_sequence.cpp luks_header.cpp
    luks_json_text.cpp luks_json.cpp container_name.cpp luks_commands.cpp
    luks_tool.cpp recovery_key.cpp container_file.cpp container_file_system.cpp container_part.cpp udisks_call.cpp
    udisks_client.cpp udisks_guard.cpp container_checks.cpp container_session.cpp container_open.cpp
    container_keys.cpp container_make.cpp encrypted_recovery.cpp header_backup.cpp
    container_backup.cpp crash_record.cpp crash_pipe.cpp process_maps.cpp elf_build_id.cpp
    name_map.cpp guard_settings.cpp guard_protocol.cpp guard_protocol_parse.cpp guard_client.cpp
    systemd_user.cpp system_bus.cpp project_dictionary.cpp)
target_include_directories(vermilion_project PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(vermilion_project
    PUBLIC vermilion_core
    PRIVATE vermilion_warnings vermilion_noexc PkgConfig::GLIB2 PkgConfig::GIO2 PkgConfig::JSONGLIB
    PkgConfig::EXPAT)
