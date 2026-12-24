add_executable(vermilion_tests core_version_test.cpp translate_test.cpp path_error_test.cpp zoom_test.cpp indent_style_test.cpp print_pages_test.cpp print_options_test.cpp agent_info_test.cpp result_test.cpp redact_test.cpp log_test.cpp document_list_test.cpp text_format_test.cpp text_scan_test.cpp document_list_files_test.cpp open_messages_test.cpp text_format_ids_test.cpp document_list_save_test.cpp save_messages_test.cpp manual_spans_test.cpp manual_page_test.cpp page_history_test.cpp manual_files_test.cpp recovery_file_test.cpp recovery_file_reject_test.cpp recovery_schedule_test.cpp recovery_store_test.cpp recovery_store_files_test.cpp recovery_tracker_test.cpp recovery_tracker_rules_test.cpp recovery_tracker_events_test.cpp recovery_tracker_adopt_test.cpp recovery_offer_test.cpp recovery_question_test.cpp baseline_test.cpp document_list_deleted_test.cpp recovery_answers_test.cpp recovery_blank_test.cpp search_options_test.cpp search_replacement_test.cpp count_text_test.cpp goto_line_test.cpp goto_column_test.cpp search_messages_test.cpp held_events_test.cpp file_hash_test.cpp text_scan_hash_test.cpp settings_file_test.cpp external_change_test.cpp external_messages_test.cpp document_list_encoding_test.cpp recovery_tracker_deleted_test.cpp reload_format_test.cpp external_look_test.cpp external_reload_test.cpp open_arguments_test.cpp open_request_test.cpp open_queue_test.cpp create_questions_test.cpp settings_values_test.cpp colour_mode_test.cpp editor_settings_test.cpp editor_look_test.cpp settings_io_test.cpp manual_table_test.cpp manual_text_test.cpp manual_text_files_test.cpp page_history_forward_test.cpp manual_outline_test.cpp manual_outline_files_test.cpp manual_search_test.cpp manual_search_files_test.cpp manual_results_test.cpp manual_results_files_test.cpp diff_myers_test.cpp diff_engine_test.cpp text_merge_test.cpp text_merge_places_test.cpp changed_words_test.cpp diff_rows_test.cpp diff_source_test.cpp diff_messages_test.cpp diff_job_test.cpp diff_fill_test.cpp diff_disk_test.cpp tab_history_test.cpp batch_place_test.cpp quick_compare_test.cpp diff_recovered_test.cpp diff_arguments_test.cpp start_choice_test.cpp window_size_test.cpp start_settings_test.cpp last_tabs_test.cpp reopen_plan_test.cpp recent_files_test.cpp editing_settings_test.cpp start_timing_test.cpp open_timing_test.cpp early_option_test.cpp launch_arguments_test.cpp default_choices_test.cpp make_default_test.cpp make_default_mime_test.cpp make_default_apply_test.cpp default_messages_test.cpp file_rewrite_test.cpp hash_key_test.cpp file_hash_siphash_test.cpp regular_file_test.cpp large_file_limit_test.cpp saved_check_test.cpp editor_program_test.cpp terminal_text_test.cpp file_time_test.cpp invalid_text_test.cpp recovery_folder_test.cpp encrypted_place_test.cpp encrypted_messages_test.cpp mount_table_test.cpp spell_words_test.cpp spell_word_list_test.cpp spelling_settings_test.cpp spell_language_test.cpp spell_piece_test.cpp)
target_link_libraries(vermilion_tests PRIVATE
    GTest::gtest_main
    vermilion_core
    vermilion_agent
    vermilion_warnings
    PkgConfig::GLIB2
    PkgConfig::GIO2)
target_compile_definitions(vermilion_tests PRIVATE
    VERMILION_MANUAL_DIR="${CMAKE_SOURCE_DIR}/docs/manual")
# The build's version, for this one file only, so a new version recompiles only it.
set_source_files_properties(core_version_test.cpp PROPERTIES
    COMPILE_DEFINITIONS "VERMILION_EXPECTED_VERSION=\"${VERMILION_VERSION}\"")
gtest_discover_tests(vermilion_tests)

add_executable(vermilion_gtkx_tests gtkx_object_ptr_test.cpp gtkx_string_test.cpp gtkx_signal_test.cpp gtkx_async_guard_test.cpp gtkx_bytes_test.cpp)
target_link_libraries(vermilion_gtkx_tests PRIVATE
    GTest::gtest_main
    vermilion_gtkx
    vermilion_warnings)
gtest_discover_tests(vermilion_gtkx_tests)

# One ctest test for the whole file: its checks share one run of eleven seconds on a clock that the
# test moves (the schedule waits five seconds of quiet before it copies).
add_executable(vermilion_recovery_controller_tests recovery_controller_test.cpp)
target_link_libraries(vermilion_recovery_controller_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_warnings
    PkgConfig::GLIB2)
add_test(NAME RecoveryController.Timeline COMMAND vermilion_recovery_controller_tests)
set_tests_properties(RecoveryController.Timeline PROPERTIES TIMEOUT 120)

# The controller taking over the id of a recovered document's copy, and its real clock: a few short
# tests on a real main loop.
add_executable(vermilion_recovery_adopt_tests
    recovery_controller_adopt_test.cpp recovery_clock_test.cpp)
