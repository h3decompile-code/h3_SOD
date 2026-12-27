# Unit tests (portable) and the diff-test stand against Heroes3.exe (Windows x86 only).
set(H3_DATA_DEFS H3_ORIGINAL_DIR="${H3_ORIGINAL_DIR}"
    H3_GOG_EXE="${CMAKE_SOURCE_DIR}/Reference/GOG_Complete/Heroes3_GOG_Complete.exe")

add_executable(h3_unit
    unit/main.cpp
    unit/test_text.cpp
    unit/test_format_string.cpp
    unit/test_ui_faults.cpp
    unit/test_level_deadline.cpp
    unit/test_hd_folders.cpp
    unit/test_lobby_header_text.cpp
    unit/test_def.cpp
    unit/test_true32.cpp
    unit/test_inflate.cpp
    unit/test_deflate.cpp
    unit/test_lod.cpp
    unit/test_text_res.cpp
    unit/test_resources.cpp
    unit/test_gz_inflate_buf.cpp
    unit/test_transport.cpp
    unit/test_gpu_layout.cpp
    unit/test_menubar.cpp
    unit/test_player_record.cpp

    unit/test_content.cpp
    unit/test_model.cpp
    unit/test_model_play.cpp
    unit/test_control.cpp
    unit/test_play_look.cpp
    ../src/app/control/battle_look.cpp
    unit/test_hero_name.cpp
    unit/test_game_memory.cpp
    unit/test_overlaid_player.cpp
    unit/test_lang.cpp
    unit/test_sodsp_overflow.cpp
    unit/test_sodsp_combat.cpp
    unit/test_hd_a7.cpp
    unit/test_hd_sound.cpp
    unit/test_hd_rmg_prison.cpp
    unit/test_sodsp_blob.cpp
    unit/test_sodsp_adventure.cpp
    unit/test_sodsp_save.cpp
    unit/test_save_records.cpp
    unit/test_save_extension.cpp
    unit/test_replay_recording.cpp
    unit/test_replay_store.cpp
    ${CMAKE_SOURCE_DIR}/src/app/replay/entries.cpp
    ${CMAKE_SOURCE_DIR}/src/app/replay/holding.cpp
    ${CMAKE_SOURCE_DIR}/src/app/replay/index_file.cpp
    unit/test_mods.cpp
    unit/test_mods_window.cpp
    unit/test_builtin_options.cpp
    unit/test_net_rules.cpp
    unit/test_our_mod.cpp
    unit/test_option_chain.cpp
    unit/test_layout.cpp
    unit/test_overlay.cpp
    unit/test_hd_packs.cpp
    unit/test_hd_random_map.cpp
    unit/test_hd_adventure.cpp
    unit/test_hd_ui.cpp
    unit/test_hd_town.cpp
    unit/test_hd_combat.cpp
    unit/test_media.cpp
    unit/test_random.cpp
    unit/test_ai_values.cpp
    unit/test_x87_compares.cpp
    unit/test_ai_float_order.cpp
    unit/test_claim_town_oor.cpp
    unit/test_town_gate_frame.cpp
    ${CMAKE_SOURCE_DIR}/src/app/gpu_layout.cpp
    ${CMAKE_SOURCE_DIR}/src/app/hd_scale.cpp
    ${CMAKE_SOURCE_DIR}/src/app/graphics_model.cpp
    ${CMAKE_SOURCE_DIR}/src/app/system_cursor.cpp
    ${CMAKE_SOURCE_DIR}/src/app/media/smacker.cpp
    ${CMAKE_SOURCE_DIR}/src/app/media/bink.cpp
    ${CMAKE_SOURCE_DIR}/src/app/media/wav.cpp
)
target_link_libraries(h3_unit PRIVATE h3core)
if(WIN32)
    target_sources(h3_unit PRIVATE unit/test_hd_widgets.cpp unit/test_smooth_walk.cpp unit/test_hd_scale.cpp ${CMAKE_SOURCE_DIR}/src/app/hd_window.cpp ${CMAKE_SOURCE_DIR}/src/app/gpu_scale.cpp)
    target_link_libraries(h3_unit PRIVATE h3control h3replayfile msacm32)
endif()
target_include_directories(h3_unit PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(h3_unit PRIVATE ${H3_DATA_DEFS} H3_LANG_DIR="${CMAKE_SOURCE_DIR}/lang"
                           H3_MOD_EXAMPLES_DIR="${CMAKE_SOURCE_DIR}/docs/mod-settings/examples")
add_test(NAME unit COMMAND h3_unit)

# The call-graph completeness audit (re/notes/audit.md): fails when a port skips one of its original's callees without
# calling or marking it and the row is not in re/audit/baseline.csv. Its outputs go to the build folder.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME audit_callgraph
             COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tools/scripts/callgraph_audit.py
                     --root ${CMAKE_SOURCE_DIR} --out ${CMAKE_CURRENT_BINARY_DIR}/audit --check)
    # Branch coverage (tools/scripts/branch_coverage.py): every not reached block of a ported function is listed in
    # re/audit/branch_gaps.csv with a reason; uses the ports the audit above just wrote.
    set_tests_properties(audit_callgraph PROPERTIES FIXTURES_SETUP callgraph)
    add_test(NAME audit_branches
             COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tools/scripts/branch_coverage.py --check
                     --ports ${CMAKE_CURRENT_BINARY_DIR}/audit/ports.csv)
    set_tests_properties(audit_branches PROPERTIES FIXTURES_REQUIRED callgraph)
    # The literal ratchet (docs/coding-style.md): no module may get more unnamed literals or fixed-count limits than
    # re/audit/literals_baseline.csv.
    add_test(NAME audit_literals
             COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tools/scripts/literal_audit.py
                     --root ${CMAKE_SOURCE_DIR} --out ${CMAKE_CURRENT_BINARY_DIR}/audit --check)
    # The mod version's language files (tools/scripts/lang_check.py): every key in en and ru, the same arguments, no
    # key used in src/ without a text, no unused key.
    add_test(NAME lang_check
             COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tools/scripts/lang_check.py
                     --root ${CMAKE_SOURCE_DIR} --strict)
