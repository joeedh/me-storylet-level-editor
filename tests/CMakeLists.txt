melevel_test(test_ue3_result SOURCES ue3/test_result.cc DEPS ue3)
melevel_test(test_ue3_reader SOURCES ue3/test_reader.cc DEPS ue3)
melevel_test(test_ue3_writer SOURCES ue3/test_writer.cc DEPS ue3)
melevel_test(test_ue3_property_writer SOURCES ue3/test_property_writer.cc DEPS ue3)
melevel_test(test_ue3_tlk SOURCES ue3/test_tlk.cc DEPS ue3)
melevel_test(test_ue3_level SOURCES ue3/test_level.cc DEPS ue3)
melevel_test(test_ue3_wwise SOURCES ue3/test_wwise.cc DEPS ue3)
melevel_test(test_level_editor SOURCES level/test_editor.cc DEPS level)
melevel_test(test_app_conversation_spec SOURCES app/test_conversation_spec.cc DEPS app)
melevel_test(test_app_conversation_graph SOURCES app/test_conversation_graph.cc DEPS app)
melevel_test(test_app_conversation_probe SOURCES app/test_conversation_probe.cc DEPS app)
melevel_test(test_app_voice_camera SOURCES app/test_voice_camera.cc DEPS app)

# The CLI. With a PASS_REGULAR_EXPRESSION CTest ignores the exit code, so the failing
# exit of an unknown command is its own test.
add_test(NAME cli_version COMMAND melevel version)
set_tests_properties(cli_version PROPERTIES
  PASS_REGULAR_EXPRESSION "^\\{\"tool\":\"melevel\",\"version\":\"[0-9.]+\",\"coredcc\":\"[0-9a-f]+\"\\}")
add_test(NAME cli_unknown_command COMMAND melevel nope)
set_tests_properties(cli_unknown_command PROPERTIES
  PASS_REGULAR_EXPRESSION "^\\{\"error\":\\{\"message\":\"unknown command 'nope'")
add_test(NAME cli_unknown_command_exit COMMAND melevel nope)
set_tests_properties(cli_unknown_command_exit PROPERTIES WILL_FAIL TRUE)

# The reader against me-gamedata-export's dumps of real packages (tests/le3_packages.json).
# Needs the game and the dumps, which never leave this machine, so it is registered only
# when both are there.
set(MELEVEL_LE3_DIR "$ENV{MELEVEL_LE3_DIR}" CACHE PATH
  "The LE3 game folder (holding BioGame), for the tests that read game files")
set(MELEVEL_DUMPS "${PROJECT_SOURCE_DIR}/build/dumps" CACHE PATH
  "me-gamedata-export's dumps of the packages in tests/le3_packages.json")
find_package(Python3 COMPONENTS Interpreter)
if(MELEVEL_LE3_DIR AND EXISTS "${MELEVEL_LE3_DIR}/BioGame" AND EXISTS "${MELEVEL_DUMPS}"
   AND Python3_Interpreter_FOUND)
  add_test(NAME le3_reader_matches_lec
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/compare_dumps.py"
      --melevel $<TARGET_FILE:melevel> --game "${MELEVEL_LE3_DIR}" --dumps "${MELEVEL_DUMPS}"
      --scratch "${CMAKE_CURRENT_BINARY_DIR}/le3_dumps/$<CONFIG>")
  add_test(NAME le3_offsets_match_lec
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/compare_offsets.py"
      --melevel $<TARGET_FILE:melevel> --game "${MELEVEL_LE3_DIR}" --dumps "${MELEVEL_DUMPS}"
      --scratch "${CMAKE_CURRENT_BINARY_DIR}/le3_offsets/$<CONFIG>")
  add_test(NAME le3_resave_round_trip
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_resave.py"
      --melevel $<TARGET_FILE:melevel> --game "${MELEVEL_LE3_DIR}" --dumps "${MELEVEL_DUMPS}"
      --build "${PROJECT_SOURCE_DIR}/build"
      --scratch "${CMAKE_CURRENT_BINARY_DIR}/le3_resave/$<CONFIG>")
  add_test(NAME le3_properties_reserialise
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_properties.py"
      --melevel $<TARGET_FILE:melevel> --game "${MELEVEL_LE3_DIR}"
      --build "${PROJECT_SOURCE_DIR}/build")
  add_test(NAME le3_conversation_matches_builder
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_conversation.py"
      --melevel $<TARGET_FILE:melevel> --game "${MELEVEL_LE3_DIR}"
      --build "${PROJECT_SOURCE_DIR}/build"
      --scratch "${CMAKE_CURRENT_BINARY_DIR}/le3_conversation/$<CONFIG>")
  add_test(NAME le3_graphs_check
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_graphs.py"
      --melevel $<TARGET_FILE:melevel> --game "${MELEVEL_LE3_DIR}"
      --build "${PROJECT_SOURCE_DIR}/build"
      --scratch "${CMAKE_CURRENT_BINARY_DIR}/le3_graphs/$<CONFIG>")
  add_test(NAME le3_edits_replay
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_replay.py"
      --melevel $<TARGET_FILE:melevel> --game "${MELEVEL_LE3_DIR}"
      --build "${PROJECT_SOURCE_DIR}/build"
      --scratch "${CMAKE_CURRENT_BINARY_DIR}/le3_replay/$<CONFIG>")
  add_test(NAME le3_tlk_round_trip
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_tlk.py"
      --melevel $<TARGET_FILE:melevel> --game "${MELEVEL_LE3_DIR}"
      --build "${PROJECT_SOURCE_DIR}/build"
      --scratch "${CMAKE_CURRENT_BINARY_DIR}/le3_tlk/$<CONFIG>")
else()
  message(STATUS "melevel: no game-file tests (set MELEVEL_LE3_DIR, and have the dumps in "
                 "${MELEVEL_DUMPS})")
endif()
