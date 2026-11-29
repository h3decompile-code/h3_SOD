# Unit tests (portable) and the diff-test stand against Heroes3.exe (Windows x86 only).
set(H3_DATA_DEFS H3_ORIGINAL_DIR="${H3_ORIGINAL_DIR}"
    H3_GOG_EXE="${CMAKE_SOURCE_DIR}/Reference/GOG_Complete/Heroes3_GOG_Complete.exe")

add_executable(h3_unit
    unit/main.cpp
    unit/test_text.cpp
    unit/test_def.cpp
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
    unit/test_hero_name.cpp
    unit/test_overlaid_player.cpp
    unit/test_lang.cpp
    unit/test_sodsp_overflow.cpp
    unit/test_sodsp_combat.cpp
    unit/test_save_records.cpp
    unit/test_mods.cpp
    ${CMAKE_SOURCE_DIR}/src/app/gpu_layout.cpp
)
target_link_libraries(h3_unit PRIVATE h3core)
if(WIN32)
    target_link_libraries(h3_unit PRIVATE h3control)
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
        difftest/diff_h3m.cpp
        difftest/diff_h3m_events.cpp
        difftest/diff_h3m_library.cpp
        difftest/diff_h3m_load.cpp
        difftest/diff_h3m_newmap_misc.cpp
        difftest/diff_newmap.cpp
        difftest/diff_new_week.cpp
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
    target_compile_definitions(h3_difftest PRIVATE ${H3_DATA_DEFS})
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
        difftest/diff_oor_battle.cpp
        difftest/diff_oor_combat.cpp
    )
    # The end-to-end test from the main menu: the image's oldmain against h3_game's App (src/app, headless).
    target_sources(h3_difftest PRIVATE
        difftest/e2e_menu_stand.cpp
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
        difftest/hd_diff_week.cpp
        ${H3_DIFF_SOURCES}
    )
    target_link_libraries(h3_hdstand PRIVATE h3core h3app psapi)
    target_include_directories(h3_hdstand PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(h3_hdstand PRIVATE ${H3_DATA_DEFS} H3_REPO_DIR="${CMAKE_SOURCE_DIR}" H3_HD_STAND)
    target_link_options(h3_hdstand PRIVATE /BASE:0x20000000 /FIXED /DYNAMICBASE:NO /LARGEADDRESSAWARE:NO)
endif()

# The refactoring's whole-game checks: the replay recorder (h3_replay, ctest replays) and the frozen-build oracle
# (h3_oracle with H3_ORACLE, ctest oracle_*); re/notes/oracle-replay.md. x86 only: the oracle replays the frozen x86
# original.
if(WIN32 AND H3_X86)
    add_subdirectory(oracle)
endif()
