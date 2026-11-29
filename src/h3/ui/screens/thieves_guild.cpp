#include "h3/ui/screens/thieves_guild.h"

#include <cstdio>
#include <string>

#include "h3/map/player_record.h"
#include "h3/adv/ai_equip.h"
#include "h3/adv/economy.h"
#include "h3/core/crt.h"
#include "h3/game/hero_skills.h"
#include "h3/game/town_data.h"
#include "h3/town/recruit.h"
#include "h3/ui/screens/hero_screen.h"

namespace h3::ui::screens {

namespace {
using namespace thieves_guild_ids;  // kTavern, kCastle, kBrotherhood, the resources, the categories (.h)
// genrltxt.txt lines.
constexpr int kTextPrimaryAbbreviations = 185, kTextExit = 601;
constexpr int kArrayStatDesc = 0, kArrayPersonality = 13;
// g_playerFlagSprites 0x68a2d4.
const char* const kFlagSprites[8] = {"PRRed.pcx",    "PRBlue.pcx",   "PRTan.pcx",  "PRGreen.pcx",
                                     "PROrange.pcx", "PRPurple.pcx", "PRTeal.pcx", "PRRose.pcx"};
// setupThievesGuild's flag offsets in a rank cell by the size of the tie group.
constexpr int kFlagX[8][8] = {{18, 0, 0, 0, 0, 0, 0, 0},   {12, 24, 0, 0, 0, 0, 0, 0},  {6, 18, 30, 0, 0, 0, 0, 0},
                              {0, 12, 24, 36, 0, 0, 0, 0}, {0, 12, 24, 36, 18, 0, 0, 0}, {0, 12, 24, 36, 18, 30, 0, 0},
                              {0, 12, 24, 36, 6, 18, 30, 0}, {0, 12, 24, 36, 6, 18, 30, 42}};
constexpr int kFlagY[8][8] = {{1, 0, 0, 0, 0, 0, 0, 0}, {1, 1, 0, 0, 0, 0, 0, 0}, {1, 1, 1, 0, 0, 0, 0, 0},
                              {1, 1, 1, 1, 0, 0, 0, 0}, {1, 1, 1, 1, 5, 0, 0, 0}, {1, 1, 1, 1, 5, 5, 0, 0},
                              {1, 1, 1, 1, 5, 5, 5, 0}, {1, 1, 1, 1, 5, 5, 5, 5}};

// armyGroup::getAIValue (the sum wraps as the original's long).
int32_t ArmyAiValue(const ScreenWorld& w, const int32_t* types, const int32_t* counts) {
    uint32_t v = 0;
    for (int i = 0; i < game::kArmySlotCount; ++i)
        if (types[i] != -1) v += uint32_t((*w.heroTables->creatures)[size_t(types[i])].aiValue) * uint32_t(counts[i]);
    return int32_t(v);
}

// aiApproximateStrength GOG 0x427650 (hero): the army's AI value times hero::getCombatValueModifier (floats),
// truncated.
int32_t HeroStrength(const ScreenWorld& w, const game::HeroState& h) {
    const int32_t value = ArmyAiValue(w, h.armyTypes, h.armyCounts);
    return Ftol(double(float(value)) * double(adv::CombatValueModifier(h)));
}

game::HeroState& HeroAt(const ScreenWorld& w, int id) { return w.game->heroes[size_t(id)]; }

// playerData::m_heroes[k] / m_townIds[k], read unchecked up to the record's count: a hacked count reads the record's
// next fields (map::PlayerHeroAt / PlayerTownAt, player_record.h). nullopt: refused - an unknown slot, or an id the
// original's getHero / getTown turns into NULL (-1: a crash) or a record past the arrays.
std::optional<int32_t> ListHero(const ScreenWorld& w, int player, int k) {
    const std::optional<int32_t> id = map::PlayerHeroAt(w.game->players[size_t(player)].heroes, player, k);
    if (!id || *id < 0 || size_t(*id) >= w.game->heroes.size()) return std::nullopt;
    return id;
}
std::optional<int32_t> ListTown(const ScreenWorld& w, int player, int k) {
    const std::optional<int8_t> id = map::PlayerTownAt(w.game->playerTowns[size_t(player)].towns, player, k);
    if (!id || *id < 0 || size_t(*id) >= w.game->towns.size()) return std::nullopt;
    return int32_t(*id);
}

void Send(Window& win, int codeX, int codeY, int extra, const char* text = nullptr) {
    Message m;
    m.id = kMsgWidget;
    m.codeX = codeX;
    m.codeY = codeY;
    m.extra = extra;
    m.text = text;
    win.BroadcastMessage(m);
}
}  // namespace

int32_t AiApproximateStrength(const ScreenWorld& w, const game::HeroState& h) { return HeroStrength(w, h); }

int NumThievesGuilds(const ScreenWorld& w, int player) {
    int count = 0;
    const map::PlayerState& p = w.game->players[size_t(player)];
    for (int i = 0; i < p.townCount; ++i) {
        const std::optional<int32_t> id = ListTown(w, player, i);
        if (!id) {
            w.Refuse(__LINE__);
            break;
        }
        const game::TownState& t = w.game->towns[size_t(*id)];
        if ((t.built & game::BuildingBit(kTavern)) || (t.type == kCastle && (t.built & game::BuildingBit(kBrotherhood))))
            ++count;
    }
    return count;
}

bool CategoryStats(const ScreenWorld& w, int category, std::array<int32_t, game::kPlayerCount>& value, std::array<int8_t, game::kPlayerCount>& index) {
    map::NewMapGame& g = *w.game;
    for (int i = 0; i < int8_t(g.playerCount); ++i) {
        index[size_t(i)] = int8_t(i);
        if (g.isDead[size_t(i)]) {
            value[size_t(i)] = -1;
            continue;
        }
        const map::PlayerState& p = g.players[size_t(i)];
        switch (category) {
        case kCatTowns: {
            int32_t total = 0;
            for (const game::TownState& t : g.towns) total += t.owner == i;
            value[size_t(i)] = total;
            break;
        }
        case kCatHeroes: value[size_t(i)] = p.heroCount; break;
        case kCatGold: value[size_t(i)] = p.resources[kGold]; break;
        case kCatWoodOre: value[size_t(i)] = int32_t(uint32_t(p.resources[kOre]) + uint32_t(p.resources[kWood])); break;
        case kCatRareResources:
            value[size_t(i)] = int32_t(uint32_t(p.resources[kGems]) + uint32_t(p.resources[kCrystal]) + uint32_t(p.resources[kSulfur]) +
                                       uint32_t(p.resources[kMercury]));
            break;
        case kCatObelisks: {
            int32_t found = 0;
            for (uint8_t flags : g.visits.obelisks) found += (flags & (1 << i)) != 0;
            value[size_t(i)] = found;
            break;
        }
        case kCatArtifacts: {
            uint32_t total = 0;
            for (int h = 0; h < p.heroCount; ++h) {
                const std::optional<int32_t> id = ListHero(w, i, h);
                if (!id) return false;
                const game::HeroState& hero = HeroAt(w, *id);
                total += uint32_t(game::BackpackArtifactCount(hero, true) + game::EquippedArtifactCount(hero, true));
            }
            value[size_t(i)] = int32_t(total);
            break;
        }
        case kCatStrength: {
            uint32_t strength = 0;
            for (int h = 0; h < p.heroCount; ++h) {
                const std::optional<int32_t> id = ListHero(w, i, h);
                if (!id) return false;
                strength += uint32_t(HeroStrength(w, HeroAt(w, *id)));
            }
            for (int t = 0; t < p.townCount; ++t) {
                const std::optional<int32_t> id = ListTown(w, i, t);
                if (!id) return false;
                game::TownState& town = g.towns[size_t(*id)];
                const std::optional<town::ArmyRef> army = town::TownArmy(g, town);
                if (!army) return false;
                bool guarded = town.visitingHero >= 0;
                for (int k = 0; k < game::kArmySlotCount && !guarded; ++k) guarded = army->types[k] != -1;
                if (guarded) strength += uint32_t(ArmyAiValue(w, army->types, army->counts));
            }
            value[size_t(i)] = int32_t(strength);
            break;
        }
        case kCatIncome: {
            adv::EconomyContext ec = adv::EconomyOf(g, w.heroTables->specialties);
            const std::optional<int32_t> gold = adv::ComputeDailyGold(i, true, ec);
            if (!gold) return false;
            value[size_t(i)] = *gold;
            break;
        }
        }
    }
    return true;
}

void SortStats(const ScreenWorld& w, std::array<int32_t, game::kPlayerCount>& value, std::array<int8_t, game::kPlayerCount>& index) {
    const int n = int8_t(w.game->playerCount);
    for (int i = 0; i < n - 1; ++i)
        for (int j = i + 1; j < n; ++j)
            if (value[size_t(j)] > value[size_t(i)]) {
                std::swap(value[size_t(i)], value[size_t(j)]);
                std::swap(index[size_t(i)], index[size_t(j)]);
            }
}

ThievesGuildWindow::ThievesGuildWindow(ScreenWorld& w, int numGuilds) : AdvPopup(w, 0, 0, 800, 600, 2) {
    Ui& u = *w.ui;
    BitmapBorder* back = Own(std::make_unique<BitmapBorder>(u, 0, 0, 800, 600, 0, "TPRank.pcx", 0x800));
    back->SetPlayerColors(w.localPlayer);
    for (int k = 0; k < 7; ++k)
        Own(std::make_unique<IconWidget>(u, 317 + 66 * k, 7, 66, 540, kStrip0 + k, "PRStrips.def", k, 0, false, 0,
                                         IconWidget::kPlain));
    for (int k = 0; k < game::kPlayerCount; ++k)
        Own(std::make_unique<BitmapBorder>(u, 253 + 66 * k, 334, 62, 109, kFlag0 + k, "PRRed.pcx", 0x800));
    for (int k = 0; k < game::kPlayerCount; ++k)
        Own(std::make_unique<TextWidget>(u, 253 + 66 * k, 12, 62, 30, nullptr, "bigfont.fnt", 7, kHeading0 + k, 1, 0, 8));
    static const int kRowY[9] = {42, 74, 106, 138, 170, 202, 234, 266, 299};
    for (int k = 0; k < 9; ++k)
        Own(std::make_unique<TextWidget>(u, 26, kRowY[k], 224, 30, nullptr, "medfont.fnt", 7, 604 + k, 1, 0, 8));
    static const int kLowY[3] = {392, 450, 500};
    for (int k = 0; k < 3; ++k)
        Own(std::make_unique<TextWidget>(u, 26, kLowY[k], 224, 30, nullptr, "medfont.fnt", 7, 620 + k, 1, 0, 8));
    Own(std::make_unique<BitmapBorder>(u, 9, 556, 734, 18, kStatusBorder, "TStatBar.pcx", 0x800));
    Own(std::make_unique<TextWidget>(u, 9, 556, 734, 18, nullptr, "smalfont.fnt", 1, kStatusText, 1, 0, 8));
    Button* exit = Own(std::make_unique<Button>(u, 747, 556, 48, 40, kExit, "TPMage1.def", 0, 1, true, 28, 2));
    exit->SetHotkey(1);
    for (Widget* wd : widgets) AddWidget(wd, -1);
    SetWinText(w, *this, 14);
    SetupThievesGuild(numGuilds);
}

void ThievesGuildWindow::SetupThievesGuild(int thievesGuilds) {
    ScreenWorld& w = world;
    Ui& u = *w.ui;
    map::NewMapGame& g = *w.game;
    const game::GameTexts& tx = w.db->texts;
    const int gamePos = w.localPlayer;
    if (thievesGuilds == -1) thievesGuilds = NumThievesGuilds(w, gamePos);
    int numCategories;
    if (thievesGuilds >= 5)
        numCategories = 9;
    else if (thievesGuilds == 4)
        numCategories = 8;
    else if (thievesGuilds == 3)
        numCategories = 6;
    else
        numCategories = thievesGuilds == 2 ? 4 : 2;
    int numDisabled = 0;
    for (int k = 0; k < game::kPlayerCount; ++k) numDisabled += g.isDead[size_t(k)] != 0;
    for (int k = 7 - numDisabled; k < 7; ++k) Send(*this, kCmdClearStatus, kStrip0 + k, kStDrawn);
    for (int k = game::kPlayerCount - numDisabled; k < game::kPlayerCount; ++k) {
        Send(*this, kCmdClearStatus, kHeading0 + k, kStDrawn);
        Send(*this, kCmdClearStatus, kFlag0 + k, kStDrawn);
    }
    const int numPlayers = int8_t(g.playerCount);
    std::array<int32_t, game::kPlayerCount> value{};
    std::array<int8_t, game::kPlayerCount> index{};
    for (int category = 0; category < numCategories; ++category) {
        if (!CategoryStats(w, category, value, index)) {
            w.Refuse(__LINE__);
            return;
        }
        SortStats(w, value, index);
        int start = 0, last = 0;
        for (int column = 0; column < 8; ++column) {
            if (start == numPlayers - numDisabled) break;
            int group = 1;
            while (last + 1 < numPlayers && value[size_t(last + 1)] == value[size_t(last)] &&
                   !g.isDead[size_t(index[size_t(last + 1)])]) {
                ++group;
                ++last;
            }
            const int x = 0x103 + 66 * column;
            for (int m = start; m <= last; ++m) {
                IconWidget* flag = Own(std::make_unique<IconWidget>(u, kFlagX[group - 1][m - start] + x,
                                                                    kFlagY[group - 1][m - start] + 32 * category + 0x28,
                                                                    0xf, 0x14, -1, "itgflags.def", index[size_t(m)], 0,
                                                                    false, 0, IconWidget::kPlain));
                AddWidget(flag, -1);
            }
            ++last;
            start = last;
        }
    }
    int playerIndex = 0;
    for (int column = 0; column < 8; ++column) {
        int who = playerIndex;
        while (who < 8 && g.isDead[size_t(who)]) ++who;
        if (who == 8) break;
        playerIndex = who;
        owners[size_t(column)] = who;
        w.G(kFlagSprites[who]);
        Send(*this, kCmdSetImage, kFlag0 + column, 0, w.gText.c_str());
        const map::PlayerState& p = g.players[size_t(who)];
        int bestHero = -1;
        if (thievesGuilds >= 1) {
            int32_t bestStrength = 0;
            for (int k = 0; k < p.heroCount; ++k) {
                // A -1 in the player's hero list (a hacked save): the original's getHero gives NULL and
                // aiApproximateStrength reads through it (GOG 0x5de09d): a crash, refused. Past 8 (a hacked count)
                // the record's next fields (ListHero).
                const std::optional<int32_t> id = ListHero(w, who, k);
                if (!id) {
                    w.Refuse(__LINE__);
                    return;
                }
                const int32_t strength = HeroStrength(w, HeroAt(w, *id));
                if (strength > bestStrength) {
                    bestStrength = strength;
                    bestHero = *id;
                }
            }
            if (bestHero != -1) {
                heroOf[size_t(column)] = HeroAt(w, bestHero).id;
                // A hero record whose id is -1: getHero(-1) is NULL and its portrait read faults (GOG 0x5de0f9).
                if (heroOf[size_t(column)] < 0) {
                    w.Refuse(__LINE__);
                    return;
                }
                const game::HeroState& portrait = HeroAt(w, heroOf[size_t(column)]);
                AddWidget(Own(std::make_unique<BitmapBorder>(
                              u, 66 * column + 0x104, 0x168, 0x30, 0x20, kHero0 + column,
                              w.Portrait(portrait.picture, false), 0x800)),
                          -1);
            }
            if (thievesGuilds >= 2) {
                if (bestHero != -1) {
                    const game::HeroState& h = HeroAt(w, bestHero);
                    AddWidget(Own(std::make_unique<TextWidget>(u, 66 * column + 0x102, 0x18c, 0x35, 0x2c,
                                                               w.General(kTextPrimaryAbbreviations), "tiny.fnt", 1,
                                                               -1, 0, 0, 8)),
                              -1);
                    static const int kSkillY[4] = {0x18c, 0x197, 0x1a2, 0x1ad};
                    static const int kSkillId[4] = {kRankA0, kRankB0, kRankC0, 30};
                    for (int s = 0; s < 4; ++s) {
                        w.G(std::to_string(PrimarySkill(h, s)));
                        AddWidget(Own(std::make_unique<TextWidget>(u, 66 * column + 0x102, kSkillY[s], 0x35, 0x14,
                                                                   w.gText.c_str(), "tiny.fnt", 1, column + kSkillId[s],
                                                                   2, 0, 8)),
                                  -1);
                    }
                }
                if (thievesGuilds >= 3) {
                    if (p.aiType < 0 || p.aiType > 3) {
                        w.Refuse(__LINE__);
                        return;
                    }
                    w.G(ArrayText(tx, kArrayPersonality, p.aiType));
                    AddWidget(Own(std::make_unique<TextWidget>(u, 66 * column + 0xfb, 0x1c4, 0x42, 0x14, w.gText.c_str(),
                                                               "smalfont.fnt", 1, -1, 1, 0, 8)),
                              -1);
                    if (thievesGuilds >= 4) {
                        int bestCreature = -1, bestValue = 0;
                        const auto& cr = *w.heroTables->creatures;
                        auto scan = [&](const int32_t* types, const int32_t* counts) {
                            for (int slot = 0; slot < 7; ++slot) {
                                if (types[slot] != -1 && counts[slot] > 0 && cr[size_t(types[slot])].aiValue > bestValue) {
                                    bestCreature = types[slot];
                                    bestValue = cr[size_t(types[slot])].aiValue;
                                    std::copy(types, types + game::kArmySlotCount, creatureArmy[size_t(column)].begin());
                                    std::copy(counts, counts + game::kArmySlotCount, creatureArmy[size_t(column)].begin() + game::kArmySlotCount);
                                    creatureSlot[size_t(column)] = slot;
                                }
                            }
                        };
                        for (int k = 0; k < p.townCount; ++k) {
                            // A -1 in the player's town list: the original's town pointer is NULL and its army
                            // read faults (GOG 0x5de9ca): refused.
                            const std::optional<int32_t> id = ListTown(w, who, k);  // past 48: the record
                            if (!id) {
                                w.Refuse(__LINE__);
                                return;
                            }
                            game::TownState& t = g.towns[size_t(*id)];
                            const std::optional<town::ArmyRef> army = town::TownArmy(g, t);
                            if (!army) {
                                w.Refuse(__LINE__);
                                return;
                            }
                            scan(army->types, army->counts);
                        }
                        for (int k = 0; k < p.heroCount; ++k) {
                            // GOG 0x5deb0f: getHero(-1) read through: refused; past 8 the record (ListHero).
                            const std::optional<int32_t> id = ListHero(w, who, k);
                            if (!id) {
                                w.Refuse(__LINE__);
                                return;
                            }
                            const game::HeroState& h = HeroAt(w, *id);
                            scan(h.armyTypes, h.armyCounts);
                        }
                        if (bestCreature != -1)
                            AddWidget(Own(std::make_unique<IconWidget>(u, 66 * column + 0xff, 0x1de, 0x3a, 0x40,
                                                                       kCreature0 + column, "twcrport.def",
                                                                       bestCreature + 2, 2, false, 0,
                                                                       IconWidget::kCentered)),
                                      -1);
                    }
                }
            }
        }
        ++playerIndex;
    }
    bank = std::make_unique<ResourceDisplay>(w, this, true);
    bank->Update(false, false);
}

void ThievesGuildWindow::SetRolloverText(int codeY) {
    const game::GameTexts& tx = world.db->texts;
    std::string text;
    if (codeY >= kHero0 && codeY < kHero0 + game::kPlayerCount)
        text = world.game->heroes[size_t(heroOf[size_t(codeY - kHero0)])].name;
    else if (codeY >= kCreature0 && codeY < kCreature0 + game::kPlayerCount)
        text = ArmyName(world, creatureArmy[size_t(codeY - kCreature0)][size_t(creatureSlot[size_t(codeY - kCreature0)])], 2);
    else if (codeY >= kRankA0 && codeY < kRankA0 + 8)
        text = TextLine(tx, game::TextFileId::PrimaryStatNames, 0);
    else if (codeY >= kRankB0 && codeY < kRankB0 + 8)
        text = TextLine(tx, game::TextFileId::PrimaryStatNames, 1);
    else if (codeY >= kRankC0 && codeY < kRankC0 + 8)
        text = TextLine(tx, game::TextFileId::PrimaryStatNames, 2);
    else if (codeY >= kRankD0 && codeY < kRankD0 + 8)
        text = TextLine(tx, game::TextFileId::PrimaryStatNames, 3);
    else if (codeY == kExit)
        text = world.General(kTextExit);
    world.G(text);
    Send(*this, kCmdSetText, kStatusText, 0, world.gText.c_str());
    DrawWindow(false, kStatusBorder, kStatusText);
    ui.wm->UpdateScreen(x + 8, y + 0x22c, 0x2e0, 0x12);
}

int ThievesGuildWindow::WindowHandler(Message& msg) {
    const int result = AdvPopup::WindowHandler(msg);
    if (result) return result;
    if (msg.id == kMsgWidget) {
        if (msg.codeX != kEvRightSelect) return 1;
        const int code = msg.codeY;
        const game::GameTexts& tx = world.db->texts;
        auto stat = [&](int k) {
            NormalDialogArgs a;
            a.text = ArrayText(tx, kArrayStatDesc, k);
            a.type = 4;
            world.host->NormalDialog(a);
        };
        if (code <= 37) {
            if (code >= 30)
                stat(3);
            else if (code >= kRankA0 && code < kRankA0 + 8)
                stat(0);
            else if (code >= kRankB0 && code < kRankB0 + 8)
                stat(1);
            else if (code >= kRankC0 && code < kRankC0 + 8)
                stat(2);
        } else if (code >= kHero0 && code < kHero0 + game::kPlayerCount) {
            if (world.localPlayer == owners[size_t(code - kHero0)])
                world.host->HeroView(heroOf[size_t(code - kHero0)], 1, 0, true);
        } else if (code >= kCreature0 && code < kCreature0 + game::kPlayerCount) {
            const int player = code - kCreature0;
            if (world.localPlayer == owners[size_t(player)])
                world.host->ViewArmyOf({creatureArmy[size_t(player)].data(), creatureArmy[size_t(player)].data() + game::kArmySlotCount},
                                       creatureSlot[size_t(player)], -1, -1, 0x77, 0x14, false, true);
        }
    } else if (msg.id == kMsgMouseMove) {
        ui.wm->ConvertToHover(msg);
        if (msg.codeY != ui.wm->lastHover) {
            ui.wm->lastHover = msg.codeY;
            SetRolloverText(msg.codeY);
        }
    }
    return 1;
}

void RunThievesGuild(ScreenWorld& world, int numGuilds) {
    ThievesGuildWindow window(world, numGuilds);
    if (world.refused) return;
    window.DoModal(false);
}

}  // namespace h3::ui::screens
