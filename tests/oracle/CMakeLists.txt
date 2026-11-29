# The refactoring's whole-game checks (re/notes/oracle-replay.md): the replay recorder / checker (h3_replay, always
# built) and the frozen-build oracle (h3_oracle, with H3_ORACLE: the frozen original's engine built a second time with
# its namespaces renamed). Windows only (the App is the driver).

# The driver (fibers, clock, policy, checkpoints) and the replay file: no engine type.
add_library(h3oracle_driver STATIC driver.cpp common.cpp)
target_include_directories(h3oracle_driver PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_compile_definitions(h3oracle_driver PRIVATE ${H3_DATA_DEFS})
target_link_libraries(h3oracle_driver PUBLIC bcrypt)

# The adapter over the current engine.
add_library(h3oracle_current STATIC oracle_engine.cpp)
target_include_directories(h3oracle_current PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(h3oracle_current PRIVATE h3app)

add_executable(h3_replay replay_main.cpp)
target_link_libraries(h3_replay PRIVATE h3oracle_driver h3oracle_current)
target_compile_definitions(h3_replay PRIVATE ${H3_DATA_DEFS})
target_link_options(h3_replay PRIVATE /LARGEADDRESSAWARE)
# Every recorded replay of re/replays whose map is present (skipped without the game data).
add_test(NAME replays COMMAND h3_replay check ${CMAKE_SOURCE_DIR}/re/replays)
set_tests_properties(replays PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 3600)

# The frozen-build oracle. The frozen tree is exported by tools/scripts/oracle_sources.py at configure time (only when
# the pinned commit changes) into the build folder; its source lists come from its own src/CMakeLists.txt.
option(H3_ORACLE "Build h3_oracle: the frozen original's engine next to the current one" ON)
# The pinned commit of original-freeze the oracle compares against (a fix landed in the frozen branch moves it).
set(H3_FREEZE_REF "original-freeze-1" CACHE STRING "The frozen original's tag or commit (oracle)")
if(H3_ORACLE)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    set(H3_FROZEN_DIR "")
    if(Python3_Interpreter_FOUND)
        execute_process(
            COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tools/scripts/oracle_sources.py
                    --repo ${CMAKE_SOURCE_DIR} --ref ${H3_FREEZE_REF} --out ${CMAKE_BINARY_DIR}/oracle-src
            OUTPUT_VARIABLE H3_FROZEN_DIR ERROR_VARIABLE H3_FROZEN_ERROR RESULT_VARIABLE H3_FROZEN_RESULT
            OUTPUT_STRIP_TRAILING_WHITESPACE)
        if(NOT H3_FROZEN_RESULT EQUAL 0)
            message(WARNING "h3_oracle is not built: ${H3_FROZEN_ERROR}")
            set(H3_FROZEN_DIR "")
        endif()
    else()
        message(WARNING "h3_oracle is not built: no Python 3 to export the frozen sources")
    endif()
    if(H3_FROZEN_DIR)
        include(${H3_FROZEN_DIR}/sources.cmake)
        # Every declaration of the frozen tree moves to h3frz:: / appfrz:: (include paths are string literals: kept).
        set(H3_FROZEN_RENAME h3=h3frz app=appfrz)
        add_library(h3freeze_core STATIC ${H3_FROZEN_CORE_SOURCES})
        target_include_directories(h3freeze_core PUBLIC ${H3_FROZEN_SRC})
        target_compile_definitions(h3freeze_core PUBLIC ${H3_FROZEN_RENAME})
        target_link_libraries(h3freeze_core PUBLIC ws2_32)
        add_library(h3freeze_app STATIC ${H3_FROZEN_APP_SOURCES})
        target_link_libraries(h3freeze_app PUBLIC h3freeze_core winmm version)
        # The frozen tree is C++17 (the freeze predates phase 1's C++20) and is never edited: its warnings are its own.
        set_target_properties(h3freeze_core h3freeze_app PROPERTIES CXX_STANDARD 17)
        target_compile_options(h3freeze_core PRIVATE /W1)
        target_compile_options(h3freeze_app PRIVATE /W1)
        # The adapter over the frozen engine: the same source, compiled in the frozen tree.
        add_library(h3oracle_frozen STATIC oracle_engine.cpp)
        target_include_directories(h3oracle_frozen PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
        target_compile_definitions(h3oracle_frozen PRIVATE ORACLE_FROZEN)
        target_link_libraries(h3oracle_frozen PRIVATE h3freeze_app)
        set_target_properties(h3oracle_frozen PROPERTIES CXX_STANDARD 17)

        add_executable(h3_oracle oracle_main.cpp)
        target_link_libraries(h3_oracle PRIVATE h3oracle_driver h3oracle_current h3oracle_frozen)
        target_compile_definitions(h3_oracle PRIVATE ${H3_DATA_DEFS})
        target_link_options(h3_oracle PRIVATE /LARGEADDRESSAWARE)
        # No symbol outside h3frz:: / appfrz:: may be defined by both engines (a static library's COMDAT duplicate
        # is silently bound to one of them for both): dumpbin over both sides' libraries.
        add_test(NAME oracle_symbols
                 COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tools/scripts/oracle_symbols.py
                         $<TARGET_FILE:h3freeze_core> $<TARGET_FILE:h3freeze_app> $<TARGET_FILE:h3oracle_frozen>
                         --current $<TARGET_FILE:h3core> $<TARGET_FILE:h3app> $<TARGET_FILE:h3oracle_current>)
        # dumpbin sits next to the linker; ctest run outside vcvars has no PATH to it.
        get_filename_component(H3_LINKER_DIR "${CMAKE_LINKER}" DIRECTORY)
        set_tests_properties(oracle_symbols PROPERTIES ENVIRONMENT "H3_DUMPBIN=${H3_LINKER_DIR}/dumpbin.exe")
        # The injected behaviour change must be caught; the recorded replays on both engines.
        add_test(NAME oracle_self_test COMMAND h3_oracle --self-test --days 3)
        set_tests_properties(oracle_self_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1800)
        add_test(NAME oracle_replays COMMAND h3_oracle --no-maps --replays ${CMAKE_SOURCE_DIR}/re/replays)
        set_tests_properties(oracle_replays PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 3600)
        # New games on the sampled user maps (every 8th of Maps, recursively; H3_FULL=1: all), 8 days each.
        add_test(NAME oracle_maps COMMAND h3_oracle --days 8)
        set_tests_properties(oracle_maps PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 3600)
    endif()
endif()