target_link_libraries(vermilion_recovery_adopt_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_warnings
    PkgConfig::GLIB2)
gtest_discover_tests(vermilion_recovery_adopt_tests)

# A document whose file is gone keeps its recovery copy: short tests on a real main loop.
add_executable(vermilion_recovery_deleted_tests recovery_controller_deleted_test.cpp)
target_link_libraries(vermilion_recovery_deleted_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_warnings
    PkgConfig::GLIB2)
gtest_discover_tests(vermilion_recovery_deleted_tests)

# The start-up question's file helpers (a file's time, a copy read on a worker thread), on a real
# main loop. GTK4 is linked for the GIO headers and library only; no widget is created.
add_executable(vermilion_recovery_io_tests recovery_io_test.cpp)
target_link_libraries(vermilion_recovery_io_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_recovery_io_tests)

# The start-up question's walk, with a fake window, the real store and a real main loop. GTK4 is
# linked for the GIO headers (recovery_io.cpp) only; no widget is created.
add_executable(vermilion_recovery_prompt_tests recovery_prompt_test.cpp
    recovery_prompt_ended_test.cpp)
target_link_libraries(vermilion_recovery_prompt_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_recovery_prompt_tests)

# The search session on a real GtkSourceBuffer with no window and no display (GtkSourceView 5 is
# linked for the buffer and the search context; no widget is created).
add_executable(vermilion_search_session_tests search_session_test.cpp
    search_session_replace_test.cpp
    search_session_run_test.cpp)
target_link_libraries(vermilion_search_session_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTKSOURCEVIEW5)
gtest_discover_tests(vermilion_search_session_tests)
# A search that gives up on a costly pattern: the session, the status line and Replace All, on a
# real buffer with no display.
add_executable(vermilion_search_gave_up_tests search_gave_up_test.cpp)
target_link_libraries(vermilion_search_gave_up_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTKSOURCEVIEW5)
gtest_discover_tests(vermilion_search_gave_up_tests)
# The GLib debounce timer on a real main loop, no window and no display.
add_executable(vermilion_glib_timer_tests glib_timer_test.cpp)
target_link_libraries(vermilion_glib_timer_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_warnings
    PkgConfig::GLIB2)
gtest_discover_tests(vermilion_glib_timer_tests)

# inspect_file on a real GIO thread pool and main loop, no window and no display (GTK4 is linked
# for the GIO headers only; no widget is created).
add_executable(vermilion_file_inspector_tests file_inspector_test.cpp)
target_link_libraries(vermilion_file_inspector_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_file_inspector_tests)

# BackgroundScope on a real GIO thread pool and main loop, no window and no display (GTK4 is
# linked for the GIO headers only; no widget is created).
add_executable(vermilion_background_task_tests background_task_test.cpp)
target_link_libraries(vermilion_background_task_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_warnings
    PkgConfig::GTK4)
