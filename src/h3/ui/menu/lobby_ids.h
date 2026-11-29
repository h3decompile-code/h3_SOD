#pragma once
// The new / load / save game window's widget ids (TSingleSelectionWindow; homm3-decomp singleselectionwindow.h
// ESingleSelectionWidgetId, the random map panel's ids from the constructor CreateRandomMapOptionWidgets ports).
// Included only by lobby.cpp (its names carry the kLobby prefix so they never meet another window's).
#include <cstdint>

namespace h3::ui::menu {

constexpr int kLobbyDifficultyFirst = 107, kLobbyDifficultyLast = 111;  // easy .. impossible
constexpr int kLobbyScenarioOptions = 128;    // "Show available scenarios"
constexpr int kLobbyAdvancedOptions = 129;    // "Show advanced options"
constexpr int kLobbyRandomMapOptions = 130;   // "Random map"
constexpr int kLobbyChatToggle = 131;
constexpr int kLobbyAllyFlagFirst = 112, kLobbyEnemyFlagFirst = 120;  // the team alignment row's flags (8 each)
// The scenario list's size filter buttons and its rows.
constexpr int kLobbySizeFilterSmall = 137, kLobbySizeFilterMedium = 138, kLobbySizeFilterLarge = 139,
              kLobbySizeFilterXLarge = 140, kLobbySizeFilterAll = 141;
constexpr int kLobbyFileRowFirst = 142, kLobbyFileRowLast = 159;
constexpr int kLobbyBegin = 186, kLobbyBack = 188;
// The list's sort buttons (players, size, version, name, victory, loss).
constexpr int kLobbySortPlayers = 190, kLobbySortSize = 191, kLobbySortVersion = 192, kLobbySortName = 193,
              kLobbySortVictory = 194, kLobbySortLoss = 195;
// The advanced options' eight player rows: one id per row from each first id.
constexpr int kLobbyPlayerTypeFirst = 199;  // "Human" / "Computer"
constexpr int kLobbyHandicapFirst = 207, kLobbyHandicapLast = 214;
constexpr int kLobbyTownPrevFirst = 215, kLobbyTownNextFirst = 223, kLobbyTownNextLast = 230;
constexpr int kLobbyHeroPrevFirst = 231, kLobbyHeroNextFirst = 239, kLobbyHeroNextLast = 246;
constexpr int kLobbyBonusPrevFirst = 247, kLobbyBonusNextFirst = 255, kLobbyBonusNextLast = 262;
constexpr int kLobbyPlayerPosFirst = 263, kLobbyPlayerPosLast = 270;  // the colour flag buttons
constexpr int kLobbyGenerateRandomMap = 279;
// The random map panel (randomMapOptions[0..7]): a label, then the row's buttons; "random" is a row's last button.
constexpr int kLobbyRmgSizeLabel = 280;
constexpr int kLobbyRmgSizeSmall = 281, kLobbyRmgSizeMedium = 282, kLobbyRmgSizeLarge = 283, kLobbyRmgSizeXLarge = 284;
constexpr int kLobbyRmgTwoLevels = 285;
constexpr int kLobbyRmgPlayersLabel = 286, kLobbyRmgPlayersFirst = 287, kLobbyRmgPlayersRandom = 295;  // 1..8
constexpr int kLobbyRmgTeamsLabel = 296, kLobbyRmgTeamsFirst = 297, kLobbyRmgTeamsRandom = 305;        // 0..7
constexpr int kLobbyRmgComputersLabel = 306, kLobbyRmgComputersFirst = 307, kLobbyRmgComputersRandom = 315;  // 0..7
constexpr int kLobbyRmgComputerTeamsLabel = 316, kLobbyRmgComputerTeamsFirst = 317,
              kLobbyRmgComputerTeamsRandom = 324;  // 0..6
constexpr int kLobbyRmgWaterLabel = 325, kLobbyRmgWaterFirst = 326, kLobbyRmgWaterRandom = 329;  // none, normal, islands
constexpr int kLobbyRmgMonstersLabel = 330, kLobbyRmgMonstersFirst = 331, kLobbyRmgMonstersRandom = 334;  // weak .. strong
constexpr int kLobbyRmgShowMaps = 335;  // the generated maps' list toggle
constexpr int kLobbyNameFirst = 345, kLobbyNameLast = 352;          // the players' names
constexpr int kLobbyNameEditFirst = 353;                            // the single player's name entries
constexpr int kLobbyHeroDetailFirst = 362, kLobbyHeroDetailLast = 369;  // right-click hotspots over the portraits
constexpr int kLobbyTownDetailFirst = 370, kLobbyTownDetailLast = 377;
constexpr int kLobbyBonusDetailFirst = 378, kLobbyBonusDetailLast = 385;
constexpr int kLobbyTeamAlignment = 387;

// The map sizes (map side in cells) the size buttons pick.
constexpr int kLobbyMapSmall = 36, kLobbyMapMedium = 72, kLobbyMapLarge = 108, kLobbyMapXLarge = 144;

}  // namespace h3::ui::menu
