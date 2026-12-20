# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# The tests of the project library (src/project): the project files' XML with the replay of the
# fuzz target's inputs, the .vermilion folder and its files, projects listed, opened and closed,
# and the LUKS2 header check, on headers built in code (luks_fixture) and made by the real
# cryptsetup at a cheap cost (those fail, rather than skip, without cryptsetup).
add_executable(vermilion_project_tests xml_tree_test.cpp xml_messages_test.cpp xml_reader_test.cpp
    xml_reader_refusals_test.cpp xml_writer_test.cpp xml_round_trip_test.cpp xml_allowlist_test.cpp
    xml_fuzz_one.cpp xml_fuzz_replay_test.cpp folder_read_test.cpp folder_write_test.cpp
    project_folder_test.cpp project_file_test.cpp user_seal_test.cpp project_token_test.cpp
    user_file_test.cpp project_list_test.cpp project_places_test.cpp user_store_test.cpp
    project_open_test.cpp project_sequence_test.cpp luks_fixture.cpp luks_header_test.cpp
    luks_json_test.cpp luks_header_cryptsetup_test.cpp luks_fuzz_one.cpp
    container_name_test.cpp)
target_link_libraries(vermilion_project_tests PRIVATE
    GTest::gtest_main
    vermilion_project
    vermilion_warnings
    PkgConfig::GLIB2
    PkgConfig::JSONGLIB)
# The fuzz target's seeds and the inputs it has found, replayed by xml_fuzz_replay_test.cpp.
target_compile_definitions(vermilion_project_tests PRIVATE
    VERMILION_FUZZ_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fuzz")
gtest_discover_tests(vermilion_project_tests)

# LinkCheck.Probe: check_links.sh finds expat in a program that reads XML through the project
# library, so LinkCheck.Vermilion would find it in the light editor (M3.1).
add_executable(vermilion_link_probe link_probe.cpp)
target_link_libraries(vermilion_link_probe PRIVATE vermilion_project vermilion_warnings)
add_test(NAME LinkCheck.Probe
    COMMAND ${CMAKE_SOURCE_DIR}/tools/check_links.sh $<TARGET_FILE:vermilion_link_probe>
    $<TARGET_FILE:vermilion_project>)
set_tests_properties(LinkCheck.Probe PROPERTIES SKIP_RETURN_CODE 77
    PASS_REGULAR_EXPRESSION "FORBIDDEN-LIBRARY libexpat[.]so[.]1")

# The libFuzzer target over the reader, the allowlist and the writer (VERMILION_FUZZ, clang only).
# CI's fuzz job runs it for a minute: a corpus folder of its own, the seeds in fuzz/seeds and the
# words in fuzz/xml.dict.
if(VERMILION_FUZZ)
    add_executable(vermilion_xml_fuzz fuzz/xml_fuzz.cpp xml_fuzz_one.cpp)
    target_include_directories(vermilion_xml_fuzz PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(vermilion_xml_fuzz PRIVATE
        vermilion_project
        vermilion_warnings
        PkgConfig::GLIB2)
    target_link_options(vermilion_xml_fuzz PRIVATE -fsanitize=fuzzer)
    # luks_fixture reseals the headers it changes; it reports misuse through GoogleTest.
    add_executable(vermilion_luks_fuzz luks_fuzz_one.cpp luks_fixture.cpp)
    target_include_directories(vermilion_luks_fuzz PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(vermilion_luks_fuzz PRIVATE
        GTest::gtest
        vermilion_project
        vermilion_warnings
        PkgConfig::GLIB2)
    target_link_options(vermilion_luks_fuzz PRIVATE -fsanitize=fuzzer)
endif()
