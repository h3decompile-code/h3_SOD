# The recording of a live game and its repeat on the original with the real mods (re/notes/paragon-replay.md). x86 only:
# the original's exe and the mods' DLLs are loaded into the process.

# The original running whole, hidden, with its own clock and input.
add_library(h3replay_original STATIC original_host.cpp memory_screen.cpp reserved_child.cpp ../difftest/hd_stand.cpp)
target_include_directories(h3replay_original PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(h3replay_original PUBLIC psapi)

function(h3_original_process target)
    # The exe is mapped at 0x400000 (no relocations): ours lies higher. Its exception handlers lie in private memory,
    # which Windows runs only in a process without DEP.
    target_link_options(${target} PRIVATE /BASE:0x20000000 /FIXED /DYNAMICBASE:NO /LARGEADDRESSAWARE:NO /NXCOMPAT:NO)
endfunction()

add_executable(h3_origplay original_main.cpp)
target_link_libraries(h3_origplay PRIVATE h3replay_original h3oracle_driver)
h3_original_process(h3_origplay)

# The two sides run alike and compared: the oracle's driver over the original and over ours.
add_executable(h3_turnpass turnpass_main.cpp original_engine.cpp state_diff.cpp trace_file.cpp
    ../difftest/save_stand.cpp ../difftest/e2e_stand.cpp ../difftest/ref_image.cpp)
target_link_libraries(h3_turnpass PRIVATE h3replay_original h3oracle_driver h3oracle_current h3app h3core)
target_compile_definitions(h3_turnpass PRIVATE ${H3_DATA_DEFS})
h3_original_process(h3_turnpass)
