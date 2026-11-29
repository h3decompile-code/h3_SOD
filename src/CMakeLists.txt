# h3core is the portable core of the reimplementation (no WinAPI): resources, game CRT functions, game data.
add_library(h3core STATIC
    h3/map/object_slot_traits.cpp
    h3/adv/ai_artifact.cpp
    h3/adv/ai_creatures.cpp
    h3/adv/ai_end_turn.cpp
    h3/adv/ai_event.cpp
    h3/adv/ai_hire.cpp
    h3/adv/ai_move.cpp
    h3/adv/ai_player.cpp
    h3/adv/ai_start_turn.cpp
    h3/adv/ai_turn.cpp
    h3/adv/ai_value.cpp
    h3/adv/hero_magic.cpp
    h3/adv/pathfinder.cpp
    h3/adv/puzzle.cpp
    h3/adv/economy.cpp
    h3/model/game.cpp
    h3/adv/new_day.cpp
    h3/adv/new_week.cpp
    h3/adv/adv_events.cpp
    h3/adv/object_visit.cpp
    h3/adv/object_visit_pickups.cpp
    h3/adv/object_visit_moves.cpp
    h3/adv/object_visit_owned.cpp
    h3/adv/object_visit_banks.cpp
    h3/adv/object_visit_monsters.cpp
    h3/adv/object_visit_heroes.cpp
    h3/adv/object_visit_quests.cpp
    h3/adv/object_visit_boxes.cpp
    h3/adv/object_visit_combat.cpp
    h3/adv/adv_cheat.cpp
    h3/adv/menu_cheat.cpp
    h3/adv/adv_spells.cpp
    h3/adv/adv_step.cpp
    h3/adv/ai_equip.cpp
    h3/adv/ai_town_visit.cpp
    h3/adv/garrison.cpp
    h3/adv/adv_manager.cpp
    h3/adv/turn_duration.cpp
    h3/adv/hero_context.cpp
    h3/adv/event_replay.cpp
    h3/adv/env_sounds.cpp
    h3/av/sound_manager.cpp
    h3/av/video.cpp
    h3/av/poll_sound.cpp
    h3/av/force_feedback.cpp
    h3/game/remote_local.cpp
    h3/net/dplay.cpp
    h3/net/remote.cpp
    h3/net/net_msg.cpp
    h3/net/save_diff.cpp
    h3/net/net_game.cpp
    h3/net/net_combat.cpp
    h3/net/save_transfer.cpp
    h3/net/transport.cpp
    h3/adv/hero_meeting.cpp
    h3/adv/ownership.cpp
    h3/adv/terrain_cost.cpp
    h3/adv/town_buy.cpp
    h3/campaign/campaign_file.cpp
    h3/campaign/gz_inflate_buf.cpp
    h3/campaign/score.cpp
    h3/campaign/campaign_state.cpp
    h3/campaign/campaign_bonus.cpp
    h3/campaign/campaign_start.cpp
    h3/campaign/campaign_place.cpp
    h3/combat/attack.cpp
    h3/combat/battle.cpp
    h3/combat/battle_stack.cpp
    h3/combat/cast_spell.cpp
    h3/combat/next_army.cpp
    h3/combat/battle_loop.cpp
    h3/combat/battle_end.cpp
    h3/combat/battle_start.cpp
    h3/combat/auto_combat.cpp
    h3/combat/ai_values.cpp
    h3/combat/ai_order.cpp
    h3/combat/ai_targets.cpp
    h3/combat/ai_creature_spell.cpp
    h3/combat/ai_melee.cpp
    h3/combat/ai_spell_value.cpp
    h3/combat/ai_consider.cpp
    h3/combat/ai_enchant.cpp
    h3/combat/ai_retreat.cpp
    h3/combat/ai_spellcaster.cpp
    h3/combat/combat_path.cpp
    h3/combat/damage.cpp
    h3/combat/morale_luck.cpp
    h3/combat/movement.cpp
    h3/combat/siege.cpp
    h3/combat/spell_effects.cpp
    h3/combat/turn.cpp
    h3/combat/human.cpp
    h3/core/crt.cpp
    h3/core/random.cpp
    h3/core/text.cpp
    h3/content/content_db.cpp
    h3/content/ids_names.cpp
    h3/content/text.cpp
    h3/game/adventure_data.cpp
    h3/game/artifacts.cpp
    h3/game/command_line.cpp
    h3/game/combat_data.cpp
    h3/game/creatures.cpp
    h3/game/database.cpp
    h3/game/hero_artifacts.cpp
    h3/game/hero_level.cpp
    h3/game/hero_meeting.cpp
    h3/game/hero_skills.cpp
    h3/game/hero_state.cpp
    h3/mod/sodsp_movement.cpp
    h3/mod/mod_json.cpp
    h3/mod/mod_keys.cpp
    h3/mod/mod_manifest.cpp
    h3/mod/mod_ini.cpp
    h3/mod/mod_store.cpp
    h3/mod/mod_capi.cpp
    h3/game/heroes.cpp
    h3/game/prefs.cpp
    h3/game/spells.cpp
    h3/game/startup.cpp
    h3/game/texts.cpp
    h3/game/town_build.cpp
    h3/game/town_data.cpp
    h3/game/town_state.cpp
    h3/town/market.cpp
    h3/town/recruit.cpp
    h3/town/strips.cpp
    h3/town/town_rules.cpp
    h3/town/town_services.cpp
    h3/town/transformer.cpp
    h3/town/upgrade.cpp
    h3/game/victory.cpp
    h3/map/h3m_events.cpp
    h3/map/game_setup.cpp
    h3/map/h3m_header.cpp
    h3/map/h3m_heroes.cpp
    h3/map/h3m_library.cpp
    h3/map/h3m_load.cpp
    h3/map/h3m_map.cpp
    h3/map/h3m_objects.cpp
    h3/map/h3m_place.cpp
    h3/map/h3m_resolve.cpp
    h3/map/h3m_quests.cpp
    h3/map/h3m_random.cpp
    h3/map/player_record.cpp
    h3/map/h3m_randomize.cpp
    h3/map/h3m_scenario.cpp
    h3/map/h3m_town_events.cpp
    h3/map/h3m_towns.cpp
    h3/map/h3m_io.cpp
    h3/rmg/boundaries.cpp
    h3/rmg/connections.cpp
    h3/rmg/generator.cpp
    h3/rmg/line_painter.cpp
    h3/rmg/objects.cpp
    h3/rmg/placement.cpp
    h3/rmg/rmg_template.cpp
    h3/rmg/roads_rivers.cpp
    h3/rmg/terrain_painter.cpp
    h3/rmg/voronoi.cpp
    h3/rmg/zones.cpp
    h3/map/newmap.cpp
    h3/map/newmap_gates_grail.cpp
    h3/map/newmap_recruits.cpp
    h3/map/newmap_heroes.cpp
    h3/map/newmap_tail.cpp
    h3/map/newmap_victory.cpp
    h3/map/overlaid_player.cpp
    h3/map/quest_texts.cpp
    h3/map/town_setup.cpp
    h3/res/def.cpp
    h3/res/deflate.cpp
    h3/res/build_map.cpp
    h3/res/exe_image.cpp
    h3/res/font.cpp
    h3/res/gzip.cpp
    h3/res/gzip_writer.cpp
    h3/res/hsv.cpp
    h3/res/inflate.cpp
    h3/res/zinflate.cpp
    h3/res/loader.cpp
    h3/res/lod.cpp
    h3/res/lodset.cpp
    h3/res/pcx.cpp
    h3/res/resources.cpp
    h3/res/snd.cpp
    h3/res/text.cpp
    h3/res/victor.cpp
    h3/res/vid.cpp
    h3/save/load_game.cpp
    h3/save/save_game.cpp
    h3/save/save_map.cpp
    h3/save/save_read.cpp
    h3/save/save_records.cpp
)
target_include_directories(h3core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# Our DirectPlay transport (h3/net/transport) speaks TCP through Winsock.
if(WIN32)
    target_link_libraries(h3core PUBLIC ws2_32)
endif()

# The game's UI base (window manager, widgets, 16-bit drawing; src/h3/ui).
target_sources(h3core PRIVATE
    h3/ui/bitmap16.cpp
    h3/ui/dialog.cpp
    h3/ui/net_dialogs.cpp
    h3/ui/input.cpp
    h3/ui/normal_dialog.cpp
    h3/ui/sprite.cpp
    h3/ui/widgets.cpp
    h3/ui/window.cpp
    h3/ui/menubar.cpp
    h3/ui/mouse_thread.cpp
    h3/ui/mods/mods_widgets.cpp
    h3/ui/mods/mods_popups.cpp
    h3/ui/mods/mods_window.cpp
    h3/ui/mods/quick_panel.cpp
)

# The adventure map view (terrain, objects, heroes, shroud, radar; src/h3/ui/advmap).
target_sources(h3core PRIVATE
    h3/ui/advmap/adv_cells.cpp
    h3/ui/advmap/adv_chat.cpp
    h3/ui/advmap/adv_control.cpp
    h3/ui/advmap/adv_draw.cpp
    h3/ui/advmap/adv_hover.cpp
    h3/ui/advmap/adv_options.cpp
    h3/ui/advmap/adv_radar.cpp
    h3/ui/advmap/adv_res.cpp
    h3/ui/advmap/adv_window.cpp
    h3/ui/advmap/computer_screen.cpp
    h3/ui/advmap/mouse_manager.cpp
)
# The town and hero screens on the UI base (src/h3/ui/screens).
target_sources(h3core PRIVATE
    h3/ui/screens/adv_popup.cpp
    h3/ui/screens/castle_window.cpp
    h3/ui/screens/hall.cpp
    h3/ui/screens/hero_meeting.cpp
    h3/ui/screens/hero_screen.cpp
    h3/ui/screens/morale_texts.cpp
    h3/ui/screens/split_window.cpp
    h3/ui/screens/mage_guild.cpp
    h3/ui/screens/market_window.cpp
    h3/ui/screens/recruit_window.cpp
    h3/ui/screens/screen.cpp
    h3/ui/screens/spellbook.cpp
    h3/ui/screens/tavern.cpp
)
# The town screen itself and its last windows (src/h3/ui/screens).
target_sources(h3core PRIVATE
    h3/ui/screens/blacksmith.cpp
    h3/ui/screens/buy_build.cpp
    h3/ui/screens/view_army.cpp
    h3/ui/screens/skeleton_window.cpp
    h3/ui/screens/scenario_info.cpp
    h3/ui/screens/thieves_guild.cpp
    h3/ui/screens/town_screen.cpp
)
# The human player's windows of the adventure map's visits (src/h3/ui/screens).
target_sources(h3core PRIVATE
    h3/ui/screens/visit_windows.cpp
    h3/ui/screens/garrison_window.cpp
    h3/ui/screens/hill_fort.cpp
    h3/ui/screens/university_window.cpp
    h3/ui/screens/sacrifice_window.cpp
    h3/ui/screens/puzzle_window.cpp
    h3/ui/screens/quick_views.cpp
    h3/ui/screens/overview.cpp
    h3/ui/screens/map_pick.cpp
    h3/ui/screens/adventure_options.cpp
    h3/ui/screens/level_up.cpp
    h3/ui/screens/system_options.cpp
    h3/ui/screens/quest_log.cpp
    h3/ui/screens/view_world.cpp
)
# The integration: the one game state over the subsystems' models, the headless game loop (src/h3/play).
target_sources(h3core PRIVATE
    h3/play/ai_turn.cpp
    h3/play/game_calls.cpp
    h3/play/game_state.cpp
    h3/play/headless.cpp
    h3/play/next_player.cpp
    h3/play/human_cheat.cpp
    h3/play/human_turn.cpp
)
# The main menu and the lobby (src/h3/ui/menu).
target_sources(h3core PRIVATE
    h3/ui/menu/main_menu.cpp
    h3/ui/menu/lobby.cpp
    h3/ui/menu/lobby_net.cpp
    h3/ui/menu/progress_bar.cpp
    h3/ui/executive.cpp
    h3/ui/menu/lobby_popups.cpp
    h3/ui/menu/high_scores.cpp
    h3/ui/menu/multiplayer_window.cpp
    h3/ui/menu/campaign_window.cpp
    h3/ui/menu/campaign_brief.cpp
    h3/ui/menu/custom_campaign.cpp
    h3/ui/menu/map_text_play.cpp
)
# The game itself on our code (src/app): the platform layer (the window, the 16-bit surface's output, the input), the
# hosts of the ported subsystems and oldmain's loop. Windows only.
# h3app: everything but main (the end-to-end test links it and runs the game headless in its own process).
if(WIN32)
    # The control API (docs/architecture-plan.md 3.7, re/notes/mcp-control.md): JSON, the method table and dispatcher,
    # the screenshot files, the MCP protocol core and the named pipe. h3app serves it (--control), h3_mcp publishes it
    # as an MCP server, h3_unit tests it.
    add_library(h3control STATIC
        app/control/json.cpp
        app/control/api.cpp
        app/control/image_file.cpp
        app/control/mcp.cpp
        app/control/pipe.cpp
    )
    target_include_directories(h3control PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    add_executable(h3_mcp
        app/control/mcp_main.cpp
    )
    target_link_libraries(h3_mcp PRIVATE h3control)
    add_library(h3app STATIC
        app/app.cpp
        app/app_menu.cpp
        app/platform.cpp
        app/gpu_layout.cpp
        app/gpu_output.cpp
        app/game_data.cpp
        app/oldmain.cpp
        app/new_game.cpp
        app/campaign.cpp
        app/adventure.cpp
        app/combat.cpp
        app/net.cpp
        app/net_lobby.cpp
        app/av.cpp
        app/av_dlls.cpp
        app/win_wrappers.cpp
        app/control/game_control.cpp
        app/texts.cpp
        app/mods.cpp
    )
    target_link_libraries(h3app PUBLIC h3core h3control winmm version)
    target_include_directories(h3app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    add_executable(h3_game
        app/main.cpp
    )
    target_link_libraries(h3_game PRIVATE h3app)
    # The mod version's texts (h3/content/text.h): lang\ goes next to h3_game.exe.
    add_custom_command(TARGET h3_game POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/lang $<TARGET_FILE_DIR:h3_game>/lang)
    target_include_directories(h3_game PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    # A portable build (to give away) keeps no path of the build machine: the game is found next to h3_game.exe.
    option(H3_GAME_PORTABLE "h3_game without the build machine's game and reference exe paths" OFF)
    if(H3_GAME_PORTABLE)
        target_compile_definitions(h3_game PRIVATE H3_GAME_PORTABLE=1)
    else()
        # The language files of the source tree, when none lie next to the exe (app/texts.h).
        target_compile_definitions(h3app PRIVATE H3_SOURCE_LANG_DIR="${CMAKE_SOURCE_DIR}/lang")
        target_compile_definitions(h3_game PRIVATE H3_ORIGINAL_DIR="${H3_ORIGINAL_DIR}"
            H3_GOG_EXE="${CMAKE_SOURCE_DIR}/Reference/GOG_Complete/Heroes3_GOG_Complete.exe")
    endif()
endif()
# Strict files (docs/coding-style.md): new and refactored files compile with warnings as errors; the list grows file
# by file until it covers the code.
include(${CMAKE_CURRENT_SOURCE_DIR}/strict_sources.cmake)
if(MSVC AND H3_STRICT_SOURCES)
    set_source_files_properties(${H3_STRICT_SOURCES} PROPERTIES COMPILE_OPTIONS /WX)
endif()

if(WIN32 AND MSVC)
    # A map file: a crash's module offset names the function.
    target_link_options(h3_game PRIVATE "/MAP:$<TARGET_FILE_DIR:h3_game>/h3_game.map")
endif()

# The combat screen: the battlefield's drawing, animations and the combat window (src/h3/ui/combat).
target_sources(h3core PRIVATE
    h3/ui/combat/combat_screen.cpp
    h3/ui/combat/combat_window.cpp
    h3/ui/combat/spell_hints.cpp
    h3/ui/combat/combat_results.cpp
    h3/ui/combat/combat_options.cpp
    h3/ui/combat/combat_spells.cpp
    h3/ui/combat/combat_bolts.cpp
    h3/ui/combat/combat_sequences.cpp
    h3/ui/combat/combat_missiles.cpp
    h3/ui/combat/combat_view.cpp
    h3/ui/combat/combat_manager.cpp
)