endif()

# The diff tests load the 32-bit Heroes3.exe into their own process: x86 only.
if(WIN32 AND H3_X86)
    add_executable(h3_difftest
        difftest/main.cpp
        difftest/rng_trace.cpp
        difftest/redzone.cpp
        difftest/sbh_check.cpp
        difftest/leak_trace.cpp
        difftest/coverage.cpp
        difftest/boundary.cpp
        difftest/ref_image.cpp
        difftest/combat_stand.cpp
        difftest/diff_combat_attack.cpp
        difftest/diff_combat_move.cpp
        difftest/diff_combat_cast.cpp
        difftest/diff_campaign.cpp
        difftest/diff_puzzle_share.cpp
        difftest/diff_combat_ai.cpp
        difftest/diff_combat_ai_spells.cpp
        difftest/diff_combat_ai_retreat.cpp
        difftest/diff_combat_loop.cpp
        difftest/diff_combat_human.cpp
        difftest/human_stand.cpp
        difftest/diff_combat_victory.cpp
        difftest/diff_combat_cov7.cpp
        difftest/diff_combat_screen.cpp
        difftest/diff_uitest21_battle.cpp
        difftest/diff_uitest22_battle.cpp
        difftest/diff_combat_input.cpp
        difftest/diff_combat_ui2.cpp
        difftest/diff_combat_start.cpp
        difftest/diff_combat_auto.cpp
        difftest/diff_ai_artifact.cpp
        difftest/diff_ai_event.cpp
        difftest/diff_ai_player.cpp
        difftest/diff_ai_start_turn.cpp
        difftest/diff_ai_hire.cpp
        difftest/diff_adv_move.cpp
        difftest/diff_ai_enter_town.cpp
        difftest/diff_ai_swap.cpp
        difftest/diff_town_actions.cpp
        difftest/diff_ai_move.cpp
        difftest/diff_object_visit.cpp
        difftest/diff_visit_targeted.cpp
        difftest/diff_ai_turn.cpp
        difftest/ai_artifact_stand.cpp
        difftest/diff_combat_damage.cpp
        difftest/diff_command_line.cpp
        difftest/diff_def.cpp
        difftest/diff_deflate.cpp
        difftest/diff_early_setup.cpp
        difftest/diff_early_setup_prelude.cpp
        difftest/diff_early_setup_full.cpp
        difftest/diff_fisher.cpp
        difftest/diff_font.cpp
        difftest/diff_game_data.cpp
        difftest/diff_gzip.cpp
        difftest/diff_gz_inflate.cpp
        difftest/diff_zinflate.cpp
        difftest/diff_town_buy_build.cpp
        difftest/diff_town_generators.cpp
        difftest/diff_h3m.cpp
        difftest/diff_h3m_events.cpp
        difftest/diff_h3m_library.cpp
        difftest/diff_h3m_load.cpp
        difftest/diff_h3m_newmap_misc.cpp
        difftest/diff_newmap.cpp
        difftest/diff_new_week.cpp
        difftest/diff_rng_gen.cpp
        difftest/diff_fresh_game.cpp
        difftest/diff_game_helpers.cpp
        difftest/diff_notify_defeated.cpp
        difftest/diff_ownership.cpp
        difftest/diff_victory.cpp
        difftest/newmap_stand.cpp
        difftest/diff_newmap_heroes.cpp
        difftest/diff_newmap_tail.cpp
        difftest/diff_h3m_objects.cpp
        difftest/diff_h3m_place.cpp
        difftest/diff_h3m_random.cpp
        difftest/h3m_load_stand.cpp
        difftest/h3m_objects_stand.cpp
        difftest/diff_hero_state.cpp
        difftest/diff_hero_skills.cpp
        difftest/diff_hero_queries.cpp
        difftest/diff_oor_hero_ui.cpp
        difftest/diff_hsv.cpp
        difftest/diff_random.cpp
        difftest/diff_resource_open.cpp
        difftest/diff_rmg_boundaries.cpp
        difftest/diff_rmg_generate.cpp
        difftest/diff_rmg_lines.cpp
        difftest/diff_rmg_island.cpp
        difftest/diff_rmg_template.cpp
        difftest/diff_rmg_terrain.cpp
        difftest/diff_rmg_voronoi.cpp
        difftest/diff_rmg_zones.cpp
        difftest/diff_load_game.cpp
        difftest/diff_save_game.cpp
        difftest/diff_e2e.cpp
        difftest/e2e_human.cpp
        difftest/human_battle_stand.cpp
        difftest/e2e_stand.cpp
        difftest/save_legacy.cpp
        difftest/save_stand.cpp
        difftest/whole_compare.cpp
        difftest/diff_sound.cpp
        difftest/diff_env_sounds.cpp
        difftest/diff_sound_manager.cpp
        difftest/diff_video_player.cpp
        difftest/diff_force_feedback.cpp
        difftest/diff_remote_local.cpp
        difftest/diff_net_header_msg.cpp
        difftest/diff_lobby_sort.cpp
        difftest/diff_dplay.cpp
        difftest/diff_remote_session.cpp
        difftest/diff_net_msg.cpp
        difftest/diff_net_save_diff.cpp
        difftest/diff_net_game.cpp
        difftest/diff_net_dialogs.cpp
        difftest/diff_net_combat.cpp
        difftest/diff_net_control.cpp
        difftest/diff_net_save_transfer.cpp
        difftest/diff_progress_bar.cpp
        difftest/diff_executive.cpp
        difftest/diff_adv_manager_ctor.cpp
        difftest/diff_dialog_frame_click.cpp
        difftest/diff_uitest14.cpp
        difftest/diff_loaders.cpp
        difftest/diff_resource_manager.cpp
        difftest/diff_lod.cpp
        difftest/diff_lodset.cpp
        difftest/diff_pathfinder.cpp
        difftest/diff_pcx.cpp
        difftest/diff_prefs.cpp
        difftest/diff_terrain_cost.cpp
        difftest/diff_text.cpp
        difftest/diff_texts.cpp
        difftest/diff_town_state.cpp
        difftest/diff_traits.cpp
        difftest/diff_video.cpp
        difftest/diff_av_cov.cpp
    )
    # The RNG trace (difftest/rng_trace.h) names our caller of a diverging draw from the linker's map.
    target_link_options(h3_difftest PRIVATE /MAP)
    # Branch coverage round 8: direct cases for the logic tier's gaps.
    target_sources(h3_difftest PRIVATE
        difftest/diff_cov8_logic.cpp
    )
    # Branch coverage: the last open rows of the logic and UI tiers.
    target_sources(h3_difftest PRIVATE
        difftest/diff_cov_open_rows.cpp
    )
    # Branch coverage round 14: direct cases for the logic tier's test rows.
    target_sources(h3_difftest PRIVATE
        difftest/diff_cov14_logic.cpp
    )
    # Branch coverage round 15: direct cases for the logic tier's test rows.
    target_sources(h3_difftest PRIVATE
        difftest/diff_cov15_logic.cpp
    )
    # Branch coverage round 16: the logic tier's test rows and the crash rows' probes (re/notes/cov16-logic.md).
    target_sources(h3_difftest PRIVATE
        difftest/diff_cov16_logic.cpp
    )
    # Branch coverage round 20, the adventure side: direct cases (re/notes/cov20-adv.md).
    target_sources(h3_difftest PRIVATE
        difftest/diff_cov20_adv.cpp
        difftest/diff_cov21_adv.cpp
    )
    # The crash rows' proofs: the image faults on the crafted -1 where ours refuses (re/notes/crash_proof.md).
    target_sources(h3_difftest PRIVATE
        difftest/diff_crash_probes.cpp
        difftest/diff_net_rows.cpp
    )
    # The net-leftovers block: eventSound, the net/debug rows' direct cases (re/notes/net-leftovers.md).
    target_sources(h3_difftest PRIVATE
        difftest/diff_net_leftovers.cpp
        difftest/diff_decomp_left.cpp
        difftest/diff_map_text_play.cpp
        difftest/diff_oor_game.cpp
    )
    target_link_libraries(h3_difftest PRIVATE h3core)
    target_include_directories(h3_difftest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_difftest PRIVATE ${H3_DATA_DEFS} H3_REPO_DIR="${CMAKE_SOURCE_DIR}"
                               H3_E2E_REPROS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/difftest/e2e_repros")
    # The Heroes3.exe image is loaded at its own base 0x400000 (no relocations): our exe goes higher, without ASLR.
    target_link_options(h3_difftest PRIVATE /BASE:0x20000000 /FIXED /DYNAMICBASE:NO /LARGEADDRESSAWARE:NO)
    # The UI base (src/h3/ui).
    target_sources(h3_difftest PRIVATE
        difftest/diff_ui_bitmap.cpp
        difftest/diff_ui_dialogs.cpp
        difftest/diff_ui_sprite.cpp
        difftest/diff_ui_widgets.cpp
        difftest/ui_stand.cpp
    )
    # The adventure map view (h3/ui/advmap).
    target_sources(h3_difftest PRIVATE
        difftest/advmap_stand.cpp
        difftest/diff_adv_chat.cpp
        difftest/diff_adv_manager.cpp
        difftest/diff_turn_duration.cpp
        difftest/diff_quick_views.cpp
        difftest/diff_overview.cpp
        difftest/diff_map_pick.cpp
        difftest/diff_options_windows.cpp
        difftest/diff_quest_log.cpp
        difftest/diff_view_world_window.cpp
        difftest/diff_adv_window.cpp
        difftest/diff_computer_screen.cpp
        difftest/diff_adv_options.cpp
        difftest/diff_advmap.cpp
        difftest/diff_advmap_control.cpp
        difftest/diff_advmap_hover.cpp
        difftest/diff_advmap_viewworld.cpp
        difftest/diff_mouse_manager.cpp
    )
    # The crash rows of the adventure map's drawing: a zero-frame DEF in a sprite slot (re/notes/crash_proof.md).
    target_sources(h3_difftest PRIVATE
        difftest/diff_crash_sprites.cpp
    )
    # The town and hero screens (src/h3/ui/screens).
    target_sources(h3_difftest PRIVATE
        difftest/diff_hero_screen.cpp
        difftest/diff_hd_spellbook.cpp
        difftest/diff_level_up.cpp
        difftest/diff_uitest7_game.cpp
        difftest/diff_town_screens.cpp
        difftest/diff_split_window.cpp
        difftest/screen_stand.cpp
    )
    # The town screen itself and its last windows.
    target_sources(h3_difftest PRIVATE
        difftest/diff_town_screen.cpp
        difftest/diff_view_army.cpp
        difftest/diff_view_army_battle.cpp
        difftest/diff_skeleton_window.cpp
        difftest/diff_scenario_info.cpp
    )
    # The human player's visit windows.
    target_sources(h3_difftest PRIVATE
        difftest/diff_visit_windows.cpp
        difftest/diff_map_windows.cpp
    )
    # The main menu and the lobby.
    target_sources(h3_difftest PRIVATE
        difftest/diff_main_menu.cpp
        difftest/diff_multiplayer_window.cpp
    )
    # UI coverage of the menu, lobby and campaign screens (round 2).
    target_sources(h3_difftest PRIVATE
        difftest/diff_menu_cov.cpp
        difftest/diff_menu_edges.cpp
        difftest/diff_menubar.cpp
        difftest/diff_host_present.cpp
        difftest/diff_uitest7_menu.cpp
    )
    # The combat window (the screens' stand; after the other tests: the stand's text purge leaves the object visits'
    # texts to be loaded again).
    target_sources(h3_difftest PRIVATE
        difftest/diff_combat_window.cpp
        difftest/diff_combat_chat.cpp
        difftest/diff_combat_results.cpp
        difftest/diff_lobby_version.cpp
        difftest/diff_oor_battle.cpp
        difftest/diff_oor_combat.cpp
    )
    # The end-to-end test from the main menu: the image's oldmain against h3_game's App (src/app, headless).
    target_sources(h3_difftest PRIVATE
        difftest/e2e_menu_stand.cpp
        difftest/e2e_monkey.cpp
        difftest/diff_e2e_menu.cpp
        difftest/diff_net_e2e.cpp
        difftest/diff_recorded_dialogs.cpp
    )
    target_link_libraries(h3_difftest PRIVATE h3app)
    # A map file: a crash's module offset names the function (H3_LOG_EXCEPTIONS prints the offsets).
    if(MSVC)
        target_link_options(h3_difftest PRIVATE "/MAP:$<TARGET_FILE_DIR:h3_difftest>/h3_difftest.map")
    endif()
    # The reference: the original English HEROES3.EXE (GOG). By hand: --rus (Russian SoD 3.2), --eng (the exe HD Mod
    # regenerates).
    add_test(NAME difftest COMMAND h3_difftest --gog)
    set_tests_properties(difftest PROPERTIES SKIP_RETURN_CODE 77)  # no game exe
endif()

# The control API's smoke test (re/notes/mcp-control.md): h3_game started hidden with --control on a test map, its
# state queried over the pipe, then quit. Skipped (77) without the game data.
if(WIN32)
    add_executable(h3_control_smoke control_smoke.cpp)
    target_link_libraries(h3_control_smoke PRIVATE h3control)
    target_include_directories(h3_control_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_control_smoke PRIVATE ${H3_DATA_DEFS})
    add_dependencies(h3_control_smoke h3_game h3_mcp)
    add_test(NAME control_smoke COMMAND h3_control_smoke $<TARGET_FILE:h3_game> $<TARGET_FILE:h3_mcp>)
    set_tests_properties(control_smoke PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300)
    add_test(NAME control_smoke_hd COMMAND h3_control_smoke $<TARGET_FILE:h3_game> $<TARGET_FILE:h3_mcp> --hd)
    set_tests_properties(control_smoke_hd PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300)
endif()

# A network game of two running games over 127.0.0.1, with HD Mod on (tests/net_smoke.cpp). Skipped (77) without the
# game data.
if(WIN32)
    add_executable(h3_net_smoke net_smoke.cpp)
    target_link_libraries(h3_net_smoke PRIVATE h3control)
    target_include_directories(h3_net_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_net_smoke PRIVATE ${H3_DATA_DEFS})
    add_dependencies(h3_net_smoke h3_game)
    foreach(case hd host guest hotseat)
        add_test(NAME net_smoke_${case} COMMAND h3_net_smoke $<TARGET_FILE:h3_game> ${case})
        set_tests_properties(net_smoke_${case} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
    endforeach()
endif()

# The mod version's Mods window over the main menu keeps its pixels while the menu video runs
# (tests/mods_menu_smoke.cpp, re/tasks/mods-window-bleed.md). Skipped (77) without the game data.
if(WIN32)
    add_executable(h3_mods_menu_smoke mods_menu_smoke.cpp)
    target_include_directories(h3_mods_menu_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_mods_menu_smoke PRIVATE ${H3_DATA_DEFS})
    add_dependencies(h3_mods_menu_smoke h3_game)
    add_test(NAME mods_menu_smoke COMMAND h3_mods_menu_smoke $<TARGET_FILE:h3_game>)
    set_tests_properties(mods_menu_smoke PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 200)
endif()

# The replay viewer: a short game recorded, watched, jumped in, commented, played on (tests/replay_viewer_smoke.cpp).
# Skipped (77) without the game data.
if(WIN32)
    add_executable(h3_replay_viewer_smoke replay_viewer_smoke.cpp)
    target_include_directories(h3_replay_viewer_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_replay_viewer_smoke PRIVATE ${H3_DATA_DEFS})
    target_link_libraries(h3_replay_viewer_smoke PRIVATE h3replayfile)
    add_dependencies(h3_replay_viewer_smoke h3_game h3_replay_file)
    add_test(NAME replay_viewer_smoke COMMAND h3_replay_viewer_smoke $<TARGET_FILE:h3_game>)
    set_tests_properties(replay_viewer_smoke PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1200)
    # The window over the viewer's jumps: real windows on a desktop of the test's own.
    add_test(NAME replay_viewer_jumps COMMAND h3_replay_viewer_smoke $<TARGET_FILE:h3_game> jumps)
    set_tests_properties(replay_viewer_jumps PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 2400)
    add_test(NAME replay_viewer_places COMMAND h3_replay_viewer_smoke $<TARGET_FILE:h3_game> places)
    set_tests_properties(replay_viewer_places PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1200)
endif()

# Every deed of the player has a row of its own kind in the viewer's list (tests/replay_rows_smoke.cpp): a game on a map
# of our own (tests/deeds_map.h), played through the control pipe and recorded. Skipped (77) without the game data.
if(WIN32)
    add_executable(h3_replay_rows_smoke replay_rows_smoke.cpp ${CMAKE_SOURCE_DIR}/src/app/replay/entries.cpp ${CMAKE_SOURCE_DIR}/src/app/replay/index_file.cpp)
    target_include_directories(h3_replay_rows_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_replay_rows_smoke PRIVATE ${H3_DATA_DEFS})
    target_link_libraries(h3_replay_rows_smoke PRIVATE h3control h3replayfile)
    add_dependencies(h3_replay_rows_smoke h3_game)
    add_test(NAME replay_rows_smoke COMMAND h3_replay_rows_smoke $<TARGET_FILE:h3_game>)
    set_tests_properties(replay_rows_smoke PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1800)

    # Every way a battle ends, and where "to the end of the battle" stops then.
    add_executable(h3_replay_ends_smoke replay_ends_smoke.cpp ${CMAKE_SOURCE_DIR}/src/app/replay/entries.cpp ${CMAKE_SOURCE_DIR}/src/app/replay/index_file.cpp)
    target_include_directories(h3_replay_ends_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_replay_ends_smoke PRIVATE ${H3_DATA_DEFS})
    target_link_libraries(h3_replay_ends_smoke PRIVATE h3control h3replayfile)
    add_dependencies(h3_replay_ends_smoke h3_game)
    add_test(NAME replay_ends_smoke COMMAND h3_replay_ends_smoke $<TARGET_FILE:h3_game>)
    add_executable(h3_replay_boxes_smoke replay_boxes_smoke.cpp ${CMAKE_SOURCE_DIR}/src/app/replay/entries.cpp ${CMAKE_SOURCE_DIR}/src/app/replay/index_file.cpp)
    target_include_directories(h3_replay_boxes_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_replay_boxes_smoke PRIVATE ${H3_DATA_DEFS})
    target_link_libraries(h3_replay_boxes_smoke PRIVATE h3control h3replayfile)
    add_dependencies(h3_replay_boxes_smoke h3_game)
    add_test(NAME replay_boxes_smoke COMMAND h3_replay_boxes_smoke $<TARGET_FILE:h3_game>)
    set_tests_properties(replay_ends_smoke PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1800)
    set_tests_properties(replay_boxes_smoke PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1800)
    add_executable(h3_replay_leave_smoke replay_leave_smoke.cpp)
    target_include_directories(h3_replay_leave_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_replay_leave_smoke PRIVATE ${H3_DATA_DEFS})
    target_link_libraries(h3_replay_leave_smoke PRIVATE h3control)
    add_dependencies(h3_replay_leave_smoke h3_game)
    add_test(NAME replay_leave_smoke COMMAND h3_replay_leave_smoke $<TARGET_FILE:h3_game>)
    set_tests_properties(replay_leave_smoke PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1800)

    # The same walk through the list of any recording, by hand.
    add_executable(h3_replay_walk_smoke replay_walk_smoke.cpp)
    target_include_directories(h3_replay_walk_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_replay_walk_smoke PRIVATE ${H3_DATA_DEFS})
    target_link_libraries(h3_replay_walk_smoke PRIVATE h3control)

    # Any recording's list folded and unfolded, play on from it, and every picture shown without the mouse, by hand.
    add_executable(h3_replay_fold_smoke replay_fold_smoke.cpp)
    target_include_directories(h3_replay_fold_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_replay_fold_smoke PRIVATE ${H3_DATA_DEFS})
    target_link_libraries(h3_replay_fold_smoke PRIVATE h3control)

    # The film of a battle's results while the screen is made anew under it, by hand (any recording with a battle).
    add_executable(h3_replay_film_smoke replay_film_smoke.cpp)
    target_include_directories(h3_replay_film_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_replay_film_smoke PRIVATE ${H3_DATA_DEFS})
    target_link_libraries(h3_replay_film_smoke PRIVATE h3control)
    add_dependencies(h3_replay_film_smoke h3_game)
    # What stands on a stop of any recording is what is: the selected hero, a computer's banner, the way's end; by hand.
    add_executable(h3_replay_stops_smoke replay_stops_smoke.cpp)
    target_include_directories(h3_replay_stops_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_replay_stops_smoke PRIVATE ${H3_DATA_DEFS})
    target_link_libraries(h3_replay_stops_smoke PRIVATE h3control)

    # Played on from the end of a recording, wherever that is.
    add_executable(h3_replay_play_on_smoke replay_play_on_smoke.cpp)
    target_include_directories(h3_replay_play_on_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_replay_play_on_smoke PRIVATE ${H3_DATA_DEFS})
    target_link_libraries(h3_replay_play_on_smoke PRIVATE h3control)
    add_dependencies(h3_replay_play_on_smoke h3_game)
    add_test(NAME replay_play_on_smoke COMMAND h3_replay_play_on_smoke $<TARGET_FILE:h3_game>)
    set_tests_properties(replay_play_on_smoke PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1200)

    # What music plays where the viewer stops, by hand (the steps are of one recording).
    add_executable(h3_replay_music_smoke replay_music_smoke.cpp)
    target_include_directories(h3_replay_music_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_replay_music_smoke PRIVATE ${H3_DATA_DEFS})
    target_link_libraries(h3_replay_music_smoke PRIVATE h3control)
    add_dependencies(h3_replay_music_smoke h3_game)

    # When a game is recorded, and the switch of it, rule by rule.
    add_executable(h3_replay_switch_smoke replay_switch_smoke.cpp)
    target_include_directories(h3_replay_switch_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_replay_switch_smoke PRIVATE ${H3_DATA_DEFS})
    target_link_libraries(h3_replay_switch_smoke PRIVATE h3control h3replayfile)
    add_dependencies(h3_replay_switch_smoke h3_game)
    add_test(NAME replay_switch_smoke COMMAND h3_replay_switch_smoke $<TARGET_FILE:h3_game>)
    set_tests_properties(replay_switch_smoke PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1800)

    # Two clicks taken for a double one: the recording says it, a repeat goes the same way.
    add_executable(h3_replay_clicks_smoke replay_clicks_smoke.cpp)
    target_include_directories(h3_replay_clicks_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_replay_clicks_smoke PRIVATE ${H3_DATA_DEFS})
    target_link_libraries(h3_replay_clicks_smoke PRIVATE h3control)
    add_dependencies(h3_replay_clicks_smoke h3_game h3_replay_file)
    add_test(NAME replay_clicks_smoke COMMAND h3_replay_clicks_smoke $<TARGET_FILE:h3_game>)
    set_tests_properties(replay_clicks_smoke PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 900)

    # One game gone on with two ways from its saves, one of them moved and renamed, with an option and cheats: one file, both ways to the same sums.
    add_executable(h3_replay_ways_smoke replay_ways_smoke.cpp)
    target_include_directories(h3_replay_ways_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_replay_ways_smoke PRIVATE ${H3_DATA_DEFS})
    target_link_libraries(h3_replay_ways_smoke PRIVATE h3control h3replayfile)
    add_dependencies(h3_replay_ways_smoke h3_game)
    add_test(NAME replay_ways_smoke COMMAND h3_replay_ways_smoke $<TARGET_FILE:h3_game>)
    set_tests_properties(replay_ways_smoke PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1200)

    # The viewer's pictures are the game's: HD's frame round a town after a jump, the small map with "show the whole map".
    add_executable(h3_replay_pictures_smoke replay_pictures_smoke.cpp)
    target_include_directories(h3_replay_pictures_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_replay_pictures_smoke PRIVATE ${H3_DATA_DEFS})
    target_link_libraries(h3_replay_pictures_smoke PRIVATE h3control h3replayfile)
    add_dependencies(h3_replay_pictures_smoke h3_game h3_replay_file)
    add_test(NAME replay_pictures_smoke COMMAND h3_replay_pictures_smoke $<TARGET_FILE:h3_game>)
    set_tests_properties(replay_pictures_smoke PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1200)
endif()

# The HD Mod / SoD_SP options reach a started game (tests/options_smoke.cpp, task HD-R): h3_mod.ini's SoD_SP switch
# shows in newMap's noted changes. Skipped (77) without the game data.
if(WIN32)
    add_executable(h3_options_smoke options_smoke.cpp)
    target_include_directories(h3_options_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_options_smoke PRIVATE ${H3_DATA_DEFS})
    add_dependencies(h3_options_smoke h3_game)
    add_test(NAME options_smoke COMMAND h3_options_smoke $<TARGET_FILE:h3_game> --window)
    set_tests_properties(options_smoke PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 400)
endif()

# Block B0 part 3: HD.UI.AdvMgr.SkipMapMsgs in play (tests/hd_status_smoke.cpp): with the HD group on, a visit opens a
# message box with skipMapMessages off and shows HD's status line instead with it on. Skipped (77) without the game
# data or a target object in reach.
if(WIN32)
    add_executable(h3_hd_status_smoke hd_status_smoke.cpp)
    target_link_libraries(h3_hd_status_smoke PRIVATE h3control)
    target_include_directories(h3_hd_status_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_hd_status_smoke PRIVATE ${H3_DATA_DEFS})
    add_dependencies(h3_hd_status_smoke h3_game)
    add_test(NAME hd_status_smoke COMMAND h3_hd_status_smoke $<TARGET_FILE:h3_game>)
    set_tests_properties(hd_status_smoke PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
endif()

# Block C6: leaving a battle through HD's options window, the meeting's "select the right hero" and the clicks with
# held keys in play (tests/hd_windows_smoke.cpp), a game for each part. Skipped (77) without the game data or the map.
if(WIN32)
    add_executable(h3_hd_windows_smoke hd_windows_smoke.cpp)
    target_link_libraries(h3_hd_windows_smoke PRIVATE h3control h3core gdiplus)
    target_include_directories(h3_hd_windows_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_hd_windows_smoke PRIVATE ${H3_DATA_DEFS})
    add_dependencies(h3_hd_windows_smoke h3_game h3_replay_file)
    foreach(part menu load restart key meeting army map battle quick folders options tavern wheel focus replay advmenu route middle suits walk leave gates exchange exchangeplain exchangeoff briefing random objects lobby mods rows effects effectshd effectssod values)
        add_test(NAME hd_windows_smoke_${part} COMMAND h3_hd_windows_smoke $<TARGET_FILE:h3_game> ${part})
        set_tests_properties(hd_windows_smoke_${part} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
    endforeach()
    foreach(size 800x600 1707x1067)  # a recording of each size is watched at the others
        add_test(NAME hd_windows_smoke_exchange_${size} COMMAND h3_hd_windows_smoke $<TARGET_FILE:h3_game> exchange)
        set_tests_properties(hd_windows_smoke_exchange_${size} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 900 ENVIRONMENT "H3_HD_WINDOWS_SIZE=${size}")
    endforeach()
    set_tests_properties(hd_windows_smoke_exchange hd_windows_smoke_exchangeplain PROPERTIES TIMEOUT 900)
    set_tests_properties(hd_windows_smoke_rows hd_windows_smoke_effects hd_windows_smoke_effectshd hd_windows_smoke_effectssod hd_windows_smoke_values PROPERTIES TIMEOUT 1600)  # a game of many steps
endif()

# Block C1: the same game at 800x600, 1024x768 and 1707x1067 (tests/layout_smoke.cpp): the generator's draws and the
# autosaves are equal. Skipped (77) without the game data.
if(WIN32)
    add_executable(h3_layout_smoke layout_smoke.cpp)
    target_link_libraries(h3_layout_smoke PRIVATE h3control)
    target_include_directories(h3_layout_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_layout_smoke PRIVATE ${H3_DATA_DEFS})
    add_dependencies(h3_layout_smoke h3_game)
    add_test(NAME layout_smoke COMMAND h3_layout_smoke $<TARGET_FILE:h3_game>)
    set_tests_properties(layout_smoke PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
endif()

# Block C1 part 2: a closed window leaves nothing of itself on a larger screen (tests/repaint_smoke.cpp): wide and long
# messages, the windows over the map and over the town. Skipped (77) without the game data.
if(WIN32)
    add_executable(h3_repaint_smoke repaint_smoke.cpp)
    target_link_libraries(h3_repaint_smoke PRIVATE h3control h3core)
    target_include_directories(h3_repaint_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_repaint_smoke PRIVATE ${H3_DATA_DEFS})
    add_dependencies(h3_repaint_smoke h3_game)
    add_test(NAME repaint_smoke COMMAND h3_repaint_smoke $<TARGET_FILE:h3_game>)
    set_tests_properties(repaint_smoke PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1200)
    add_test(NAME repaint_smoke_32bit COMMAND h3_repaint_smoke $<TARGET_FILE:h3_game>)
    set_tests_properties(repaint_smoke_32bit PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1200
        ENVIRONMENT "H3_REPAINT_DEPTH=32;H3_REPAINT_SIZE=1707x1067")
endif()

# The graphics settings window in play (tests/graphics_smoke.cpp): opened from the main menu and from a running game,
# every setting changed and stored, the live change equal to a restart. Skipped (77) without the game data.
if(WIN32)
    add_executable(h3_graphics_smoke graphics_smoke.cpp)
    target_link_libraries(h3_graphics_smoke PRIVATE h3control)
    target_include_directories(h3_graphics_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_graphics_smoke PRIVATE ${H3_DATA_DEFS})
    add_dependencies(h3_graphics_smoke h3_game)
    foreach(part start menu map filter cursor)
        add_test(NAME graphics_smoke_${part} COMMAND h3_graphics_smoke $<TARGET_FILE:h3_game> ${part})
        set_tests_properties(graphics_smoke_${part} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 900)
    endforeach()
endif()

# The mod version's data in the running game's saves (tests/save_extension_smoke.cpp, docs/save-extension.md): written,
# loaded, damaged, a later version's, HD's own data kept. Skipped (77) without the game data.
if(WIN32)
    add_executable(h3_save_extension_smoke save_extension_smoke.cpp)
    target_link_libraries(h3_save_extension_smoke PRIVATE h3control h3core)
    target_include_directories(h3_save_extension_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_save_extension_smoke PRIVATE ${H3_DATA_DEFS})
    add_dependencies(h3_save_extension_smoke h3_game)
    add_test(NAME save_extension_smoke COMMAND h3_save_extension_smoke $<TARGET_FILE:h3_game>)
    set_tests_properties(save_extension_smoke PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 2400)
endif()

# The campaign screens' videos in a running h3_game (tests/video_smoke.cpp): the campaign window's hovered preview
# animates, the prologue shows its video frame. Skipped (77) without the game data or the video DLLs.
if(WIN32)
    add_executable(h3_video_smoke video_smoke.cpp)
    target_include_directories(h3_video_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_video_smoke PRIVATE ${H3_DATA_DEFS})
    add_dependencies(h3_video_smoke h3_game)
    add_test(NAME video_smoke COMMAND h3_video_smoke $<TARGET_FILE:h3_game>)
    set_tests_properties(video_smoke PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300)
endif()

# The HD stand: the HD options' diff tests against the regenerated ENG exe with HD Mod and its packs loaded from a
# copy of the game folder (H3_HD_DIR). Not in ctest: it needs that copy, and HD's patches change the image globally.
# It also links every diff test of h3_difftest (their main excepted): with H3_HD_OPTIONS they run against the image
# with the chosen options' injections (hd_main.cpp). x86 only, like h3_difftest.
if(WIN32 AND H3_X86)
    get_target_property(H3_DIFF_SOURCES h3_difftest SOURCES)
    list(FILTER H3_DIFF_SOURCES EXCLUDE REGEX "difftest/main\\.cpp$")
    add_executable(h3_hdstand
        difftest/hd_main.cpp
        difftest/hd_stand.cpp
        difftest/hd_diff_sodsp.cpp
        difftest/hd_diff_sodsp_save.cpp
        difftest/hd_diff_week.cpp
        difftest/hd_diff_stand.cpp
        difftest/hd_diff_single_rows.cpp
        difftest/hd_diff_sound.cpp
        difftest/hd_diff_ui.cpp
        difftest/hd_diff_true32.cpp
        difftest/hd_diff_scale.cpp
        difftest/hd_diff_sprites.cpp
        difftest/hd_diff_layout.cpp
        difftest/hd_diff_startup.cpp
        difftest/hd_diff_menus.cpp
        difftest/hd_diff_folders.cpp
        difftest/hd_diff_random_map.cpp
        difftest/hd_diff_superrus.cpp
        difftest/hd_diff_widgets.cpp
        difftest/hd_diff_resources.cpp
        difftest/hd_diff_combat.cpp
        difftest/hd_diff_combat_size.cpp
        difftest/hd_diff_combat_sodsp.cpp
        difftest/hd_diff_combat_panels.cpp
        difftest/hd_diff_adventure.cpp
        difftest/hd_diff_town.cpp
        difftest/hd_diff_town_layout.cpp
        difftest/hd_diff_exchange.cpp
        difftest/hd_diff_windows.cpp
        difftest/hd_diff_hero_windows.cpp
        difftest/hd_diff_pass_through.cpp
        difftest/hd_diff_town_panel.cpp
        difftest/hd_diff_gaps.cpp
        difftest/hd_diff_map_repair.cpp
        difftest/hd_diff_net.cpp
        difftest/hd_diff_battle_extras.cpp
        difftest/hd_diff_costumes.cpp
        difftest/hd_diff_sodsp_dialogs.cpp
        difftest/hd_diff_sodsp_rest.cpp
        difftest/hd_diff_sodsp_writes.cpp
        difftest/hd_diff_hdplus.cpp
        difftest/hd_diff_hdplus_battle.cpp
        difftest/hd_diff_hdplus_windows.cpp
        difftest/hd_diff_maprules.cpp
        difftest/hd_diff_sodsp_windows.cpp
        difftest/hd_diff_sodsp_options.cpp
        difftest/hd_picture.cpp
        difftest/hd_diff_map.cpp
        difftest/hd_picture_windows.cpp
        difftest/hd_picture_battle.cpp
        difftest/hd_picture_popups.cpp
        difftest/hd_picture_video.cpp
        ${H3_DIFF_SOURCES}
    )
    target_link_libraries(h3_hdstand PRIVATE h3core h3app psapi)
    target_include_directories(h3_hdstand PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_hdstand PRIVATE ${H3_DATA_DEFS} H3_REPO_DIR="${CMAKE_SOURCE_DIR}" H3_HD_STAND
                               H3_E2E_REPROS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/difftest/e2e_repros")
    target_link_options(h3_hdstand PRIVATE /BASE:0x20000000 /FIXED /DYNAMICBASE:NO /LARGEADDRESSAWARE:NO
        "/MAP:$<TARGET_FILE_DIR:h3_hdstand>/h3_hdstand.map")  # names a crash's module offset
endif()

# The refactoring's whole-game checks: the replay recorder (h3_replay, ctest replays) and the frozen-build oracle
# (h3_oracle with H3_ORACLE, ctest oracle_*); re/notes/oracle-replay.md. x86 only: the oracle replays the frozen x86
# original.
if(WIN32 AND H3_X86)
    add_subdirectory(oracle)
    add_subdirectory(replay)
endif()