target_include_directories(vermilion_background_task_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
gtest_discover_tests(vermilion_background_task_tests)

# ManualLibrary: the manual made from text and from the program's resources, and the library that
# is prepared on a worker thread; no window and no display (GTK4 is linked for the GIO headers
# only; no widget is created).
add_executable(vermilion_manual_library_tests manual_library_test.cpp)
target_link_libraries(vermilion_manual_library_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_resources
    vermilion_warnings
    PkgConfig::GTK4)
target_include_directories(vermilion_manual_library_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(vermilion_manual_library_tests PRIVATE
    VERMILION_MANUAL_DIR="${CMAKE_SOURCE_DIR}/docs/manual")
gtest_discover_tests(vermilion_manual_library_tests)

# FileWatcher on a real GIO file monitor and main loop, no window and no display (GTK4 is linked
# for the GIO headers only; no widget is created). The timer is the real GlibTimer in most tests
# and a recording fake in two.
add_executable(vermilion_file_watcher_tests file_watcher_test.cpp)
target_link_libraries(vermilion_file_watcher_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_file_watcher_tests)

# ExternalChangeController on real files, a real GIO thread pool and file monitor and a real main
# loop, with a recording fake host: no window and no display (GTK4 is linked for the GIO headers
# only; no widget is created).
add_executable(vermilion_external_change_controller_tests external_change_controller_test.cpp
    external_change_look_test.cpp
    external_change_reload_test.cpp external_change_large_test.cpp)
target_link_libraries(vermilion_external_change_controller_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_external_change_controller_tests)

# The change banner on a real display (the tests skip without one): its label and buttons in
# order, the third button shown only with a label, and the clicks.
add_executable(vermilion_change_banner_tests change_banner_test.cpp)
target_link_libraries(vermilion_change_banner_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_change_banner_tests)

# The search controller on real buffers with no window and no display (the libraries of the
# search session; no widget is created). The timer is a fake in the tests.
add_executable(vermilion_search_controller_tests search_controller_test.cpp)
target_link_libraries(vermilion_search_controller_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTKSOURCEVIEW5)
gtest_discover_tests(vermilion_search_controller_tests)

# The replace controller on real buffers with no window and no display (the libraries of the
# search session; no widget is created). The timer never fires: the tests apply the text.
add_executable(vermilion_replace_controller_tests replace_controller_test.cpp
    replace_job_test.cpp)
target_link_libraries(vermilion_replace_controller_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTKSOURCEVIEW5)
gtest_discover_tests(vermilion_replace_controller_tests)

# Go to Line on real buffers with no window and no display (the libraries of the search session;
# no widget is created).
add_executable(vermilion_line_jump_tests line_jump_test.cpp)
target_link_libraries(vermilion_line_jump_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTKSOURCEVIEW5)
gtest_discover_tests(vermilion_line_jump_tests)

# The editor's style scheme, found in the program's resources through GtkSourceView's scheme
# manager (no window and no display).
add_executable(vermilion_editor_scheme_tests editor_scheme_test.cpp)
target_link_libraries(vermilion_editor_scheme_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_resources
    vermilion_warnings
    PkgConfig::GTKSOURCEVIEW5)
gtest_discover_tests(vermilion_editor_scheme_tests)

# The dark editor scheme and the dark palette sheet (a separate program because the scheme code
# keeps its folder in a static; each program sets its own XDG_CACHE_HOME).
add_executable(vermilion_editor_scheme_dark_tests editor_scheme_dark_test.cpp)
target_link_libraries(vermilion_editor_scheme_dark_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_resources
    vermilion_warnings
    PkgConfig::GTKSOURCEVIEW5)
gtest_discover_tests(vermilion_editor_scheme_dark_tests)

# The language of a text guessed from its file's name, for the editor and the diff panes (no window
# and no display).
add_executable(vermilion_source_language_tests source_language_test.cpp)
target_include_directories(vermilion_source_language_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(vermilion_source_language_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_warnings
    PkgConfig::GTKSOURCEVIEW5)
gtest_discover_tests(vermilion_source_language_tests)

# Style on a real display (the tests skip without one): the palettes, the prefer-dark flag, the
# parsing of the stylesheets.
add_executable(vermilion_style_tests style_test.cpp)
target_link_libraries(vermilion_style_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_resources
    vermilion_warnings)
gtest_discover_tests(vermilion_style_tests)

# The appearance controller with a recording host and a hand-driven timer: no GTK at all.
add_executable(vermilion_appearance_tests appearance_controller_test.cpp)
target_link_libraries(vermilion_appearance_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_warnings
    PkgConfig::GLIB2)
gtest_discover_tests(vermilion_appearance_tests)

# font_css: Pango's font parser, no display and no main loop.
add_executable(vermilion_font_css_tests font_css_test.cpp)
target_include_directories(vermilion_font_css_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(vermilion_font_css_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_font_css_tests)

# FontStyle on a real display (the tests skip without one): the rule reaches a widget.
add_executable(vermilion_font_style_tests font_style_test.cpp)
target_link_libraries(vermilion_font_style_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_warnings)
gtest_discover_tests(vermilion_font_style_tests)

# The look and the change banner of the editor pages on a real display (the tests skip without
# one): EditorPage and DocumentTabs with the sources they need.
add_executable(vermilion_page_look_tests editor_page_look_test.cpp editor_page_edit_test.cpp editor_page_banner_test.cpp
    document_tabs_order_test.cpp document_tabs_opened_test.cpp document_tabs_reopen_test.cpp
    document_tabs_save_test.cpp document_tabs_read_back_test.cpp format_commands_test.cpp document_tabs_spelling_test.cpp
    editor_page_history_test.cpp status_bar_test.cpp)
target_link_libraries(vermilion_page_look_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_resources
    vermilion_warnings
    PkgConfig::GTKSOURCEVIEW5)
gtest_discover_tests(vermilion_page_look_tests)

# The host of the appearance controller on real parts (style, font, tabs; the tests skip without a
# display).
add_executable(vermilion_appearance_host_tests appearance_host_test.cpp)
target_link_libraries(vermilion_appearance_host_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_resources
    vermilion_warnings
    PkgConfig::GTKSOURCEVIEW5)
gtest_discover_tests(vermilion_appearance_host_tests)

# SystemTheme: the portal's value and the theme name on a real display (the tests skip without one).
add_executable(vermilion_system_theme_tests system_theme_test.cpp)
target_link_libraries(vermilion_system_theme_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_system_theme_tests)

# The Settings window shell on a real display (the tests skip without one): a fake page stands for
# the real ones.
add_executable(vermilion_settings_window_tests settings_window_test.cpp settings_window_size_test.cpp
    settings_window_columns_test.cpp settings_page_layout_test.cpp)
target_link_libraries(vermilion_settings_window_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_settings_window_tests)

# The Appearance tab on a real display (the tests skip without one).
add_executable(vermilion_settings_page_appearance_tests settings_page_appearance_test.cpp settings_page_appearance_start_test.cpp
    settings_page_appearance_layout_test.cpp)
target_link_libraries(vermilion_settings_page_appearance_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_settings_page_appearance_tests)

# The Editor and Files tabs on a real display (the tests skip without one).
add_executable(vermilion_settings_page_editor_tests settings_page_editor_test.cpp settings_page_editing_test.cpp
    settings_page_spelling_test.cpp)
target_link_libraries(vermilion_settings_page_editor_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_settings_page_editor_tests)

add_executable(vermilion_settings_page_files_tests settings_page_files_test.cpp settings_page_files_start_test.cpp
    settings_page_files_layout_test.cpp settings_page_files_large_test.cpp)
target_link_libraries(vermilion_settings_page_files_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_settings_page_files_tests)

# The Settings window with its three tabs and the program's stylesheet on a real display (the tests
# skip without one): the heights of its controls (M2.8).
add_executable(vermilion_settings_look_tests settings_look_test.cpp)
target_link_libraries(vermilion_settings_look_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_resources
    vermilion_warnings)
gtest_discover_tests(vermilion_settings_look_tests)

# The main window's start size on a real display (the tests skip without one).
add_executable(vermilion_start_size_tests start_size_test.cpp)
target_link_libraries(vermilion_start_size_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_start_size_tests)

# The start-up lines of the program (StartReport) on a real display (the tests skip without
# one).
# The name the windows show and their titles (ui/window_title.h); no display (M3.0).
add_executable(vermilion_window_title_tests window_title_test.cpp)
target_link_libraries(vermilion_window_title_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_window_title_tests)

add_executable(vermilion_start_report_tests start_report_test.cpp)
target_link_libraries(vermilion_start_report_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_start_report_tests)

# FileOpener's check time on a real main loop and real files; no window and no display (GTK4
# is linked for the GIO headers only; no widget is created).
add_executable(vermilion_file_opener_tests file_opener_test.cpp file_opener_large_test.cpp)
target_link_libraries(vermilion_file_opener_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_file_opener_tests)

# The hand-over of a file inside an encrypted project and GTK's recent entry taken out, on a real
# display and the session bus (the tests skip without them), with a stand-in vermilion-ide: a
# GApplication with the IDE's ID, so GLib exports what it exports for the IDE.
add_executable(vermilion_stand_in_ide stand_in_ide.cpp)
target_include_directories(vermilion_stand_in_ide PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(vermilion_stand_in_ide PRIVATE vermilion_warnings PkgConfig::GIO2)
add_executable(vermilion_hand_over_tests encrypted_hand_over_test.cpp)
target_link_libraries(vermilion_hand_over_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTK4)
target_compile_definitions(vermilion_hand_over_tests PRIVATE
    VERMILION_STAND_IN_IDE="$<TARGET_FILE:vermilion_stand_in_ide>")
add_dependencies(vermilion_hand_over_tests vermilion_stand_in_ide)
gtest_discover_tests(vermilion_hand_over_tests)

# FileProbe on a real GIO thread pool and main loop, no window and no display (GTK4 is linked for
# the GIO headers only; no widget is created).
add_executable(vermilion_file_probe_tests file_probe_test.cpp)
target_link_libraries(vermilion_file_probe_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_file_probe_tests)

# LookLimit on a real main loop, no window and no display (GTK4 is linked for the GLib headers
# only; no widget is created).
add_executable(vermilion_look_limit_tests look_limit_test.cpp)
target_link_libraries(vermilion_look_limit_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_look_limit_tests)

# Typewriter mode on a text view of its own (the tests skip without a display).
add_executable(vermilion_typewriter_tests typewriter_scroll_test.cpp)
target_link_libraries(vermilion_typewriter_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_noexc
    vermilion_warnings)
gtest_discover_tests(vermilion_typewriter_tests)

# Printing: the copy of the text, the pages, what is remembered, the job with GTK's dialog, the
# preview window and the controller, on a real display (the tests skip without one). A printer is
# not needed: they print to files.
add_executable(vermilion_print_tests print_text_test.cpp print_layout_test.cpp print_setup_test.cpp
    print_job_test.cpp print_preview_window_test.cpp print_controller_test.cpp)
target_link_libraries(vermilion_print_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_resources
    vermilion_warnings
    PkgConfig::GTKSOURCEVIEW5)
gtest_discover_tests(vermilion_print_tests)

# SaveController's look before a close or a quit, with its time limit, on a real display (the tests
# skip without one): a look that never answers must not keep a tab open or the program running. The
# reading back of a saved file (LB-49): one that holds something else keeps its tab.
add_executable(vermilion_save_look_tests save_controller_look_test.cpp
    save_controller_read_back_test.cpp save_controller_failure_test.cpp
    external_change_merge_test.cpp
    merge_choice_test.cpp merge_choice_random_test.cpp
    external_change_merge_undo_test.cpp editor_page_undo_test.cpp)
target_link_libraries(vermilion_save_look_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_resources
    vermilion_warnings
    PkgConfig::GTKSOURCEVIEW5)
gtest_discover_tests(vermilion_save_look_tests)

# DocumentLoader on bytes already read, on a real display (the tests skip without one): the text is
# the bytes, and the file itself is never opened.
add_executable(vermilion_document_loader_tests document_loader_test.cpp)
target_link_libraries(vermilion_document_loader_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTKSOURCEVIEW5)
gtest_discover_tests(vermilion_document_loader_tests)

# The lines of a file's open (OpenReport) on a real display (the tests skip without one).
add_executable(vermilion_open_report_tests open_report_test.cpp)
target_link_libraries(vermilion_open_report_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_open_report_tests)

# The shortcut table of the main window (no display needed).
add_executable(vermilion_window_shortcuts_tests window_shortcuts_test.cpp)
target_link_libraries(vermilion_window_shortcuts_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_window_shortcuts_tests)

# File > Open Recent's entries in the menu's section (GIO only, no display needed).
add_executable(vermilion_recent_menu_tests recent_menu_test.cpp)
target_link_libraries(vermilion_recent_menu_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_recent_menu_tests)

# The spell checker over Enchant 2 with a real dictionary (hunspell-en-us; a missing one fails the
# tests, as cryptsetup-bin does for the project tests): no window and no display.
add_executable(vermilion_spell_checker_tests spell_checker_test.cpp)
target_link_libraries(vermilion_spell_checker_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_warnings
    PkgConfig::GLIB2)
gtest_discover_tests(vermilion_spell_checker_tests)

# The spelling adapter and the editor text view's dotted line on a real buffer and view, with the
# real dictionary (the tests skip without a display), and a 20 MB document's stalls.
add_executable(vermilion_spell_display_tests spell_adapter_test.cpp spell_view_test.cpp
    spell_pass_test.cpp spell_menu_test.cpp spell_large_test.cpp)
target_link_libraries(vermilion_spell_display_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTKSOURCEVIEW5)
gtest_discover_tests(vermilion_spell_display_tests)

add_executable(vermilion_ui_tests ui_resources_test.cpp manual_resources_test.cpp)
target_link_libraries(vermilion_ui_tests PRIVATE
    GTest::gtest_main
    vermilion_resources
    vermilion_warnings)
target_compile_definitions(vermilion_ui_tests PRIVATE
    VERMILION_MANUAL_DIR="${CMAKE_SOURCE_DIR}/docs/manual")
gtest_discover_tests(vermilion_ui_tests)
# The translations (2026-12-24). gettext translates nothing in the locales C and C.UTF-8, the only
# ones a build is sure to have, so a German one is made here, for the tests alone; without
# localedef or its sources (the package locales) the tests skip.
find_program(LOCALEDEF localedef)
set(test_locales ${CMAKE_CURRENT_BINARY_DIR}/locales)
if(LOCALEDEF AND EXISTS /usr/share/i18n/locales/de_DE)
    add_custom_command(
        OUTPUT ${test_locales}/de_DE.UTF-8/LC_CTYPE
        COMMAND ${CMAKE_COMMAND} -E make_directory ${test_locales}
        COMMAND ${LOCALEDEF} --no-archive -i de_DE -f UTF-8 ${test_locales}/de_DE.UTF-8
        COMMENT "A German locale for the tests"
        VERBATIM)
    add_custom_target(vermilion_test_locale ALL
        DEPENDS ${test_locales}/de_DE.UTF-8/LC_CTYPE)
endif()
add_executable(vermilion_translations_tests translations_test.cpp start_language_test.cpp
    settings_language_test.cpp)
target_link_libraries(vermilion_translations_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_resources
    vermilion_warnings)
target_compile_definitions(vermilion_translations_tests PRIVATE
    VERMILION_TEST_LOCALES="${test_locales}"
    VERMILION_TEST_TRANSLATIONS="${CMAKE_BINARY_DIR}/po")
gtest_discover_tests(vermilion_translations_tests)

add_test(NAME SourceCheck.Repo COMMAND ${CMAKE_SOURCE_DIR}/tools/check_sources.sh)
# The rules of SourceCheck.Repo (headers, purpose comments, sizes) on made-up files (M2.11).
add_test(NAME SourceCheck.Rules
    COMMAND ${CMAKE_SOURCE_DIR}/tools/check_sources_test.sh
    ${CMAKE_SOURCE_DIR}/tools/check_sources.sh)
# Every action of the workflows is pinned to a full commit hash with its version in a comment
# (LB-15). grep finds none that is not and ends with 1, which is the pass here.
add_test(NAME Workflows.PinnedActions
    COMMAND grep -rnP "uses:(?! *[^ @]+@[0-9a-f]{40} # v[0-9])" ${CMAKE_SOURCE_DIR}/.github/workflows)
set_tests_properties(Workflows.PinnedActions PROPERTIES WILL_FAIL TRUE)
# No test registers the program's resource itself: test_resource.h does it once per program (LB-24).
# grep finds nothing and ends with 1, which is the pass here.
add_test(NAME TestResource.RegisteredInOnePlace
    COMMAND grep -rnw --include=*.cpp vermilion_register_resource ${CMAKE_CURRENT_SOURCE_DIR})
set_tests_properties(TestResource.RegisteredInOnePlace PROPERTIES WILL_FAIL TRUE)
# Every text can be translated, and the languages offered are those there are (2026-12-24).
add_test(NAME Translations.Check COMMAND ${CMAKE_SOURCE_DIR}/tools/check_translations.sh)
set_tests_properties(Translations.Check PROPERTIES SKIP_RETURN_CODE 77)
add_test(NAME Format.Check COMMAND ${CMAKE_SOURCE_DIR}/tools/check_format.sh)
set_tests_properties(Format.Check PROPERTIES SKIP_RETURN_CODE 77)
# The light editor links no VTE, libsoup, libsecret or expat and no agent, ctxmon, project or guard
# code (M2.9; expat and the project library since M3.1, the guard's library since M3.2c); Enchant 2
# it may (spell checking, LB-34).
add_test(NAME LinkCheck.Vermilion
    COMMAND ${CMAKE_SOURCE_DIR}/tools/check_links.sh $<TARGET_FILE:vermilion>
    $<TARGET_FILE:vermilion_agent> $<TARGET_FILE:vermilion_ctxmon_core>
    $<TARGET_FILE:vermilion_project> $<TARGET_FILE:vermilion_guard>)
set_tests_properties(LinkCheck.Vermilion PROPERTIES SKIP_RETURN_CODE 77)
# The guard needs no GTK, GDK, Pango, GtkSourceView or VTE (M3.2c).
add_test(NAME LinkCheck.Guard
    COMMAND ${CMAKE_SOURCE_DIR}/tools/check_links.sh --no-gui $<TARGET_FILE:vermilion-guard>)
set_tests_properties(LinkCheck.Guard PROPERTIES SKIP_RETURN_CODE 77)
# The guard's usage names its two options, never the X11 helper's hidden one (fix C3).
add_test(NAME Guard.HelpHidesTheHelper COMMAND $<TARGET_FILE:vermilion-guard> --help)
set_tests_properties(Guard.HelpHidesTheHelper PROPERTIES PASS_REGULAR_EXPRESSION
    "Usage:.*--version" FAIL_REGULAR_EXPRESSION "helper|x11-input")
# The script itself, on small programs built with and without link-time optimisation (LB-29).
add_test(NAME LinkCheck.Rules
    COMMAND ${CMAKE_SOURCE_DIR}/tools/check_links_test.sh ${CMAKE_SOURCE_DIR}/tools/check_links.sh
    ${CMAKE_CXX_COMPILER})
set_tests_properties(LinkCheck.Rules PROPERTIES SKIP_RETURN_CODE 77)
# The script that leaves out what cannot have changed, on a small project of its own (LB-21).
add_test(NAME RunTests.Rules
    COMMAND ${CMAKE_SOURCE_DIR}/tools/run_tests_test.sh ${CMAKE_SOURCE_DIR}/tools/run_tests.sh
    ${CMAKE_CXX_COMPILER})
set_tests_properties(RunTests.Rules PROPERTIES SKIP_RETURN_CODE 77)
# The light editor installs exactly its files, and its desktop entry is valid (M2.9).
add_test(NAME InstallCheck.Vermilion
    COMMAND ${CMAKE_SOURCE_DIR}/tools/check_install.sh ${CMAKE_COMMAND} ${CMAKE_BINARY_DIR})
add_test(NAME DesktopEntry.Valid
    COMMAND ${CMAKE_SOURCE_DIR}/tools/check_desktop_entry.sh
    ${CMAKE_SOURCE_DIR}/src/apps/vermilion/io.github.adamjeremy_sk.Vermilion.desktop)
set_tests_properties(DesktopEntry.Valid PROPERTIES SKIP_RETURN_CODE 77)
# The AppStream file is valid, and its newest release and screenshots match the version (M2.9b).
add_test(NAME AppStream.Valid
    COMMAND ${CMAKE_SOURCE_DIR}/tools/check_appstream.sh
    ${CMAKE_SOURCE_DIR}/src/apps/vermilion/io.github.adamjeremy_sk.Vermilion.metainfo.xml
    ${VERMILION_VERSION})
set_tests_properties(AppStream.Valid PROPERTIES SKIP_RETURN_CODE 77)
# The newest entry of debian/changelog is for this version (M2.9b).
add_test(NAME Version.Changelog
    COMMAND ${CMAKE_SOURCE_DIR}/tools/check_changelog.sh ${CMAKE_SOURCE_DIR}/debian/changelog
    ${VERMILION_VERSION})
set_tests_properties(Version.Changelog PROPERTIES SKIP_RETURN_CODE 77)
# docs/CHANGELOG.md has a section for every version of debian/changelog and the AppStream file (M2.9b).
add_test(NAME Changelog.Sections
    COMMAND ${CMAKE_SOURCE_DIR}/tools/check_changelog_md.sh ${CMAKE_SOURCE_DIR}/docs/CHANGELOG.md
    ${CMAKE_SOURCE_DIR}/debian/changelog
    ${CMAKE_SOURCE_DIR}/src/apps/vermilion/io.github.adamjeremy_sk.Vermilion.metainfo.xml
    ${VERMILION_VERSION})
# The PPA upload, dry: the three source packages of the work tree, unsigned, one tarball (M2.9b).
# The package's scripts on the PPA's source and pin, in a temporary folder (LB-10).
add_test(NAME PpaFiles.Scripts
    COMMAND ${CMAKE_SOURCE_DIR}/tools/check_ppa_files.sh ${CMAKE_SOURCE_DIR})
set_tests_properties(PpaFiles.Scripts PROPERTIES SKIP_RETURN_CODE 77)
add_test(NAME PpaUpload.DryRun COMMAND ${CMAKE_SOURCE_DIR}/tools/ppa_upload.sh --dry-run)
set_tests_properties(PpaUpload.DryRun PROPERTIES SKIP_RETURN_CODE 77)
# The release's version set in copies of the version files, then the whole release script against
# a throw-away repository with stand-ins for GitHub and the PPA (M3.0).
add_test(NAME ReleaseVersion.Edit
    COMMAND ${CMAKE_SOURCE_DIR}/tools/release_version_test.sh ${CMAKE_SOURCE_DIR})
set_tests_properties(ReleaseVersion.Edit PROPERTIES SKIP_RETURN_CODE 77)
add_test(NAME Release.Flow COMMAND ${CMAKE_SOURCE_DIR}/tools/release_test.sh ${CMAKE_SOURCE_DIR})
set_tests_properties(Release.Flow PROPERTIES SKIP_RETURN_CODE 77)
# The light editor answers --version, --help and -h without a display (M2.9b).
add_test(NAME EarlyOptions.Vermilion
    COMMAND ${CMAKE_SOURCE_DIR}/tools/check_early_options.sh $<TARGET_FILE:vermilion>
    "Vermilion Editor ${VERMILION_VERSION}")
# The IDE answers them too, with its own name, and refuses the default-program options, which its
# --help does not name (M3.0).
add_test(NAME EarlyOptions.VermilionIde
    COMMAND ${CMAKE_SOURCE_DIR}/tools/check_early_options.sh $<TARGET_FILE:vermilion-ide>
    "Vermilion IDE ${VERMILION_VERSION}")
add_test(NAME RefusedOptions.VermilionIde
    COMMAND ${CMAKE_SOURCE_DIR}/tools/check_refused_options.sh $<TARGET_FILE:vermilion-ide>)
# Each program carries its icon in seven sizes under its own application ID (M3.0).
add_test(NAME Icons.Vermilion
    COMMAND ${CMAKE_SOURCE_DIR}/tools/check_icons.sh $<TARGET_FILE:vermilion>
    io.github.adamjeremy_sk.Vermilion)
add_test(NAME Icons.VermilionIde
    COMMAND ${CMAKE_SOURCE_DIR}/tools/check_icons.sh $<TARGET_FILE:vermilion-ide>
    io.github.adamjeremy_sk.VermilionIde)
set_tests_properties(Icons.Vermilion Icons.VermilionIde PROPERTIES SKIP_RETURN_CODE 77)
# --make-default and --revert-default in a throw-away home with fake programs (M2.9b).
add_test(NAME MakeDefault.Vermilion
    COMMAND ${CMAKE_SOURCE_DIR}/tools/check_make_default.sh $<TARGET_FILE:vermilion>
    ${CMAKE_SOURCE_DIR}/src/apps/vermilion/io.github.adamjeremy_sk.Vermilion.desktop)
# The .tar.gz and its install.sh in a throw-away home: install, make default, uninstall (M2.9b).
add_test(NAME InstallScript.Home
    COMMAND ${CMAKE_SOURCE_DIR}/tools/check_install_script.sh ${CMAKE_COMMAND} ${CMAKE_BINARY_DIR}
    ${VERMILION_VERSION})
# Both install the component from this build folder, so they never run at the same time.
set_tests_properties(InstallCheck.Vermilion InstallScript.Home PROPERTIES
    RESOURCE_LOCK vermilion_install)
# The sign-off check on throw-away commits; it skips without git, as in a package build (M2.11).
add_test(NAME SignOff.Check
    COMMAND ${CMAKE_SOURCE_DIR}/tools/check_signoff_test.sh
    ${CMAKE_SOURCE_DIR}/tools/check_signoff.sh)
set_tests_properties(SignOff.Check PROPERTIES SKIP_RETURN_CODE 77)

# The Help page view on a real display (the tests skip without one).
add_executable(vermilion_help_page_view_tests help_page_view_test.cpp
    help_page_view_link_test.cpp help_page_view_zoom_test.cpp help_page_view_margin_test.cpp
    help_page_view_colour_test.cpp help_page_view_layout_test.cpp help_page_view_search_test.cpp)
target_link_libraries(vermilion_help_page_view_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_help_page_view_tests)

# The Contents tree of the Help window on a real display (the tests skip without one).
add_executable(vermilion_help_contents_tests help_contents_test.cpp)
target_link_libraries(vermilion_help_contents_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_help_contents_tests)

# The Search tab of the Help window (the message needs no display; the rest skips without one).
add_executable(vermilion_help_search_tests help_search_test.cpp)
target_link_libraries(vermilion_help_search_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_help_search_tests)

# The Help window on a real display (the tests skip without one).
add_executable(vermilion_help_window_tests help_window_test.cpp help_window_bar_test.cpp)
target_link_libraries(vermilion_help_window_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_resources
    vermilion_warnings
    PkgConfig::GTK4)
target_compile_definitions(vermilion_help_window_tests PRIVATE
    VERMILION_MANUAL_DIR="${CMAKE_SOURCE_DIR}/docs/manual")
gtest_discover_tests(vermilion_help_window_tests)

# The diff text view on a real display (the tests skip without one): the row colours it paints,
# read back from the pixels of the rendered view.
add_executable(vermilion_diff_text_view_tests diff_text_view_test.cpp)
target_link_libraries(vermilion_diff_text_view_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_warnings
    PkgConfig::GTKSOURCEVIEW5)
gtest_discover_tests(vermilion_diff_text_view_tests)

# The colours of the diff rows from the style schemes (no display needed).
add_executable(vermilion_diff_colours_tests diff_colours_test.cpp)
target_link_libraries(vermilion_diff_colours_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_resources
    vermilion_warnings
    PkgConfig::GTKSOURCEVIEW5)
gtest_discover_tests(vermilion_diff_colours_tests)

# The diff pane on a real display (the tests skip without one): its view, its buffers, the fill
# of its text in slices, its look, the colours of its rows and the band of the current change,
# read back from the pixels, its scroll to a row, its folds and its syntax colouring.
add_executable(vermilion_diff_pane_tests diff_pane_test.cpp diff_pane_look_test.cpp
    diff_pane_band_test.cpp diff_pane_scroll_test.cpp diff_pane_fold_test.cpp
    diff_pane_syntax_test.cpp)
target_link_libraries(vermilion_diff_pane_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_resources
    vermilion_warnings
    PkgConfig::GTKSOURCEVIEW5)
gtest_discover_tests(vermilion_diff_pane_tests)

# The diff view on a real display (the tests skip without one): the two panes under their titles,
# a report in them and the status line, messages, the look, the sizes of the text areas, moving
# through the changes, the panes scrolling together, and the folds opened in both panes.
add_executable(vermilion_diff_view_tests diff_view_test.cpp diff_view_changes_test.cpp
    diff_view_scroll_test.cpp diff_view_fold_test.cpp)
target_link_libraries(vermilion_diff_view_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_resources
    vermilion_warnings
    PkgConfig::GTKSOURCEVIEW5)
gtest_discover_tests(vermilion_diff_view_tests)

# The diff window on a real display (the tests skip without one): its kind, its bar, Previous and
# Next Change with their keys, Refresh and F5, the fold button and F4, Find and Ctrl+F, Escape and
# closing, and its opening size.
add_executable(vermilion_diff_window_tests diff_window_test.cpp)
target_link_libraries(vermilion_diff_window_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_resources
    vermilion_warnings
    PkgConfig::GTKSOURCEVIEW5)
gtest_discover_tests(vermilion_diff_window_tests)

# Find in the diff window on a real display (the tests skip without one): the pane it searches,
# the search following the focus and the panes' new texts, the folds it shows, the search started
# again when the folds change, and its window; and the selection rule of the Find window, which
# needs no display.
add_executable(vermilion_diff_find_tests diff_find_test.cpp)
target_link_libraries(vermilion_diff_find_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_resources
    vermilion_warnings
    PkgConfig::GTKSOURCEVIEW5)
gtest_discover_tests(vermilion_diff_find_tests)

# The diff launcher on a real display (the tests skip without one): the one diff window and the
# comparisons shown in it, run on a worker thread.
add_executable(vermilion_diff_launcher_tests diff_launcher_test.cpp
    diff_choice_window_test.cpp)
target_link_libraries(vermilion_diff_launcher_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_resources
    vermilion_warnings
    PkgConfig::GTKSOURCEVIEW5)
gtest_discover_tests(vermilion_diff_launcher_tests)

# The diff window's own look on a real display (the tests skip without one): the settings and the
# desktop's answer, given to the style, the font style and the launcher.
add_executable(vermilion_diff_appearance_tests diff_appearance_test.cpp)
target_link_libraries(vermilion_diff_appearance_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_gtkx
    vermilion_resources
    vermilion_warnings
    PkgConfig::GTKSOURCEVIEW5)
gtest_discover_tests(vermilion_diff_appearance_tests)

# The linked scrolling of two text views on a real display (the tests skip without one): by row up
# and down, by value sideways, the changes that are not moves, new bounds and forgetting.
add_executable(vermilion_diff_scroll_tests diff_scroll_test.cpp)
target_link_libraries(vermilion_diff_scroll_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_diff_scroll_tests)

# The fold tags of a diff pane's buffer on a real display (the tests skip without one): made,
# applied in batches, opened and closed, all shown and folded again, over syntax tags; and the
# fold of a marker row.
add_executable(vermilion_diff_folds_tests diff_folds_test.cpp)
target_link_libraries(vermilion_diff_folds_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_diff_folds_tests)

# The looks at a launch's arguments on worker threads (no display needed).
add_executable(vermilion_argument_looks_tests argument_looks_test.cpp)
target_link_libraries(vermilion_argument_looks_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_core
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_argument_looks_tests)

# The passage of a text that Compare with Clipboard keeps (no display needed).
add_executable(vermilion_text_passage_tests text_passage_test.cpp)
target_link_libraries(vermilion_text_passage_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_gtkx
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_text_passage_tests)

# The keyboard goes back to the text after a menu, on a real display (the tests skip without one).
add_executable(vermilion_menu_focus_tests menu_focus_test.cpp)
target_link_libraries(vermilion_menu_focus_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_menu_focus_tests)

# Files dropped on the window, on a real display (the tests skip without one).
add_executable(vermilion_file_drop_tests file_drop_test.cpp)
target_link_libraries(vermilion_file_drop_tests PRIVATE
    GTest::gtest_main
    vermilion_editor
    vermilion_warnings
    PkgConfig::GTK4)
gtest_discover_tests(vermilion_file_drop_tests)

add_subdirectory(ctxmon)
add_subdirectory(project)
add_subdirectory(guard)
