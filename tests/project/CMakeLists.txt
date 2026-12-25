# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# The tests of the project library (src/project): the project files' XML with the replay of the fuzz
# target's inputs, the .vermilion folder and its files, projects listed, opened and closed, the
# LUKS2 header check, on headers built in code (luks_fixture) and made by the real cryptsetup at a
# cheap cost (those fail, rather than skip, without cryptsetup), with the replay of its fuzz
# target's inputs, the containers' names, cryptsetup's commands and the tool that runs them (against
# a fake script and, at a cheap cost, the real cryptsetup), the recovery key, the container's file,
# and the udisks client (the guard's own calls too) against a fake udisks on a private bus
# (fake_udisks, which needs dbus-daemon: its tests fail without it), and the container opened,
# checked and locked (also when udisks answers late), made, grown and its keys changed against that
# fake, with the real cryptsetup, and the recovery folder inside a container; and the crash notes'
# parts: the record, the pipe and the handler (in crashing children: crash_child), the memory maps,
# the build ID, the name map, and tools/name_map.sh on the test program itself (skipped without nm
# and readelf), which names the frames of a crash; the lock time read from settings.ini; and the
# guard's messages, with the IDE's client of the guard against a fake guard on a private bus
# (fake_guard, which needs dbus-daemon as fake_udisks does); and the guard's install: its unit text,
# and the systemd user manager's calls, the install and the uninstall against a fake user manager
# and logind's linger on two private buses (fake_systemd, which needs dbus-daemon too).
add_executable(vermilion_project_tests xml_tree_test.cpp xml_messages_test.cpp xml_reader_test.cpp
    xml_reader_refusals_test.cpp xml_writer_test.cpp xml_round_trip_test.cpp xml_allowlist_test.cpp
    xml_fuzz_one.cpp xml_fuzz_replay_test.cpp folder_read_test.cpp folder_write_test.cpp
    project_folder_test.cpp project_file_test.cpp user_seal_test.cpp project_token_test.cpp
    user_file_test.cpp project_list_test.cpp project_places_test.cpp user_store_test.cpp
    project_open_test.cpp project_sequence_test.cpp luks_fixture.cpp luks_header_test.cpp
    luks_json_test.cpp luks_header_cryptsetup_test.cpp luks_fuzz_one.cpp luks_fuzz_replay_test.cpp
    container_name_test.cpp luks_commands_test.cpp luks_tool_test.cpp
    luks_tool_cryptsetup_test.cpp recovery_key_test.cpp container_file_test.cpp container_part_test.cpp fake_udisks.cpp
    fake_udisks_calls.cpp private_bus.cpp udisks_client_test.cpp udisks_guard_test.cpp
    container_checks_test.cpp
    container_open_test.cpp container_late_test.cpp container_make_test.cpp
    container_keys_test.cpp encrypted_recovery_test.cpp project_open_encrypted_test.cpp
    header_backup_test.cpp container_backup_test.cpp crash_record_test.cpp crash_child.cpp
    crash_pipe_test.cpp process_maps_test.cpp elf_build_id_test.cpp name_map_test.cpp
    name_map_script_test.cpp guard_settings_test.cpp fake_guard.cpp guard_protocol_test.cpp
    guard_protocol_refusals_test.cpp guard_client_test.cpp guard_client_calls_test.cpp
    fake_systemd.cpp systemd_user_test.cpp guard_unit_text_test.cpp guard_install_test.cpp
    project_spelling_test.cpp)
target_link_libraries(vermilion_project_tests PRIVATE
    GTest::gtest_main
    vermilion_project
    vermilion_warnings
    PkgConfig::GLIB2
    PkgConfig::GIO2
    PkgConfig::JSONGLIB)
# The fuzz targets' seeds and the inputs they have found, replayed by xml_fuzz_replay_test.cpp and
# luks_fuzz_replay_test.cpp, and the name map's script, run by name_map_script_test.cpp.
target_compile_definitions(vermilion_project_tests PRIVATE
    VERMILION_FUZZ_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fuzz"
    VERMILION_NAME_MAP_SCRIPT="${PROJECT_SOURCE_DIR}/tools/name_map.sh")
gtest_discover_tests(vermilion_project_tests)

# Writes the LUKS2 header fuzz target's seeds, built by luks_fixture, into the folder it is given:
# vermilion_luks_seeds tests/project/fuzz/luks_seeds
add_executable(vermilion_luks_seeds fuzz/luks_seeds.cpp luks_fixture.cpp)
target_include_directories(vermilion_luks_seeds PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(vermilion_luks_seeds PRIVATE
    GTest::gtest
    vermilion_project
    vermilion_warnings
    PkgConfig::GLIB2)

# LinkCheck.Probe: check_links.sh finds expat in a program that reads XML through the project
# library, so LinkCheck.Vermilion would find it in the light editor (M3.1).
add_executable(vermilion_link_probe link_probe.cpp)
target_link_libraries(vermilion_link_probe PRIVATE vermilion_project vermilion_warnings)
add_test(NAME LinkCheck.Probe
    COMMAND ${PROJECT_SOURCE_DIR}/editor/tools/check_links.sh $<TARGET_FILE:vermilion_link_probe>
    $<TARGET_FILE:vermilion_project>)
set_tests_properties(LinkCheck.Probe PROPERTIES SKIP_RETURN_CODE 77
    PASS_REGULAR_EXPRESSION "FORBIDDEN-LIBRARY libexpat[.]so[.]1")

# The libFuzzer targets (MADDER_FUZZ, clang only): over the XML reader, the allowlist and the
# writer, and over the LUKS2 header check. CI's fuzz job runs each for a minute: a corpus folder of
# its own, the seeds in fuzz/seeds (with the words in fuzz/xml.dict) and in fuzz/luks_seeds.
if(MADDER_FUZZ)
    add_executable(vermilion_xml_fuzz fuzz/xml_fuzz.cpp xml_fuzz_one.cpp)
    target_include_directories(vermilion_xml_fuzz PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(vermilion_xml_fuzz PRIVATE
        vermilion_project
        vermilion_warnings
        PkgConfig::GLIB2)
    target_link_options(vermilion_xml_fuzz PRIVATE -fsanitize=fuzzer)
    # luks_fixture reseals the headers it changes; it reports misuse through GoogleTest.
    add_executable(vermilion_luks_fuzz fuzz/luks_fuzz.cpp luks_fuzz_one.cpp luks_fixture.cpp)
    target_include_directories(vermilion_luks_fuzz PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(vermilion_luks_fuzz PRIVATE
        GTest::gtest
        vermilion_project
        vermilion_warnings
        PkgConfig::GLIB2)
    target_link_options(vermilion_luks_fuzz PRIVATE -fsanitize=fuzzer)
endif()
