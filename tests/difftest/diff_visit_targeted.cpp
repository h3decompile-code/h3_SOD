// Targeted object-visit generators (q7-adv-gen, re/tasks/adventure.md ADV-G*): each test runs the visit stand of
// diff_object_visit.cpp (Diff_ObjectVisits_Crafted's loop) with a vt::Target (visit_targets.h) whose Craft sets the
// case right before the visit: the cell's data, the visitor's fields, the player, the date. The image's dispatchEvent
// runs next to ours and the dialogs, samples, visit flags, host effects and the whole game state are compared; each
// target tallies the arms its cases meant to reach and fails when a required arm was never drawn.
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>
#include <algorithm>
#include <cstring>
#include <memory>
#include <random>
#include <string>

#include "difftest/h3m_objects_stand.h"
#include "difftest/newmap_stand.h"
#include "difftest/ref_image.h"
#include "difftest/visit_targets.h"
#include "h3/adv/adv_ids.h"
#include "h3/adv/new_day.h"
#include "h3/adv/object_visit.h"
#include "h3/core/random.h"
#include "h3/game/artifacts.h"
#include "h3/game/hero_state.h"
#include "h3/game/victory.h"
#include "h3/mod/sodsp_fusion.h"
#include "h3/map/h3m_scenario.h"
#include "h3/play/game_state.h"
#include "test.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

void RunTargetedVisits(vt::Target& t);

namespace {

using h3::game::HeroState;
namespace o = h3::adv::object;
namespace hf = h3::adv::hero_flag;

constexpr int kWisdom = 7;
constexpr int kSpellbookSlot = 17;
constexpr int32_t kSpellbook = 0;

// A spell's level (SPTRAITS.TXT, the game's table).
int SpellLevelOf(const vt::Case& c, int32_t spell) { return (*c.tables.spells)[size_t(spell)].level; }

void SetSpellbook(HeroState& h, bool on) { h.bodyArtifacts[kSpellbookSlot] = {on ? kSpellbook : -1, -1}; }

// ADV-G03: doEventShrine 0x4a5610 (the three levels, 88..90): the spell of the cell's signed bits 13..22 (each level's
// spells, the creature abilities 70..80, -1, -512, 127, 511), Wisdom 0..3 around the level boundary, spellbook y/n,
// known y/n, human / AI.
vt::Target ShrineTarget() {
    vt::Target t;
    t.name = "ADV-G03 shrines";
    t.seed = 0x4a5610;
    t.types = {88, 89, 90};
    t.craft = [](vt::Case& c) {
        std::mt19937& r = c.r;
        int32_t spell;
        const uint32_t k = r() % 16;
        if (k < 11) {
            spell = int32_t(r() % 70);
        } else if (k < 13) {
            spell = 70 + int32_t(r() % 11);
        } else {
            static const int32_t kOdd[] = {-1, -512, 127, 511, 140, 200};
            spell = kOdd[r() % 6];
        }
        c.cell.setup = (c.cell.setup & ~(0x3ffu << 13)) | (uint32_t(spell) & 0x3ffu) << 13;
        HeroState& h = c.hero;
        const bool book = r() % 4 != 0;
        SetSpellbook(h, book);
        // Wisdom at the boundary: level - 2 - {1, 0, -1} (clamped to 0..3), or any.
        int wisdom = int(r() % 4);
        if (spell >= 0 && spell < 70 && r() % 2) wisdom = std::max(0, std::min(3, SpellLevelOf(c, spell) - 2 - 1 + int(r() % 3)));
        h.secSkill[kWisdom] = int8_t(wisdom);
        bool known = false;
        if (spell >= 0 && spell < 70) {
            known = r() % 3 == 0;
            h.learnedSpells[spell] = known;
            if (known) h.availableSpells[spell] = 1;
        }
        if (spell < 0 || spell > 69) vt::Tally(spell >= 70 && spell <= 80 ? "spell 70..80" : "spell past the traits");
        else if (known) vt::Tally("known");
        else if (!book) vt::Tally("no spellbook");
        else if (SpellLevelOf(c, spell) > wisdom + 2) vt::Tally("wisdom too low");
        else vt::Tally(std::string("learned (level ") + char('0' + SpellLevelOf(c, spell)) + ")");
        if (c.human) vt::Tally("human");
    };
    t.required = {"known", "no spellbook", "wisdom too low", "learned (level 1)", "learned (level 5)", "spell 70..80",
                  "human"};
    return t;
}

// ADV-G08: the day and visit-state sweeps. Idol of Fortune (doEventIdol 0x4a12f0): day 1..7 x its flags {none, 0x10,
// 0x2000000, both}; Fountain of Fortune (doEventFountain 0x4a2480): the luck field (signed bits 13..16) -8..7 x the
// fountain flags {none, 0x20, 0x8000000, 0x10000000, 0x20000000, 0x38000000}; Library of Enlightenment
// (doEventLibrary 0x4a3280): level + 2 * Diplomacy 8..11 x the visited bit; Magic Spring (doEventMagicSpring
// 0x4a3590): full / empty x mana at twice the maximum -1 / 0 / +1; Magic Well (doEventMagicWell 0x4a3730): the well
// flag x mana at the maximum -1 / 0 / +1; Wisdom 0..3, Knowledge 1..99. Human / AI by the stand.
vt::Target DayTarget() {
    vt::Target t;
    t.name = "ADV-G08 day and visit-state sweeps";
    t.seed = 0x4a12f0;
    t.types = {o::kIdolOfFortune, o::kFountainOfFortune, o::kLibrary, o::kMagicSpring, o::kMagicWell};
    t.craft = [](vt::Case& c) {
        std::mt19937& r = c.r;
        HeroState& h = c.hero;
        const std::string human = c.human ? " (human)" : " (AI)";
        switch (c.cell.objectType) {
        case o::kIdolOfFortune: {
            c.game.date.day = uint16_t(1 + r() % 7);
            static const uint32_t kFlags[] = {0, hf::kIdolMorale, hf::kIdolLuck, hf::kIdolMorale | hf::kIdolLuck};
            h.flags = (h.flags & ~(hf::kIdolMorale | hf::kIdolLuck)) | kFlags[r() % 4];
            h.luckBonus = int8_t(int(r() % 9) - 4);
            h.moraleBonus = int8_t(int(r() % 9) - 4);
            const bool visited = (h.flags & (hf::kIdolMorale | hf::kIdolLuck)) != 0;
            vt::Tally(visited ? "idol: visited" + human
                              : "idol: day " + std::to_string(c.game.date.day == 7 ? 7 : c.game.date.day % 2) + human);
            break;
        }
        case o::kFountainOfFortune: {
            const int32_t luck = int32_t(r() % 16) - 8;
            c.cell.setup = (c.cell.setup & ~(0xfu << 13)) | (uint32_t(luck) & 0xfu) << 13;
            static const uint32_t kAll = hf::kFountainLuckMinus1 | hf::kFountainLuck1 | hf::kFountainLuck2 | hf::kFountainLuck3;
            static const uint32_t kFlags[] = {0, hf::kFountainLuckMinus1, hf::kFountainLuck1, hf::kFountainLuck2,
                                              hf::kFountainLuck3, hf::kFountainLuck1 | hf::kFountainLuck2 | hf::kFountainLuck3};
            const uint32_t f = r() % 3 ? 0 : kFlags[1 + r() % 5];
            h.flags = (h.flags & ~kAll) | f;
            h.luckBonus = int8_t(int(r() % 9) - 4);
            if (f) vt::Tally("fountain: visited" + human);
            else if (luck < -1 || luck > 3) vt::Tally("fountain: luck past -1..3" + human);
            else vt::Tally("fountain: luck " + std::to_string(luck) + human);
            break;
        }
        case o::kLibrary: {
            const int diplomacy = int(r() % 4);
            const int sum = 8 + int(r() % 4);
            h.secSkill[4] = int8_t(diplomacy);
            h.level = int16_t(std::max(1, sum - 2 * diplomacy));
            const uint32_t bit = 1u << (c.cell.setup & 31);
            const bool visited = r() % 4 == 0;
            h.visitedObjects[6] = visited ? h.visitedObjects[6] | bit : h.visitedObjects[6] & ~bit;
            vt::Tally(visited ? "library: visited" + human
                              : h.level + 2 * diplomacy >= 10 ? "library: taught" + human : "library: too low" + human);
            break;
        }
        case o::kMagicSpring:
        case o::kMagicWell: {
            h.secSkill[7] = int8_t(r() % 4);
            h.primarySkill[3] = int8_t(1 + r() % 99);
            const std::optional<int32_t> max = h3::adv::MaxSpellPoints(h, c.tables);
            if (!max) {
                c.skip = true;
                return;
            }
            const bool spring = c.cell.objectType == o::kMagicSpring;
            const int32_t cap = spring ? *max * 2 : *max;
            const int d = int(r() % 3) - 1;
            h.spellPoints = int16_t(std::max(0, cap + d));
            if (spring) {
                const bool full = r() % 4 != 0;
                c.cell.setup = full ? c.cell.setup | 0x40u : c.cell.setup & ~0x40u;
                vt::Tally(!full ? "spring: empty" + human : "spring: mana " + std::to_string(d) + human);
            } else {
                const bool well = r() % 4 == 0;
                h.flags = well ? h.flags | hf::kWell : h.flags & ~hf::kWell;
                vt::Tally(well ? "well: visited" + human : "well: mana " + std::to_string(d) + human);
            }
            break;
        }
        default: c.skip = true; break;
        }
    };
    for (const char* who : {" (human)", " (AI)"}) {
        for (const char* a : {"idol: visited", "idol: day 0", "idol: day 1", "idol: day 7", "fountain: visited",
                              "fountain: luck past -1..3", "fountain: luck -1", "fountain: luck 0", "fountain: luck 3",
                              "library: visited", "library: taught", "library: too low", "spring: empty",
                              "spring: mana -1", "spring: mana 0", "spring: mana 1", "well: visited", "well: mana -1",
                              "well: mana 0", "well: mana 1"})
            t.required.push_back(std::string(a) + who);
    }
    return t;
}

// ADV-G09: doEventBoat 0x4a1010 and doEventAnchor 0x49e670 with the speed-cheat flag 0x1000000 set / clear (the
// stand's RandomVisitor strips it), the Admiral's Hat y/n, maxMovement {0, 1, 1500, 100000} and movement {0, max,
// max + 400, negative}; the anchor's visitor in a boat or not; human local / other / AI by the stand. The boats only
// on maps that have them (a boat cell's data indexes the boat list).
vt::Target BoatTarget() {
    vt::Target t;
    t.name = "ADV-G09 boat and anchor";
    t.seed = 0x4a1010;
    t.types = {o::kBoat, o::kAnchorPoint};
    t.retypeTo = {o::kAnchorPoint};
    t.craft = [](vt::Case& c) {
        std::mt19937& r = c.r;
        HeroState& h = c.hero;
        const bool boat = c.cell.objectType == o::kBoat;
        const bool cheat = r() % 2 == 0;
        h.flags = cheat ? h.flags | hf::kSpeedCheat : h.flags & ~hf::kSpeedCheat;
        const bool hat = r() % 2 == 0;
        h.bodyArtifacts[0] = {hat ? 136 : (h.bodyArtifacts[0].id == 136 ? -1 : h.bodyArtifacts[0].id), -1};
        static const int32_t kMax[] = {0, 1, 1500, 100000};
        h.maxMovement = kMax[r() % 4];
        const int32_t kMove[] = {0, h.maxMovement, h.maxMovement + 400, -int32_t(1 + r() % 1000)};
        h.movement = kMove[r() % 4];
        bool inBoat = true;
        if (boat) {
            h.flags &= ~0x40000u;
        } else {
            inBoat = r() % 5 != 0;
            h.flags = inBoat ? h.flags | 0x40000u : h.flags & ~0x40000u;
        }
        // The anchor's checkAdjacentMon reads g_currentPlayer's current hero (the visitor in the game): made so three
        // times in four (else the original's NULL read: our refusal), put back after.
        if (!boat && c.player >= 0 && c.player < 8 && r() % 4) {
            h3::map::PlayerState& ps = c.game.players[size_t(c.player)];
            const int32_t was = ps.currentHero, id = c.heroId, p = c.player;
            ps.currentHero = id;
            std::memcpy(nmtest::PlayerAt(c.g, p) + 4, &id, 4);
            h3::map::NewMapGame& game = c.game;
            uint8_t* g = c.g;
            c.undo = [&game, g, p, was] {
                game.players[size_t(p)].currentHero = was;
                std::memcpy(nmtest::PlayerAt(g, p) + 4, &was, 4);
            };
        }
        std::string arm = boat ? "boat" : inBoat ? "anchor" : "anchor: not in a boat";
        if (inBoat) arm += cheat ? ": cheat" : hat ? (h.maxMovement == 0 ? ": hat, max 0" : ": hat") : ": no hat";
        vt::Tally(arm + (c.human ? " (human)" : " (AI)"));
    };
    for (const char* who : {" (human)", " (AI)"})
        for (const char* a : {"boat: cheat", "boat: hat", "boat: no hat", "anchor: cheat", "anchor: hat",
                              "anchor: no hat", "anchor: not in a boat"})
            t.required.push_back(std::string(a) + who);
    return t;
}

// HD-A6b: SoD_SP's HeroFusion guards in the visits (dispatchEvent's prison call 0x4a992c, doEventShipyard 0x49e177,
// doEventHero's heroSwap call 0x4a251a), in both HeroFusion states of an option run: the visitor standing on the
// prison's cell (x and y; z kept or not); a human's visit to a shipyard of the map whose boat cell holds the current
// player's current hero (the visitor made the current hero and put there); with HeroFusion on, a human hero meeting
// itself (a host cell made a hero's naming the visitor). The visitor's position and the current hero are put back on
// both sides after the visit.
vt::Target FusionTarget() {
    vt::Target t;
    t.name = "HD-A6b HeroFusion";
    t.seed = 0x1001bb10;
    t.types = {o::kPrison, o::kShipyard, o::kHero};
    t.retypeTo = {o::kPrison, o::kHero};
    t.craft = [](vt::Case& c) {
        std::mt19937& r = c.r;
        h3::map::NewMapGame& game = c.game;
        const int32_t size = game.map.map.body.size;
        const int32_t px = int32_t(c.ci % size_t(size)), py = int32_t(c.ci / size_t(size) % size_t(size));
        const int32_t pz = int32_t(c.ci / (size_t(size) * size_t(size)));
        const std::string who = c.human ? " (human)" : " (AI)";
        h3::game::HeroState& h = c.hero;
        uint8_t* ih = nmtest::HeroAt(c.g, c.heroId);
        const int16_t xWas = h.x, yWas = h.y, zWas = h.z;
        auto restorePosition = [&h, ih, xWas, yWas, zWas] {
            h.x = xWas;
            h.y = yWas;
            h.z = zWas;
            std::memcpy(ih, &h.x, 2);
            std::memcpy(ih + 2, &h.y, 2);
            std::memcpy(ih + 4, &h.z, 2);
        };
        if (c.cell.objectType == o::kPrison) {
            if (r() % 2) {
                vt::Tally("prison: not under" + who);
                return;
            }
            h.x = int16_t(px);
            h.y = int16_t(py);
            if (r() % 3 == 0 && game.map.map.body.underground) h.z = int16_t(1 - pz);
            c.undo = restorePosition;
            vt::Tally(std::string("prison: under") + (h.z != pz ? ", other level" : "") + who);
            return;
        }
        if (c.cell.objectType == o::kShipyard) {
            const int32_t bx = int32_t((c.cell.setup >> 8) & 0xff), by = int32_t((c.cell.setup >> 16) & 0xff);
            if (!c.human || bx == 0xff || bx >= size || by >= size || c.player < 0 || c.player > 7) {
                vt::Tally("shipyard: other" + who);
                return;
            }
            h3::map::PlayerState& ps = game.players[size_t(c.player)];
            uint8_t* pe = nmtest::PlayerAt(c.g, c.player);
            const int32_t currentWas = ps.currentHero;
            ps.currentHero = c.heroId;
            nmtest::Put32(pe + 4, uint32_t(c.heroId));
            const bool under = r() % 3 != 0;
            if (under) {
                h.x = int16_t(bx);
                h.y = int16_t(by);
                h.z = int16_t(pz);
            }
            c.undo = [restorePosition, &ps, pe, currentWas] {
                restorePosition();
                ps.currentHero = currentWas;
                nmtest::Put32(pe + 4, uint32_t(currentWas));
            };
            vt::Tally(std::string(under ? "shipyard: hero on the boat cell" : "shipyard: current hero elsewhere") + who);
            return;
        }
        // A hero's cell: the visitor itself (HeroFusion on, a human of the local player's team), else not wanted.
        if (!h3::mod::HeroFusionSp() || !c.human || c.local < 0 || c.local > 7 ||
            game.map.header.U8(0x0d + size_t(uint8_t(h.owner) & 7)) != game.map.header.U8(0x0d + size_t(c.local)) ||
            h.owner < 0 || h.owner > 7) {
            c.skip = true;
            return;
        }
        c.cell.setup = uint32_t(c.heroId);
        c.cell.flags |= 0x1000;
        vt::Tally("hero: meets itself" + who);
    };
    for (const char* who : {" (human)", " (AI)"}) t.required.push_back(std::string("prison: under") + who);
    return t;
}

// ADV-G07: doEventPrison 0x4a3eb0: a prisoner (a hero off the map, no owner) whose availability byte (game +0x4df18)
// is 0x41 (held), 0x40, 0xff or the visitor's owner; the heroMayBeHiredBy bits (+0x4dfb4) set at random; the visiting
// player with its own count, exactly 7 or exactly 8 heroes (the list padded with other heroes off the map); human / AI
// by the stand. Put back after the visit on both sides (a joined prisoner stays in the list).
vt::Target PrisonTarget() {
    vt::Target t;
    t.name = "ADV-G07 prisons";
    t.seed = 0x4a3eb0;
    t.types = {o::kPrison};
    t.craft = [](vt::Case& c) {
        std::mt19937& r = c.r;
        h3::map::NewMapGame& game = c.game;
        std::vector<int32_t> free;
        for (size_t i = 0; i < game.heroes.size(); ++i)
            if (!game.heroes[i].isVisible && game.heroes[i].owner == -1 && int32_t(i) != c.heroId) free.push_back(int32_t(i));
        if (free.size() < 9 || c.player < 0 || c.player > 7) {
            c.skip = true;
            return;
        }
        std::shuffle(free.begin(), free.end(), r);
        const int32_t id = free[0];
        c.cell.setup = uint32_t(id);
        uint8_t* g = c.g;
        h3::map::ScenarioState& sc = game.map.scenario;
        const uint8_t ownerWas = sc.heroOwner[size_t(id)];
        const int32_t hiredWas = sc.heroMayBeHiredBy[size_t(id)];
        const uint8_t kOwners[] = {0x41, 0x41, 0x41, 0x40, 0xff, uint8_t(c.hero.owner)};
        const uint8_t v = kOwners[r() % 6];
        sc.heroOwner[size_t(id)] = v;
        g[0x4df18 + id] = v;
        if (r() % 2) sc.heroMayBeHiredBy[size_t(id)] |= int32_t(r() & 0xff);
        std::memcpy(g + 0x4dfb4 + 4 * id, &sc.heroMayBeHiredBy[size_t(id)], 4);
        h3::map::PlayerState& ps = game.players[size_t(c.player)];
        uint8_t* pe = nmtest::PlayerAt(g, c.player);
        const int8_t countWas = ps.heroCount;
        const std::array<int32_t, 8> listWas = ps.heroes;
        const uint32_t k = r() % 3;
        if (k && ps.heroCount >= 0 && ps.heroCount <= 8) {
            const int8_t want = int8_t(k == 1 ? 7 : 8);
            size_t next = 1;
            for (int8_t q = ps.heroCount; q < want && next < free.size(); ++q) ps.heroes[size_t(q)] = free[next++];
            ps.heroCount = want;
            pe[1] = uint8_t(ps.heroCount);
            for (int q = 0; q < 8; ++q) std::memcpy(pe + 8 + 4 * q, &ps.heroes[size_t(q)], 4);
        }
        const std::string who = c.human ? " (human)" : " (AI)";
        // ADV-F10 (drawn after the list): one held prisoner in three joins a player whose count is a hacked negative
        // byte: the original writes the id at m_heroes[count] (the current hero, the colour and count bytes, or a
        // previous player's record) and adds one to the count byte. Only counts whose dword lands in the eight
        // records (player * 0x168 + 8 + 4 * count >= 0): below them is the world map's heap pointers. Every record
        // is put back on both sides after the visit; the joined hero stays the player's, in no list, on both sides.
        bool hacked = false;
        std::array<h3::map::PlayerRecordBytes, 8> recordsWas{};
        if (v == 0x41 && r() % 3 == 0) {
            static const int8_t kCounts[] = {-1, -2, -3, -4, -20, -42, -90, -91, -128};
            const int8_t want = kCounts[r() % (sizeof kCounts)];
            if (int64_t(c.player) * 0x168 + 8 + 4 * int64_t(want) >= 0) {
                for (int q = 0; q < 8; ++q) std::memcpy(recordsWas[size_t(q)].data(), nmtest::PlayerAt(g, q), 0x168);
                hacked = true;
                ps.heroCount = want;
                pe[1] = uint8_t(want);
                vt::g_compareRecords = true;
                vt::Tally("hacked count " + std::string(want >= -2 ? "in the record" : "in a previous record") + who);
            }
        }
        vt::Tally(v != 0x41 ? "not held" + who
                            : ps.heroCount >= 8 ? "8 heroes" + who
                                                : ps.heroCount == 7 ? "joins as the 8th" + who : "joins" + who);
        const int32_t player = c.player;
        // QR-Q8-4 (drawn last): one prison in four holds a hero id past 155 (156, 157, 200, 255): its availability
        // byte is the game's heroMayBeHiredBy byte at +0x4df18 + id (map::GameTailByte), set to the drawn v on both
        // sides. Not held: message 104 and the erase; held (0x41): the record overlays the game, ours refuses.
        int32_t pastId = -1;
        uint8_t pastWas = 0;
        if (r() % 4 == 0) {
            static const int32_t kPast[] = {156, 157, 200, 255};
            pastId = kPast[r() % 4];
            uint8_t* b = h3::map::GameTailByte(sc, h3::map::ScenarioTail{}, 0x4df18 + pastId);
            if (b) {
                pastWas = *b;
                *b = v;
                g[0x4df18 + pastId] = v;
                c.cell.setup = uint32_t(pastId);
                vt::Tally(std::string(v == 0x41 ? "past 155, held" : "past 155, not held") + who);
            } else {
                pastId = -1;
            }
        }
        c.undo = [&game, g, id, ownerWas, hiredWas, player, countWas, listWas, pastId, pastWas, hacked, recordsWas] {
            h3::map::ScenarioState& s = game.map.scenario;
            if (hacked) {
                for (int q = 0; q < 8; ++q) {
                    std::memcpy(nmtest::PlayerAt(g, q), recordsWas[size_t(q)].data(), 0x168);
                    h3::play::GetPlayerRecord(recordsWas[size_t(q)], game.players[size_t(q)], game.playerTowns[size_t(q)],
                                              game.visits.players[size_t(q)]);
                }
                game.players[size_t(player)].heroCount = countWas;
                game.players[size_t(player)].heroes = listWas;
                std::memcpy(nmtest::PlayerAt(g, player) + 1, &countWas, 1);
                for (int q = 0; q < 8; ++q) std::memcpy(nmtest::PlayerAt(g, player) + 8 + 4 * q, &listWas[size_t(q)], 4);
                s.heroMayBeHiredBy[size_t(id)] = hiredWas;
                std::memcpy(g + 0x4dfb4 + 4 * id, &hiredWas, 4);
                return;
            }
            h3::map::PlayerState& p = game.players[size_t(player)];
            uint8_t* e = nmtest::PlayerAt(g, player);
            const bool joined = game.heroes[size_t(id)].owner == player;
            p.heroCount = countWas;
            p.heroes = listWas;
            if (joined && countWas >= 0 && countWas < 8) p.heroes[size_t(p.heroCount++)] = id;
            e[1] = uint8_t(p.heroCount);
            for (int q = 0; q < 8; ++q) std::memcpy(e + 8 + 4 * q, &p.heroes[size_t(q)], 4);
            if (!joined) {
                s.heroOwner[size_t(id)] = ownerWas;
                g[0x4df18 + id] = ownerWas;
            }
            s.heroMayBeHiredBy[size_t(id)] = hiredWas;
            std::memcpy(g + 0x4dfb4 + 4 * id, &hiredWas, 4);
            if (pastId >= 0) {
                if (uint8_t* b = h3::map::GameTailByte(s, h3::map::ScenarioTail{}, 0x4df18 + pastId)) *b = pastWas;
                g[0x4df18 + pastId] = pastWas;
            }
        };
    };
    for (const char* who : {" (human)", " (AI)"})
        for (const char* a : {"not held", "8 heroes", "joins as the 8th", "joins"}) t.required.push_back(std::string(a) + who);
    return t;
}

// ADV-G01b: guard stacks with a type and no troops (armyGroup::hasCreatures GOG 0x4496a0 reads the types only): a mine
// (doEventMine 0x4a39a0), a creature dwelling (doEventCreatureGenerator 0x4a18b0, objects 17 and 20) and a garrison
// (dispatchEvent's inlined arm, objects 33 and 219) guarded by one stack in slot 0, 3 or 6 of type 0..117 and count
// 0, -1 or INT_MIN; owner none / the visitor's / another player; human / AI and the local player by the stand. The
// records are the map's (no retyping); written on both sides and kept.
vt::Target GuardTarget() {
    vt::Target t;
    t.name = "ADV-G01b guards with a type and no troops";
    t.seed = 0x4496a0;
    t.types = {o::kMine, o::kDwelling, o::kDwellingMulti, o::kGarrison, 219};
    t.retype = false;
    t.craft = [](vt::Case& c) {
        std::mt19937& r = c.r;
        h3::map::NewMapGame& game = c.game;
        h3::map::Army guards;
        static const int32_t kNoTroops[] = {0, -1, int32_t(0x80000000)};
        const size_t slot = size_t(r() % 3) * 3;
        guards.types[slot] = int32_t(r() % 118);
        guards.counts[slot] = kNoTroops[r() % 3];
        const uint32_t ok = r() % 3;
        const uint8_t owner = ok == 0 ? uint8_t(0xff) : ok == 1 ? uint8_t(c.hero.owner) : uint8_t(r() % 8);
        const std::string ownerName = owner == 0xff ? "no owner" : owner == uint8_t(c.hero.owner) ? "the visitor's" : "a player's";
        std::string kind;
        switch (c.cell.objectType) {
        case o::kMine: {
            std::vector<h3::map::Mine>& mines = game.map.map.objects.mines;
            const uint32_t base = h3mtest::U32At(c.g + 0x4e388 + 4);
            if (c.cell.setup >= mines.size() || !base || mines[c.cell.setup].type > 6) {
                c.skip = true;
                return;
            }
            h3::map::Mine& m = mines[c.cell.setup];
            m.owner = owner;
            m.guards = guards;
            uint8_t* e = reinterpret_cast<uint8_t*>(uintptr_t(base)) + 0x40 * c.cell.setup;
            e[0] = m.owner;
            std::memcpy(e + 4, m.guards.types, 0x1c);
            std::memcpy(e + 0x20, m.guards.counts, 0x1c);
            kind = "mine";
            break;
        }
        case o::kDwelling:
        case o::kDwellingMulti: {
            std::vector<h3::map::Dwelling>& ds = game.map.map.objects.dwellings;
            const uint32_t base = h3mtest::U32At(c.g + 0x4e398 + 4);
            const size_t size = size_t(game.map.map.body.size);
            const uint32_t x = uint32_t(c.ci % size), y = uint32_t(c.ci / size % size), z = uint32_t(c.ci / (size * size));
            size_t id = ds.size();
            for (size_t i = 0; i < ds.size() && id == ds.size(); ++i)
                if (ds[i].x == x && ds[i].y == y && ds[i].z == z) id = i;
            if (id == ds.size() || !base) {
                c.skip = true;
                return;
            }
            h3::map::Dwelling& d = ds[id];
            d.owner = owner;
            d.guards = guards;
            uint8_t* e = reinterpret_cast<uint8_t*>(uintptr_t(base)) + 0x5c * id;
            std::memcpy(e + 0x1c, d.guards.types, 0x1c);
            std::memcpy(e + 0x38, d.guards.counts, 0x1c);
            e[0x57] = d.owner;
            kind = "dwelling";
            break;
        }
        default: {
            std::vector<h3::map::Garrison>& gs = game.map.map.objects.garrisons;
            const uint32_t base = h3mtest::U32At(c.g + 0x4e3a8 + 4);
            if (c.cell.setup >= gs.size() || !base) {
                c.skip = true;
                return;
            }
            h3::map::Garrison& gar = gs[c.cell.setup];
            gar.owner = owner;
            gar.army = guards;
            uint8_t* e = reinterpret_cast<uint8_t*>(uintptr_t(base)) + 0x40 * c.cell.setup;
            e[0] = gar.owner;
            std::memcpy(e + 4, gar.army.types, 0x1c);
            std::memcpy(e + 0x20, gar.army.counts, 0x1c);
            kind = "garrison";
            break;
        }
        }
        vt::Tally(kind + ", " + ownerName + (c.human ? " (human)" : " (AI)"));
    };
    for (const char* who : {" (human)", " (AI)"})
        for (const char* k : {"mine", "dwelling", "garrison"})
            for (const char* ow : {"no owner", "the visitor's", "a player's"})
                t.required.push_back(std::string(k) + ", " + ow + who);
    return t;
}

// An image heap buffer (operator new) holding `bytes`, for a record's vector the case grows: the map's unload frees
// it with the record.
uint8_t* ImageNew(size_t bytes) {
    constexpr ref::Addr kNew = {0x617492, 0x616532};  // cdecl operator new(size)
    return static_cast<uint8_t*>(ref::CallCdecl<void*>(kNew, uint32_t(bytes ? bytes : 4)));
}
// A VC6 vector {+4 first, +8 last, +12 end} of the image's record set to `data` (elem bytes each).
void ImageVector(uint8_t* v, const void* data, size_t count, size_t elem) {
    uint8_t* first = ImageNew(count * elem);
    if (count) std::memcpy(first, data, count * elem);
    const uint32_t f = uint32_t(uintptr_t(first)), l = uint32_t(uintptr_t(first + count * elem));
    std::memcpy(v + 4, &f, 4);
    std::memcpy(v + 8, &l, 4);
    std::memcpy(v + 12, &l, 4);
}

// ADV-G01: giveBlackBoxReward 0x49fa90's inlined addReward / showRewards(…, 8) at every site: a human's Pandora's box
// or map event whose reward list reaches its eighth entry at a secondary skill (the third), mana (gained, clamped at
// 999, floored at 0), morale +/-, luck +/-, an artifact (the eighth of the artifact segment; the backpack empty, near
// full or full) or a spell (the eighth learnable one), with 8, 9 or the most entries the segment allows (16 for the
// artifacts and spells). The visitor's skills are reset (Wisdom 3 only, a spellbook) so the box's skills are new;
// no guards; the creatures 0..2 stacks. AI visits now and then (the same rewards, no windows).
vt::Target BoxPageTarget() {
    vt::Target t;
    t.name = "ADV-G01 black box reward pages";
    t.seed = 0x49fa90;
    t.types = {o::kPandorasBox, o::kEvent};
    t.retype = false;
    t.craft = [](vt::Case& c) {
        std::mt19937& r = c.r;
        if (!c.human && r() % 3) {
            c.skip = true;
            return;
        }
        std::vector<h3::map::BlackBox>& boxes = c.game.map.map.objects.blackBoxes;
        const uint32_t index = c.cell.setup & 0x3ff;
        const uint32_t base = h3mtest::U32At(c.g + h3mtest::o::kFullMap + 0x54);
        if (index >= boxes.size() || !base) {
            c.skip = true;
            return;
        }
        h3::map::BlackBox& b = boxes[index];
        uint8_t* e = reinterpret_cast<uint8_t*>(uintptr_t(base)) + 0xe4 * index;
        HeroState& h = c.hero;
        // The visitor: no skills but Wisdom 3, a spellbook, no spells known.
        std::fill(std::begin(h.secSkill), std::end(h.secSkill), int8_t(0));
        std::fill(std::begin(h.secSkillPosition), std::end(h.secSkillPosition), int8_t(0));
        h.secSkill[kWisdom] = 3;
        h.secSkillPosition[kWisdom] = 1;
        h.secSkillCount = 1;
        SetSpellbook(h, true);
        std::fill(std::begin(h.learnedSpells), std::end(h.learnedSpells), uint8_t(0));
        std::fill(std::begin(h.availableSpells), std::end(h.availableSpells), uint8_t(0));
        static const char* const kSites[] = {"skill",    "mana",    "mana clamped", "mana floored", "morale +",
                                             "morale -", "luck +",  "luck -",       "artifact",     "spell"};
        const int site = int(r() % 10);
        const int total = int(r() % 3);  // 8, 9, the most
        int nSkill = 0, nMana = 0, nMorale = 0, nLuck = 0, nArt = 0, nSpell = 0;
        switch (site) {
        case 0: nSkill = total == 0 ? 3 : total == 1 ? 4 : 7, nMana = total == 2, nMorale = total == 2, nLuck = total == 2; break;
        case 1: case 2: case 3: nSkill = 2, nMana = 1, nMorale = total >= 1, nLuck = total == 2; break;
        case 4: case 5: nSkill = 1, nMana = 1, nMorale = 1, nLuck = total >= 1; break;
        case 6: case 7: nSkill = total == 0 ? 1 : 0, nMana = total == 0 ? 0 : 1, nMorale = 1, nLuck = 1; break;
        case 8: nArt = total == 0 ? 8 : total == 1 ? 9 : 16; break;
        default: nSpell = total == 0 ? 8 : total == 1 ? 9 : 16; break;
        }
        // The pre-flush segment: experience and the four primary skills always (5 entries).
        b.experience = int32_t(1 + r() % 3000);
        for (uint8_t& q : b.primary) q = uint8_t(1 + r() % 5);
        b.skills.clear();
        {
            std::vector<int32_t> pool;
            for (int32_t s = 0; s < 28; ++s)
                if (s != kWisdom) pool.push_back(s);
            std::shuffle(pool.begin(), pool.end(), r);
            for (int k = 0; k < nSkill; ++k) b.skills.push_back({pool[size_t(k)], int32_t(1 + r() % 3)});
        }
        b.mana = 0;
        if (nMana) {
            if (site == 2) h.spellPoints = int16_t(900 + r() % 90), b.mana = int32_t(200 + r() % 500);
            else if (site == 3) h.spellPoints = int16_t(1 + r() % 100), b.mana = -int32_t(200 + r() % 500);
            else h.spellPoints = int16_t(r() % 300), b.mana = int32_t(1 + r() % 300);
        }
        b.morale = int8_t(nMorale ? (site == 5 ? -int32_t(1 + r() % 3) : site == 4 ? int32_t(1 + r() % 3)
                                                                               : (r() % 2 ? 1 : -1))
                                  : 0);
        b.luck = int8_t(nLuck ? (site == 7 ? -int32_t(1 + r() % 3) : site == 6 ? int32_t(1 + r() % 3) : (r() % 2 ? 1 : -1))
                              : 0);
        for (int32_t& q : b.resources) q = r() % 3 == 0 ? int32_t(r() % 2000) - 1000 : 0;
        b.artifacts.clear();
        for (int k = 0; k < nArt; ++k) b.artifacts.push_back(int32_t(7 + r() % 115));
        int backpack = 0;
        if (nArt) {
            static const int kFill[] = {0, 0, 60, 64};
            backpack = kFill[r() % 4];
        }
        for (int32_t k = 0; k < h3::game::kBackpackSize; ++k)
            h.backpack[k] = k < backpack ? h3::game::HeroArtifact{int32_t(7 + k % 20), -1} : h3::game::HeroArtifact{-1, -1};
        h.backpackCount = uint8_t(backpack);
        b.spells.clear();
        {
            std::vector<int32_t> pool;
            for (int32_t s = 0; s < 70; ++s) pool.push_back(s);
            std::shuffle(pool.begin(), pool.end(), r);
            for (int k = 0; k < nSpell; ++k) b.spells.push_back(pool[size_t(k)]);
        }
        b.creatures = h3::map::Army{};
        for (int k = 0, n = int(r() % 3); k < n; ++k) {
            b.creatures.types[size_t(k)] = int32_t(r() % 118);
            b.creatures.counts[size_t(k)] = int32_t(1 + r() % 20);
        }
        b.treasure.hasGuards = 0;
        e[0x10] = 0;
        auto put32 = [](uint8_t* p, int32_t v) { std::memcpy(p, &v, 4); };
        put32(e + 0x50, b.experience);
        put32(e + 0x54, b.mana);
        e[0x58] = uint8_t(b.morale);
        e[0x59] = uint8_t(b.luck);
        std::memcpy(e + 0x5c, b.resources, 0x1c);
        std::memcpy(e + 0x78, b.primary, 4);
        {
            std::vector<int32_t> flat;
            for (const auto& s : b.skills) flat.push_back(s.first), flat.push_back(s.second);
            ImageVector(e + 0x7c, flat.data(), b.skills.size(), 8);
        }
        ImageVector(e + 0x8c, b.artifacts.data(), b.artifacts.size(), 4);
        ImageVector(e + 0x9c, b.spells.data(), b.spells.size(), 4);
        std::memcpy(e + 0xac, b.creatures.types, 0x1c);
        std::memcpy(e + 0xc8, b.creatures.counts, 0x1c);
        std::string arm = std::string(kSites[site]) + (total == 0 ? " 8" : total == 1 ? " 9" : " most");
        if (nArt) arm += backpack == 64 ? " (backpack full)" : backpack ? " (backpack near full)" : "";
        vt::Tally(arm + (c.human ? " (human)" : " (AI)"));
    };
    for (const char* site : {"skill", "mana", "mana clamped", "mana floored", "morale +", "morale -", "luck +", "luck -",
                             "artifact", "spell"})
        for (const char* n : {" 8", " 9", " most"}) t.required.push_back(std::string(site) + n + " (human)");
    return t;
}

// ADV-G06: giveBlackBoxReward 0x49f8a2 with a hacked map's contents: skill ids past 27 (the record's bytes through
// getSecondarySkill / giveSS) and levels -1, 4, 5, 127, 255, eight skills known; artifacts -1, 144, 255; spells 70..80
// and -1, 255 with a spellbook; creature types 145, 200, -2 and counts 0, -1, 1, 32767; a guard of a type and count 0;
// resources +-(2^31 - 1) against the owner's resources near INT_MAX; mana 32767 / -32768 / INT_MAX / INT_MIN.
void SetResource(vt::Case& c, int k, int32_t v);
int32_t ResourceEdge(std::mt19937& r);
void FillBackpack(HeroState& h, bool full);
vt::Target BoxOorTarget() {
    vt::Target t;
    t.name = "ADV-G06 black box contents out of range";
    t.seed = 0x49f8a2;
    t.types = {o::kPandorasBox, o::kEvent};
    t.retype = false;
    t.craft = [](vt::Case& c) {
        std::mt19937& r = c.r;
        std::vector<h3::map::BlackBox>& boxes = c.game.map.map.objects.blackBoxes;
        const uint32_t index = c.cell.setup & 0x3ff;
        const uint32_t base = h3mtest::U32At(c.g + h3mtest::o::kFullMap + 0x54);
        if (index >= boxes.size() || !base) {
            c.skip = true;
            return;
        }
        h3::map::BlackBox& b = boxes[index];
        uint8_t* e = reinterpret_cast<uint8_t*>(uintptr_t(base)) + 0xe4 * index;
        HeroState& h = c.hero;
        const std::string who = c.human ? " (human)" : " (AI)";
        // One part of the box out of range at a time, the rest empty (the arms stay apart).
        b.experience = 0;
        std::fill(std::begin(b.primary), std::end(b.primary), uint8_t(0));
        b.skills.clear();
        b.mana = 0;
        b.morale = 0;
        b.luck = 0;
        std::fill(std::begin(b.resources), std::end(b.resources), 0);
        b.artifacts.clear();
        b.spells.clear();
        b.creatures = h3::map::Army{};
        b.treasure.hasGuards = 0;
        b.treasure.guards = h3::map::Army{};
        std::string arm;
        switch (r() % 7) {
        case 0: {  // skills
            static const int32_t kIds[] = {28, 29, 40, 63, 100, 127, 255, -1, -2, -100};
            static const int32_t kLevels[] = {1, 2, 3, -1, 4, 5, 127, 255};
            const bool eight = r() % 3 == 0;
            std::fill(std::begin(h.secSkill), std::end(h.secSkill), int8_t(0));
            std::fill(std::begin(h.secSkillPosition), std::end(h.secSkillPosition), int8_t(0));
            h.secSkillCount = 0;
            if (eight)
                for (int32_t s = 0; s < 8; ++s) {
                    h.secSkill[s] = int8_t(1 + r() % 3);
                    h.secSkillPosition[s] = int8_t(s + 1);
                    h.secSkillCount = uint8_t(s + 1);
                }
            bool past = false, odd = false;
            for (int k = 0, n = int(1 + r() % 3); k < n; ++k) {
                const bool p = r() % 2 == 0;
                const int32_t id = p ? kIds[r() % 10] : int32_t(r() % 28);
                const int32_t level = kLevels[r() % 8];
                past |= p;
                odd |= level < 1 || level > 3;
                b.skills.push_back({id, level});
            }
            arm = std::string("skills") + (past ? " past 27" : "") + (odd ? " odd level" : "") + (eight ? " eight known" : "");
            break;
        }
        case 1: {  // artifacts
            static const int32_t kArts[] = {-1, 144, 255, 7, 50};
            for (int k = 0, n = int(1 + r() % 3); k < n; ++k) b.artifacts.push_back(kArts[r() % 5]);
            FillBackpack(h, false);
            arm = "artifacts";
            break;
        }
        case 2: {  // spells
            static const int32_t kSpells[] = {70, 72, 75, 78, 80, -1, 255, 81, 10};
            SetSpellbook(h, true);
            h.secSkill[kWisdom] = int8_t(r() % 4);
            for (int k = 0, n = int(1 + r() % 3); k < n; ++k) b.spells.push_back(kSpells[r() % 9]);
            bool abilities = false;
            for (const int32_t sp : b.spells) abilities |= sp >= 70 && sp <= 80;
            arm = abilities ? "spells 70..80" : "spells odd";
            break;
        }
        case 3: {  // creatures
            static const int32_t kTypes[] = {145, 200, -2, 10, 150};
            static const int32_t kCounts[] = {0, -1, 1, 32767, 5};
            for (int k = 0, n = int(1 + r() % 3); k < n; ++k) {
                b.creatures.types[size_t(k)] = kTypes[r() % 5];
                b.creatures.counts[size_t(k)] = kCounts[r() % 5];
            }
            arm = "creatures";
            break;
        }
        case 4: {  // resources
            const int k = int(r() % 7);
            const int32_t q = r() % 2 ? 0x7fffffff : -0x7fffffff;
            b.resources[k] = q;
            SetResource(c, k, ResourceEdge(r));
            arm = q > 0 ? "resources +max" : "resources -max";
            break;
        }
        case 5: {  // mana
            static const int32_t kMana[] = {32767, -32768, 0x7fffffff, int32_t(0x80000000u), 1000};
            b.mana = kMana[r() % 5];
            static const int16_t kPoints[] = {0, 1, 500, 999, 32767, -1};
            h.spellPoints = kPoints[r() % 6];
            arm = "mana extreme";
            break;
        }
        default: {  // a guard of a type and count 0, or morale / luck at the int8 edges
            if (r() % 2) {
                b.treasure.hasGuards = 1;
                b.treasure.guards.types[0] = int32_t(r() % 118);
                b.treasure.guards.counts[0] = 0;
                b.experience = 100;
                arm = "guard count 0";
            } else {
                static const int8_t kEdge[] = {127, -128, 3, -3};
                b.morale = kEdge[r() % 4];
                b.luck = kEdge[r() % 4];
                h.moraleBonus = kEdge[r() % 4];
                h.luckBonus = kEdge[r() % 4];
                arm = "morale luck edges";
            }
            break;
        }
        }
        auto put32 = [](uint8_t* p, int32_t v) { std::memcpy(p, &v, 4); };
        e[0x10] = b.treasure.hasGuards;
        std::memcpy(e + 0x14, b.treasure.guards.types, 0x1c);
        std::memcpy(e + 0x30, b.treasure.guards.counts, 0x1c);
        put32(e + 0x50, b.experience);
        put32(e + 0x54, b.mana);
        e[0x58] = uint8_t(b.morale);
        e[0x59] = uint8_t(b.luck);
        std::memcpy(e + 0x5c, b.resources, 0x1c);
        std::memcpy(e + 0x78, b.primary, 4);
        {
            std::vector<int32_t> flat;
            for (const auto& sk : b.skills) flat.push_back(sk.first), flat.push_back(sk.second);
            ImageVector(e + 0x7c, flat.data(), b.skills.size(), 8);
        }
        ImageVector(e + 0x8c, b.artifacts.data(), b.artifacts.size(), 4);
        ImageVector(e + 0x9c, b.spells.data(), b.spells.size(), 4);
        std::memcpy(e + 0xac, b.creatures.types, 0x1c);
        std::memcpy(e + 0xc8, b.creatures.counts, 0x1c);
        vt::Tally(arm + who);
        if (std::getenv("H3_VT_DEBUG")) {
            std::fprintf(stderr, "[box] %s%s exp %d mana %d sp %d sk", arm.c_str(), who.c_str(), b.experience, b.mana, h.spellPoints);
            for (const auto& sk : b.skills) std::fprintf(stderr, " %d:%d", sk.first, sk.second);
            std::fprintf(stderr, " art");
            for (const int32_t x : b.artifacts) std::fprintf(stderr, " %d", x);
            std::fprintf(stderr, " sp");
            for (const int32_t x : b.spells) std::fprintf(stderr, " %d", x);
            std::fprintf(stderr, " cr");
            for (int k = 0; k < 7; ++k) std::fprintf(stderr, " %d:%d", b.creatures.types[k], b.creatures.counts[k]);
            std::fprintf(stderr, " res");
            for (const int32_t x : b.resources) std::fprintf(stderr, " %d", x);
            std::fprintf(stderr, "\n");
            std::fflush(stderr);
        }
    };
    for (const char* w : {" (human)", " (AI)"})
        for (const char* a : {"skills past 27", "artifacts", "spells 70..80", "spells odd", "creatures", "resources +max",
                              "resources -max", "mana extreme", "morale luck edges"})
            t.required.push_back(std::string(a) + w);
    return t;
}

// ADV-G02: doEventScholar 0x4a4dc0: the award (signed bits 0..2: -4..3), the spell (signed bits 13..22: 0..69 and
// 70..80, -1, 127, 511, -512), the skill (signed bits 6..12: 0..27 and 28, 40, 63, -1, -64) and the primary skill
// (signed bits 3..5: -4..3); spellbook y/n, the spell known y/n, Wisdom 0..3 around the level, the skill unknown /
// 1 / 2 / 3, eight skills known; human / AI by the stand.
vt::Target ScholarTarget() {
    vt::Target t;
    t.name = "ADV-G02 scholars";
    t.seed = 0x4a4dc0;
    t.types = {o::kScholar};
    t.craft = [](vt::Case& c) {
        std::mt19937& r = c.r;
        HeroState& h = c.hero;
        const int32_t award = r() % 8 == 0 ? int32_t(r() % 8) - 4 : int32_t(r() % 3);
        int32_t spell = int32_t(r() % 70);
        if (r() % 5 == 0) {
            static const int32_t kOdd[] = {70, 75, 80, -1, 127, 511, -512};
            spell = kOdd[r() % 7];
        }
        int32_t skill = int32_t(r() % 28);
        if (r() % 5 == 0) {
            static const int32_t kOdd[] = {28, 40, 63, -1, -64};
            skill = kOdd[r() % 5];
        }
        const int32_t primary = r() % 3 == 0 ? int32_t(r() % 8) - 4 : int32_t(r() % 4);
        c.cell.setup = (c.cell.setup & ~0x7fffffu) | (uint32_t(award) & 7u) | (uint32_t(primary) & 7u) << 3 |
                       (uint32_t(skill) & 0x7fu) << 6 | (uint32_t(spell) & 0x3ffu) << 13;
        const bool book = r() % 4 != 0;
        SetSpellbook(h, book);
        bool known = false;
        if (spell >= 0 && spell < 70) {
            known = r() % 4 == 0;
            h.learnedSpells[spell] = known;
            if (known) h.availableSpells[spell] = 1;
        }
        int wisdom = int(r() % 4);
        if (spell >= 0 && spell < 70 && r() % 2)
            wisdom = std::max(0, std::min(3, SpellLevelOf(c, spell) - 3 + int(r() % 3)));
        // The skills: the scholar's own at 0..3, the rest as they are or eight known.
        if (r() % 4 == 0) {
            int n = 0;
            for (int s = 0; s < 28; ++s) n += h.secSkill[s] > 0;
            for (int s = 0; s < 28 && n < 8; ++s)
                if (h.secSkill[s] <= 0 && s != kWisdom && s != skill) {
                    h.secSkill[s] = 1;
                    h.secSkillPosition[s] = int8_t(++n);
                }
            h.secSkillCount = n;
        }
        if (skill >= 0 && skill < 28 && skill != kWisdom && r() % 2) {
            const int8_t was = h.secSkill[skill];
            const int8_t want = int8_t(r() % 4);
            if (was <= 0 && want > 0 && h.secSkillCount < 8) h.secSkillPosition[skill] = int8_t(++h.secSkillCount);
            if (!(was > 0 && want == 0)) h.secSkill[skill] = want;
        }
        h.secSkill[kWisdom] = int8_t(wisdom);
        const std::string who = c.human ? " (human)" : " (AI)";
        std::string arm;
        if (award < 0 || award > 2) arm = "award past 0..2";
        else if (award == 2 && (spell < 0 || spell > 69)) arm = "spell past 0..69";
        else if (award == 2) arm = known ? "spell known" : !book ? "spell without a book" : SpellLevelOf(c, spell) > wisdom + 2 ? "spell too high" : "spell";
        else if (award == 1 && (skill < 0 || skill > 27)) arm = "skill past 0..27";
        else if (award == 1) arm = h.secSkill[skill] >= 3 ? "skill expert" : h.secSkill[skill] > 0 ? "skill raised" : h.secSkillCount >= 8 ? "skill no room" : "skill new";
        else arm = primary < 0 ? "primary past 0..3" : "primary";
        vt::Tally(arm + who);
    };
    for (const char* who : {" (human)", " (AI)"})
        for (const char* a : {"award past 0..2", "spell past 0..69", "spell known", "spell without a book", "spell too high",
                              "spell", "skill past 0..27", "skill expert", "skill raised", "skill no room", "skill new",
                              "primary past 0..3", "primary"})
            t.required.push_back(std::string(a) + who);
    return t;
}

// The visitor's owner's resource k (ours and the image's player record +0x9c) set to v.
void SetResource(vt::Case& c, int k, int32_t v) {
    const int8_t owner = c.hero.owner;
    if (owner < 0 || owner > 7 || k < 0 || k > 6) return;
    c.game.players[size_t(owner)].resources[size_t(k)] = v;
    std::memcpy(nmtest::PlayerAt(c.g, owner) + 0x9c + 4 * k, &v, 4);
}
int32_t ResourceEdge(std::mt19937& r) {
    static const int32_t kEdges[] = {0, 0x7fffffff - 100, 0x7fffffff, 5000};
    return kEdges[r() % 4];
}
void FillBackpack(HeroState& h, bool full) {
    for (int32_t k = 0; k < h3::game::kBackpackSize; ++k)
        h.backpack[k] = full ? h3::game::HeroArtifact{int32_t(7 + k % 20), -1} : h3::game::HeroArtifact{-1, -1};
    h.backpackCount = uint8_t(full ? h3::game::kBackpackSize : 0);
}

// ADV-G04: the pickups at their bit-field extremes: campfire (doEventCampfire 0x4a1120) resource 0..15 x amount {0,
// 1, 15, 0x7fff, 0x8000, 0xffff, 0xfffffff}; flotsam (0x4a2230) data 0..5, 0xffffffff; sea chest (0x4a5030) reward -4..3
// x artifact -512..511 (edges) x backpack full / not; shipwreck survivor (0x4a52a0) artifact {-1, 0, 143, 144, 255,
// 1000, any} x backpack full; resource pile (0x4a4be0) subtype 0..15 x data {0, 1, 0x7ffff, 0x7fffffff, 0xffffffff};
// the owner's resource at {0, INT_MAX - 100, INT_MAX, 5000}. Human / AI by the stand.
vt::Target PickupTarget() {
    vt::Target t;
    t.name = "ADV-G04 pickups at bit-field extremes";
    t.seed = 0x4a1120;
    t.types = {o::kCampfire, o::kFlotsam, o::kSeaChest, o::kShipwreckSurvivor, o::kResource};
    t.subtype = [](int32_t type, std::mt19937& r) { return int16_t(type == o::kResource ? r() % 16 : 0); };
    t.craft = [](vt::Case& c) {
        std::mt19937& r = c.r;
        HeroState& h = c.hero;
        const std::string who = c.human ? " (human)" : " (AI)";
        switch (c.cell.objectType) {
        case o::kCampfire: {
            static const uint32_t kSizes[] = {0, 1, 15, 0x7fff, 0x8000, 0xffff, 0xfffffff};
            const uint32_t res = r() % 16, size = kSizes[r() % 7];
            c.cell.setup = res | size << 4;
            SetResource(c, 6, ResourceEdge(r));
            if (res < 7) SetResource(c, int(res), ResourceEdge(r));
            vt::Tally(std::string("campfire") + (res > 6 ? ": resource past 6" : "") +
                      (int16_t(uint16_t(size)) < 0 ? ": negative amount" : "") + who);
            break;
        }
        case o::kFlotsam: {
            static const uint32_t kData[] = {0, 1, 2, 3, 4, 5, 0xffffffffu};
            c.cell.setup = kData[r() % 7];
            SetResource(c, 0, ResourceEdge(r));
            SetResource(c, 6, ResourceEdge(r));
            vt::Tally(std::string("flotsam ") + (c.cell.setup > 3 ? "past 3" : std::to_string(c.cell.setup)) + who);
            break;
        }
        case o::kSeaChest: {
            const int32_t reward = int32_t(r() % 8) - 4;
            static const int32_t kArts[] = {-512, -1, 0, 1, 143, 144, 255, 511};
            const int32_t art = r() % 2 ? int32_t(7 + r() % 120) : kArts[r() % 8];
            c.cell.setup = (c.cell.setup & ~0x1fffu) | (uint32_t(reward) & 7u) | (uint32_t(art) & 0x3ffu) << 3;
            const bool full = r() % 3 == 0;
            FillBackpack(h, full);
            SetResource(c, 6, ResourceEdge(r));
            vt::Tally(std::string("sea chest ") + (reward < 0 || reward > 2 ? "past 0..2" : std::to_string(reward)) +
                      (reward == 2 && full ? " full" : "") + (reward == 2 && (art < 0 || art > 143) ? " odd artifact" : "") + who);
            break;
        }
        case o::kShipwreckSurvivor: {
            static const int32_t kArts[] = {-1, 0, 143, 144, 255, 1000};
            const int32_t art = r() % 2 ? int32_t(7 + r() % 120) : kArts[r() % 6];
            c.cell.setup = uint32_t(art);
            const bool full = r() % 3 == 0;
            FillBackpack(h, full);
            vt::Tally(std::string("survivor") + (full ? " full" : (art < 0 || art > 143) ? " odd artifact" : "") + who);
            break;
        }
        case o::kResource: {
            static const uint32_t kData[] = {0, 1, 0x7ffff, 0x7fffffff, 0xffffffffu, 500};
            c.cell.setup = kData[r() % 6];
            const int32_t type = c.cell.objectSubtype;
            if (type >= 0 && type < 7) SetResource(c, type, ResourceEdge(r));
            vt::Tally(std::string("resource") + (type < 0 || type > 6 ? " past 6" : type == 6 ? " gold" : "") + who);
            break;
        }
        default: c.skip = true; break;
        }
    };
    for (const char* who : {" (human)", " (AI)"})
        for (const char* a : {"campfire", "campfire: resource past 6", "flotsam 0", "flotsam 3", "flotsam past 3",
                              "sea chest 0", "sea chest 1", "sea chest 2", "sea chest 2 full", "sea chest past 0..2",
                              "survivor", "survivor full", "resource", "resource gold"})
            t.required.push_back(std::string(a) + who);
    t.required.push_back("resource past 6 (AI)");
    return t;
}

// ADV-G05: bought artifacts at the boundaries (doEventArtifact 0x49f7e0, payForArtifact 0x49ed50): price 1 (2000
// gold), 4 (2500 gold and 3 of the resource), 5 (3000 gold and 5), now and then 0, 2, 3, 7, -1 (free, Wisdom,
// Leadership, nothing); the resource nibble (signed bits 13..16) 0..15; the owner's gold at cost - 1 / cost / cost + 1
// and the resource at need - 1 / need / need + 1; the human's answer and the AI's value by the scripted streams.
vt::Target BoughtArtifactTarget() {
    vt::Target t;
    t.name = "ADV-G05 bought artifacts";
    t.seed = 0x49ed50;
    t.types = {o::kArtifact};
    t.subtype = [](int32_t, std::mt19937& r) { return int16_t(7 + r() % 120); };
    t.craft = [](vt::Case& c) {
        std::mt19937& r = c.r;
        HeroState& h = c.hero;
        FillBackpack(h, false);
        static const int32_t kPrices[] = {1, 1, 4, 4, 5, 5, 0, 2, 3, 7, -1};
        const int32_t price = kPrices[r() % 11];
        const uint32_t nibble = r() % 3 == 0 ? 7 + r() % 9 : r() % 7;
        c.cell.setup = (uint32_t(price) & 0xfu) | nibble << 13 | (c.cell.setup & 0x1fe0u);
        const int32_t gold = price == 1 ? 2000 : price == 4 ? 2500 : price == 5 ? 3000 : 1000;
        const int32_t need = price == 4 ? 3 : price == 5 ? 5 : 0;
        const int dg = int(r() % 3) - 1, dr = int(r() % 3) - 1;
        SetResource(c, 6, gold + dg);
        if (nibble < 6) SetResource(c, int(nibble), std::max(0, need + dr));
        const int8_t res = int8_t(int32_t(nibble << 28) >> 28);
        std::string arm = price == 1 || price == 4 || price == 5 ? "price " + std::to_string(price) : "other price";
        if (arm != "other price") {
            arm += res < 0 ? ", resource below 0" : res > 6 ? ", resource 7" : nibble == 6 ? ", gold as the resource" : "";
            arm += dg < 0 ? ", gold short" : "";
        }
        vt::Tally(arm + (c.human ? " (human)" : " (AI)"));
    };
    for (const char* who : {" (human)", " (AI)"})
        for (const char* a : {"price 1", "price 4", "price 5", "price 1, gold short", "price 4, gold short",
                              "price 1, resource below 0", "price 1, resource 7", "price 4, resource below 0",
                              "other price"})
            t.required.push_back(std::string(a) + who);
    return t;
}

// DI-Q8-7 (2): the Obelisk (dispatchEvent GOG 0x4a9872) with an index past the 48 obelisks: m_obeliskFlags[index]
// read and written unchecked. 48.. is the current rumour's buffer (game+0x4e419: a character of the text, both sides
// the same bytes), then the canned rumours' used flags (+0x4e546, a random byte on both sides); the NUL after the text
// and an index past the flags are refused by ours (the image is not run).
vt::Target ObeliskOorTarget() {
    vt::Target t;
    t.name = "DI-Q8-7 obelisk indexes past 47";
    t.seed = 0x4a9872;
    t.types = {o::kObelisk};
    t.craft = [](vt::Case& c) {
        std::mt19937& r = c.r;
        h3::map::RumourState& ru = c.game.rumour;
        uint8_t* const g = c.g;
        const std::string who = c.human ? " (human)" : " (AI)";
        constexpr uint32_t kText = 0x4e419, kCanned = 0x4e546, kObelisks = 48;
        const uint32_t kind = r() % 4;
        uint32_t index = 0;
        int64_t textAt = -1, cannedAt = -1;
        if (kind == 0 && !ru.text.empty()) {
            textAt = int64_t(r() % ru.text.size());
            index = kObelisks + uint32_t(textAt);
            vt::Tally("rumour text" + who);
        } else if (kind <= 1) {
            cannedAt = int64_t(r() % uint32_t(h3::map::kCannedRumours));
            index = kObelisks + uint32_t(h3::map::kRumourTextSize) + uint32_t(cannedAt);
            vt::Tally("canned rumour flags" + who);
        } else if (kind == 2) {
            index = kObelisks + uint32_t(std::min(ru.text.size(), h3::map::kRumourTextSize - 1));
            vt::Tally("rumour NUL (refused)" + who);
        } else {
            index = kObelisks + uint32_t(h3::map::kRumourTextSize) + uint32_t(h3::map::kCannedRumours) + r() % 100;
            vt::Tally("past the flags (refused)" + who);
        }
        c.cell.setup = index;
        if (textAt >= 0) {
            const uint8_t was = uint8_t(ru.text[size_t(textAt)]);
            g[kText + textAt] = was;
            c.undo = [&ru, g, textAt, was] {
                ru.text[size_t(textAt)] = char(was);
                g[kText + textAt] = was;
            };
        } else if (cannedAt >= 0) {
            const uint8_t was = ru.cannedUsed[size_t(cannedAt)];
            const uint8_t v = uint8_t(r() % 2 ? r() : 0);
            ru.cannedUsed[size_t(cannedAt)] = v;
            g[kCanned + cannedAt] = v;
            c.undo = [&ru, g, cannedAt, was] {
                ru.cannedUsed[size_t(cannedAt)] = was;
                g[kCanned + cannedAt] = was;
            };
        }
    };
    for (const char* who : {" (human)", " (AI)"})
        for (const char* a : {"rumour text", "canned rumour flags"}) t.required.push_back(std::string(a) + who);
    return t;
}

// ADV-G18: dispatchEvent 0x4a84f0 leftovers: the cartographer (subtypes 0..2 and past: 3, 4, 5, -1; bought by the
// player or not; gold 999 / 1000), the tavern with the visitor on the tavern's point, the subterranean gate whose
// pair is -1 or a point that is neither a gate nor a hero (human and AI), the whirlpool visited by a human's hero
// without a stack with troops (doWhirlpool 0x4acaa0 indexes slot -1: m_armies[6] halved, m_armies[-1] set).
vt::Target LeftoverTarget() {
    vt::Target t;
    t.name = "ADV-G18 dispatchEvent leftovers";
    t.seed = 0x4a84f0;
    t.types = {o::kCartographer, o::kTavern, o::kSubterraneanGate, o::kWhirlpool, o::kObelisk};
    t.subtype = [](int32_t type, std::mt19937& r) {
        static const int16_t kSubs[] = {0, 1, 2, 0, 1, 2, 3, 4, 5, -1};
        return type == o::kCartographer ? kSubs[r() % 10] : int16_t(0);
    };
    t.craft = [](vt::Case& c) {
        std::mt19937& r = c.r;
        HeroState& h = c.hero;
        const std::string who = c.human ? " (human)" : " (AI)";
        const int32_t size = c.game.map.map.body.size;
        const int32_t cx = int32_t(c.ci % size_t(size)), cy = int32_t(c.ci / size_t(size) % size_t(size)),
                      cz = int32_t(c.ci / (size_t(size) * size_t(size)));
        switch (c.cell.objectType) {
        case o::kCartographer: {
            const int32_t sub = c.cell.objectSubtype;
            if (sub >= 0 && sub < 3) {
                uint8_t& bought = c.game.visits.cartographers[size_t(sub)];
                const uint8_t bit = uint8_t(1u << (c.player & 7));
                bought = r() % 3 == 0 ? uint8_t(bought | bit) : uint8_t(bought & ~bit);
            }
            const bool poor = r() % 3 == 0;
            SetResource(c, 6, poor ? 999 : 1000 + int32_t(r() % 3000));
            vt::Tally(std::string("cartographer") + (sub < 0 || sub > 2 ? " past 2" : poor ? " poor" : "") + who);
            break;
        }
        case o::kTavern: {
            if (r() % 2) {
                const int16_t x = h.x, y = h.y, z = h.z;
                h.x = int16_t(cx), h.y = int16_t(cy), h.z = int16_t(cz);
                uint8_t* const g = c.g;
                const int32_t id = c.heroId;
                c.undo = [&h, g, id, x, y, z] {
                    h.x = x, h.y = y, h.z = z;
                    nmtest::WriteHero(nmtest::HeroAt(g, id), h);
                };
                vt::Tally("tavern on the point" + who);
            } else {
                vt::Tally("tavern" + who);
            }
            break;
        }
        case o::kSubterraneanGate: {
            h3::map::UndergroundGates& gates = c.game.lists.gates;
            uint8_t* const g = c.g;
            uint8_t* const ip = reinterpret_cast<uint8_t*>(uintptr_t(h3mtest::U32At(g + 0x4e790)));
            uint8_t* const ie = reinterpret_cast<uint8_t*>(uintptr_t(h3mtest::U32At(g + 0x4e7a0)));
            if (gates.exits.empty() || gates.exits.size() != gates.positions.size() || !ip || !ie) {
                c.skip = true;
                return;
            }
            const uint32_t index = c.cell.setup < gates.exits.size() ? c.cell.setup : uint32_t(r() % gates.exits.size());
            c.cell.setup = index;
            const int32_t exitWas = gates.exits[index];
            const int kind = int(r() % 3);
            if (kind == 0) {
                gates.exits[index] = -1;
                std::memcpy(ie + 4 * index, &gates.exits[index], 4);
                vt::Tally("gate pair -1" + who);
            } else if (kind == 1 && exitWas >= 0 && size_t(exitWas) < gates.positions.size()) {
                // The pair's point moved one cell along x (off the map at the edge: a cell past the map, refused).
                const size_t pair = size_t(exitWas);
                const uint32_t posWas = gates.positions[pair];
                const uint32_t moved = (posWas & ~0x3ffu) | ((posWas + (r() % 2 ? 1u : 0x3ffu)) & 0x3ffu);
                gates.positions[pair] = moved;
                std::memcpy(ip + 4 * pair, &moved, 4);
                c.undo = [&gates, ip, pair, posWas] {
                    gates.positions[pair] = posWas;
                    std::memcpy(ip + 4 * pair, &posWas, 4);
                };
                vt::Tally("gate pair moved" + who);
                return;
            } else {
                vt::Tally("gate" + who);
                return;
            }
            c.undo = [&gates, ie, index, exitWas] {
                gates.exits[index] = exitWas;
                std::memcpy(ie + 4 * index, &exitWas, 4);
            };
            break;
        }
        case o::kWhirlpool: {
            // No stack with troops: 0..7 types set with counts 0 / -1, slot 6's type the halved count.
            static const int32_t kSix[] = {-1, 0, 1, 2, 3, 7, 100, -2};
            const int stacks = int(r() % 4);
            for (int k = 0; k < h3::game::kArmySlotCount; ++k) {
                h.armyTypes[k] = k < stacks ? int32_t(r() % 118) : -1;
                h.armyCounts[k] = r() % 2 ? 0 : -1;
            }
            const bool none = r() % 4 != 0;
            if (none) {
                h.armyTypes[6] = kSix[r() % 8];
            } else {
                h.armyTypes[0] = int32_t(r() % 118);
                h.armyCounts[0] = int32_t(1 + r() % 50);
            }
            int set = 0;
            for (const int32_t type : h.armyTypes) set += type != -1;
            vt::Tally(std::string("whirlpool") + (!none ? "" : set > 1 ? " no troops, stacks" : " no troops, one stack or none") + who);
            break;
        }
        case o::kObelisk: {
            // ADV-G18: an AI visitor without an owner (aiAttemptPuzzleGuess / computeUALoc of player -1), the cell an
            // obelisk of the first 48 not yet visited by the player.
            c.cell.setup = uint32_t(r() % 48);
            c.game.visits.obelisks[c.cell.setup] = 0;
            c.g[0x4e3e9 + c.cell.setup] = 0;
            if (!c.human && r() % 2) {
                const int8_t was = h.owner;
                h.owner = -1;
                uint8_t* const g = c.g;
                const int32_t id = c.heroId;
                c.undo = [&h, g, id, was] {
                    h.owner = was;
                    nmtest::WriteHero(nmtest::HeroAt(g, id), h);
                };
                vt::Tally("obelisk owner -1" + who);
            } else {
                vt::Tally("obelisk" + who);
            }
            break;
        }
        default: c.skip = true; break;
        }
    };
    t.required.push_back("obelisk owner -1 (AI)");
    t.required.push_back("obelisk (AI)");
    for (const char* w : {" (human)", " (AI)"})
        for (const char* a : {"cartographer", "tavern", "tavern on the point", "gate pair -1", "gate pair moved", "gate",
                              "whirlpool"})
            t.required.push_back(std::string(a) + w);
    for (const char* a : {"cartographer poor (human)", "cartographer past 2 (human)", "whirlpool no troops, stacks (human)",
                          "whirlpool no troops, one stack or none (human)"})
        t.required.push_back(a);
    return t;
}

// ADV-G14: doEventLithOneWay 0x4a8230 / doEventLithTwoWay 0x4a8390 with heroes on the exits: one exit or all of a
// colour taken by another hero of the map (enemy of the local player's team: met first, a battle; own or allied:
// skipped by getRandomLith), now and then the enemy made strong (the visitor loses: owner < 0, the early return). The
// heroes are moved onto the exits (the cell made a hero's entrance) on both sides and put back after unless the
// visit changed the cell.
constexpr uint16_t kTriggerFlag = 0x1000;  // NewmapCell m_isTrigger
vt::Target LithHeroTarget() {
    vt::Target t;
    t.name = "ADV-G14 monoliths with heroes on the exits";
    t.seed = 0x4a8230;
    t.types = {o::kMonolithEntrance, o::kMonolithTwoWay};
    t.craft = [](vt::Case& c) {
        std::mt19937& r = c.r;
        h3::map::NewMapGame& game = c.game;
        // A visitor defeated earlier in the round (the stand takes the round's heroes once) has no owner.
        if (c.hero.owner < 0 || c.hero.owner > 7) {
            c.skip = true;
            return;
        }
        const bool two = c.cell.objectType == o::kMonolithTwoWay;
        // A colour with exits (the cell's own when it has some).
        auto poolOf = [&](int32_t k) -> std::vector<uint32_t>& {
            return two ? game.lists.monolithsTwoWay[size_t(k)] : game.lists.monolithsOneWay[size_t(k)];
        };
        std::vector<int32_t> colours;
        for (int32_t k = 0; k < 8; ++k)
            if (poolOf(k).size() > (two ? 1u : 0u)) colours.push_back(k);
        if (colours.empty()) {
            c.skip = true;
            return;
        }
        const int32_t sub = c.cell.objectSubtype;
        // A colour past 0..7 (or one without exits) is replaced for the case; a skipped case puts it back (the stand
        // writes the cell to the image only for a case it runs).
        const int16_t subWas = c.cell.objectSubtype;
        if (sub < 0 || sub > 7 || poolOf(sub).size() <= (two ? 1u : 0u))
            c.cell.objectSubtype = int16_t(colours[r() % colours.size()]);
        const std::vector<uint32_t>& pool = poolOf(c.cell.objectSubtype);
        // The heroes to place: shown on the map (their cell a hero's entrance of theirs), owned, not the visitor.
        const h3::map::MapBody& body = game.map.map.body;
        auto cellAt = [&](int32_t x, int32_t y, int32_t z) -> int64_t {
            if (x < 0 || y < 0 || z < 0 || x >= body.size || y >= body.size) return -1;
            const int64_t i = (int64_t(z) * body.size + y) * body.size + x;
            return i < int64_t(body.cells.size()) ? i : -1;
        };
        std::vector<int32_t> enemies, friends;
        for (size_t i = 0; i < game.heroes.size(); ++i) {
            const HeroState& o = game.heroes[i];
            if (int32_t(i) == c.heroId || o.owner < 0 || o.owner > 7 || !o.isVisible) continue;
            const int64_t at = cellAt(o.x, o.y, o.z);
            if (at < 0 || size_t(at) == c.ci) continue;
            const h3::map::MapCell& oc = body.cells[size_t(at)];
            if (oc.objectType != o::kHero || oc.setup != uint32_t(i)) continue;
            (h3::game::OnSameTeam(game, o.owner, c.local) ? friends : enemies).push_back(int32_t(i));
        }
        std::shuffle(enemies.begin(), enemies.end(), r);
        std::shuffle(friends.begin(), friends.end(), r);
        const bool all = r() % 2 == 0;
        const bool strong = r() % 3 == 0;
        uint8_t* const cells0 = c.imageCell - c.ci * 0x26;
        // A move as hero::setPosition does it: the old cell gets the object under the hero back, the exit's object
        // goes under the hero, the exit becomes the hero's entrance. Both cells and the hero's fields are kept for the
        // undo.
        struct Placed {
            size_t from, to;
            int32_t hero;
            h3::map::MapCell fromCell, toCell;
            std::array<uint8_t, 0x26> fromImage, toImage;
            int16_t x, y, z;
            uint32_t mixed, underSetup;
            int32_t underType;
            uint8_t underFlag;
        };
        auto placed = std::make_shared<std::vector<Placed>>();
        auto writeCell = [cells0](size_t ci, const h3::map::MapCell& e) {
            uint8_t* ic = cells0 + ci * 0x26;
            std::memcpy(ic, &e.setup, 4);
            std::memcpy(ic + 0x0c, &e.flags, 2);
            std::memcpy(ic + 0x1e, &e.objectType, 4);
            std::memcpy(ic + 0x22, &e.objectSubtype, 2);
        };
        int nEnemy = 0, nFriend = 0;
        const size_t want = all ? pool.size() : 1;
        for (size_t k = 0; k < pool.size() && placed->size() < want; ++k) {
            const uint32_t pt = pool[all ? k : r() % pool.size()];
            // type_point: x bits 0..9, y bits 16..25, z bits 26..29.
            const int32_t x = int32_t(pt & 0x3ff), y = int32_t(pt >> 16 & 0x3ff), z = int32_t(pt >> 26 & 0xf);
            const int64_t ci = cellAt(x, y, z);
            if (ci < 0 || size_t(ci) == c.ci) continue;
            h3::map::MapCell& e = game.map.map.body.cells[size_t(ci)];
            if (e.objectType == o::kHero) continue;
            const bool enemy = !enemies.empty() && (friends.empty() || r() % 3 != 0);
            std::vector<int32_t>& from = enemy ? enemies : friends;
            if (from.empty()) break;
            const int32_t id = from.back();
            from.pop_back();
            HeroState& o = game.heroes[size_t(id)];
            const size_t oi = size_t(cellAt(o.x, o.y, o.z));
            h3::map::MapCell& oc = game.map.map.body.cells[oi];
            Placed pl{oi, size_t(ci), id, oc, e, {}, {}, o.x, o.y, o.z, o.mixedPosition, o.objectBelowSetup,
                      o.objectTypeUnder, o.objectBelowFlag};
            std::memcpy(pl.fromImage.data(), cells0 + oi * 0x26, 0x26);
            std::memcpy(pl.toImage.data(), cells0 + size_t(ci) * 0x26, 0x26);
            placed->push_back(pl);
            // The old cell: the object under the hero (RestoreHeroCell's fields).
            oc.objectType = o.objectTypeUnder;
            oc.setup = o.objectBelowSetup;
            oc.flags = uint16_t((oc.flags & ~kTriggerFlag) | (o.objectBelowFlag & 1 ? kTriggerFlag : 0));
            writeCell(oi, oc);
            // The exit under the hero.
            o.objectTypeUnder = e.objectType;
            o.objectBelowSetup = e.setup;
            o.objectBelowFlag = uint8_t((e.flags & kTriggerFlag) != 0);
            e.objectType = o::kHero;
            e.setup = uint32_t(id);
            e.flags = uint16_t(e.flags | kTriggerFlag);
            writeCell(size_t(ci), e);
            o.x = int16_t(x), o.y = int16_t(y), o.z = int16_t(z);
            o.mixedPosition = (o.mixedPosition & ~0x3fff03ffu) | (pt & 0x3fff03ffu);
            if (enemy && strong) {
                o.armyTypes[0] = 13;  // archangels
                o.armyCounts[0] = 500;
            }
            (enemy ? nEnemy : nFriend)++;
            nmtest::WriteHero(nmtest::HeroAt(c.g, id), o);
        }
        if (placed->empty()) {
            c.cell.objectSubtype = subWas;
            c.skip = true;
            return;
        }
        uint8_t* const g = c.g;
        c.undo = [&game, g, cells0, placed] {
            // Put back the heroes still standing on their exits (a defeated one left the map as the game does it).
            for (auto it = placed->rbegin(); it != placed->rend(); ++it) {
                const Placed& p = *it;
                h3::map::MapCell& e = game.map.map.body.cells[p.to];
                HeroState& o = game.heroes[size_t(p.hero)];
                if (e.objectType != o::kHero || e.setup != uint32_t(p.hero) || o.owner < 0 || !o.isVisible) continue;
                game.map.map.body.cells[p.to] = p.toCell;
                game.map.map.body.cells[p.from] = p.fromCell;
                std::memcpy(cells0 + p.to * 0x26, p.toImage.data(), 0x26);
                std::memcpy(cells0 + p.from * 0x26, p.fromImage.data(), 0x26);
                o.x = p.x, o.y = p.y, o.z = p.z;
                o.mixedPosition = p.mixed;
                o.objectBelowSetup = p.underSetup;
                o.objectTypeUnder = p.underType;
                o.objectBelowFlag = p.underFlag;
                nmtest::WriteHero(nmtest::HeroAt(g, p.hero), o);
            }
        };
        const bool every = placed->size() == pool.size() - (two ? 0u : 0u);
        std::string arm = two ? "two-way" : "one-way";
        arm += nEnemy ? (strong ? " strong enemy" : " enemy") : " friend";
        arm += every ? " on all exits" : " on one exit";
        vt::Tally(arm + (c.human ? " (human)" : " (AI)"));
    };
    for (const char* w : {" (human)", " (AI)"})
        for (const char* a : {"one-way enemy on one exit", "one-way friend on one exit", "one-way enemy on all exits",
                              "two-way enemy on one exit", "two-way strong enemy on one exit"})
            t.required.push_back(std::string(a) + w);
    return t;
}

// ADV-G16: generatorEvent 0x4aba50 combinations: the map's dwellings (generator 1 and 4) with level-0 creatures (they
// join for free) and others in all four slots, stocks 0 / 1 / positive / 32767; the visitor's army full of other
// types / one slot free / the same type held; the owner the visitor / the local player / another / none; no guards;
// human and AI by the stand: the "no creatures", "no room" and "joined" lines together.
// BT-Q8-3: doEventPyramid GOG 0x4a4230 with the cell's spell byte (signed bits 13..20) over all 256 values, a
// guarded pyramid (bit 0) its visitor wins (a strong army; a human's battle won by the stand), Wisdom 0..3, a
// spellbook 3 times in 4. After the battle the original reads akSpellTraits[spell]'s name (+0x10) for both players
// and, with a spellbook, its level (+0x18), then hero::addSpell's two bytes at the raw index. The first case prints the
// probe of the 256 rows: the run-time name pointer and level against the exe file's, and where the pointer lands.
// The address of akSpellTraits.
constexpr ref::Addr kSpellTable = {0x6854a0, 0};
constexpr uint32_t kSpellRow = 0x88, kSpellRows = 81;
// Whether the "name" the pyramid shows for this byte begins in a text pointer of the table itself (the name, its short
// form, the four descriptions): the letters are then heap addresses, others at each start. In the English exe that is
// byte -5 (0x687472, spell 59's descriptions); in GOG's, whose table lies 0x50 lower, no byte.
bool PyramidNameIsPointers(int spell) {
    if (spell >= 0 && spell < int(kSpellRows)) return false;
    constexpr uint32_t kName = 0x10, kNameEnd = 0x18, kDescriptions = 0x78;
    const uint32_t table = kSpellTable;
    const uint32_t name = *reinterpret_cast<const uint32_t*>(uintptr_t(table + uint32_t(spell) * kSpellRow + kName));
    if (name < table || name >= table + kSpellRows * kSpellRow) return false;
    const uint32_t field = (name - table) % kSpellRow;
    return (field >= kName && field < kNameEnd) || field >= kDescriptions;
}
vt::Target PyramidTarget() {
    vt::Target t;
    t.name = "BT-Q8-3 pyramid spell bytes";
    t.seed = 0x4a4230;
    t.types = {o::kPyramid};
    t.acceptAll = true;
    t.moreRounds = 2;
    t.craft = [](vt::Case& c) {
        static bool probed = false;
        if (!probed && std::getenv("H3_PYRAMID_PROBE")) {
            probed = true;
            const uint32_t table = kSpellTable;
            std::printf("  pyramid probe: table %08x (pointer [687f58] %08x)\n", table,
                        *reinterpret_cast<const uint32_t*>(uintptr_t(0x687f58)));
            // Every dword around the table whose run-time value differs from the exe file's (the table's own text
            // pointers at +0x10, +0x14 and +0x78..+0x87 of rows 0..80 are the loader's).
            int differ = 0;
            for (uint32_t a = table - 0x4400u; a < table + 0x4400u; a += 4) {
                const uint8_t* f = c.tables.exe ? c.tables.exe->At(a, 4) : nullptr;
                uint32_t fv = 0;
                if (f) std::memcpy(&fv, f, 4);
                const uint32_t rv = *reinterpret_cast<const uint32_t*>(uintptr_t(a));
                const int64_t off = int64_t(a) - int64_t(table);
                const bool own = off >= 0 && off < 81 * 0x88 &&
                                 (off % 0x88 == 0x10 || off % 0x88 == 0x14 || (off % 0x88 >= 0x78 && off % 0x88 < 0x88));
                if (!f || (fv != rv && !own)) {
                    ++differ;
                    std::printf("  pyramid probe differs at %08x (table %+lld): run time %08x, file %08x%s\n", a,
                                (long long)off, rv, fv, f ? "" : " (no file bytes)");
                }
            }
            std::printf("  pyramid probe: %d dwords differ\n", differ);
            for (int s = -128; s < 128; ++s) {
                const uint32_t row = table + uint32_t(s) * 0x88u;
                const uint32_t name = *reinterpret_cast<const uint32_t*>(uintptr_t(row + 0x10));
                const int32_t level = *reinterpret_cast<const int32_t*>(uintptr_t(row + 0x18));
                const uint8_t* fileRow = c.tables.exe ? c.tables.exe->At(row + 0x10, 12) : nullptr;
                uint32_t fileName = 0;
                int32_t fileLevel = 0;
                if (fileRow) {
                    std::memcpy(&fileName, fileRow, 4);
                    std::memcpy(&fileLevel, fileRow + 8, 4);
                }
                MEMORY_BASIC_INFORMATION mb{};
                std::string where = "unmapped";
                if (name && VirtualQuery(reinterpret_cast<const void*>(uintptr_t(name)), &mb, sizeof mb) &&
                    mb.State == MEM_COMMIT && !(mb.Protect & (PAGE_NOACCESS | PAGE_GUARD))) {
                    where = name >= 0x400000u && name < 0x6b0000u ? "image" : "heap";
                    std::string text;
                    for (const char* p = reinterpret_cast<const char*>(uintptr_t(name)); *p && text.size() < 24; ++p)
                        text += *p >= 0x20 && *p < 0x7f ? *p : '?';
                    std::string ro;
                    const bool readOnly = c.tables.exe && c.tables.exe->ReadOnlyString(name, ro);
                    where += (readOnly ? " ro \"" : " rw \"") + text + "\"";
                    if (c.tables.exe && name >= 0x400000u && name < 0x6b0000u)
                        where += " file \"" + c.tables.exe->CString(name).substr(0, 24) + "\"";
                }
                if (!name) where = "null";
                std::printf("  pyramid probe %4d: name %08x (file %08x) level %d (file %d) %s\n", s, name,
                            fileRow ? fileName : 0xdeadbeefu, level, fileRow ? fileLevel : -999, where.c_str());
            }
        }
        std::mt19937& r = c.r;
        static int next[2] = {0, 0};
        int8_t spell = int8_t(next[c.human ? 1 : 0]++ & 0xff);
        while (PyramidNameIsPointers(spell)) {
            vt::Tally("a name made of heap addresses: left out");
            spell = int8_t(next[c.human ? 1 : 0]++ & 0xff);
        }
        c.cell.setup = (c.cell.setup & 0xffe01ffeu) | 1u | uint32_t(uint8_t(spell)) << 13;
        HeroState& h = c.hero;
        constexpr int32_t kAzureDragon = 132;
        for (int k = 0; k < 7; ++k) {
            h.armyTypes[k] = kAzureDragon;
            h.armyCounts[k] = 500;
        }
        SetSpellbook(h, r() % 4 != 0);
        h.secSkill[kWisdom] = int8_t(r() % 4);
        h.flags &= ~uint32_t(hf::kPyramid);
        const std::string who = c.human ? " (human)" : " (AI)";
        vt::Tally(std::string(spell >= 0 && spell < 70 ? "spell 0..69" : spell >= 70 && spell <= 80 ? "spell 70..80"
                                                                                                      : "spell past the table") + who);
    };
    for (const char* who : {" (human)", " (AI)"})
        for (const char* a : {"spell 0..69", "spell 70..80", "spell past the table"}) t.required.push_back(std::string(a) + who);
    return t;
}

vt::Target DwellingComboTarget() {
    vt::Target t;
    t.name = "ADV-G16 dwelling combinations";
    t.seed = 0x4aba50;
    t.types = {o::kDwelling, o::kDwellingMulti};
    t.retype = false;
    t.craft = [](vt::Case& c) {
        std::mt19937& r = c.r;
        HeroState& h = c.hero;
        const int32_t size = c.game.map.map.body.size;
        const int32_t cx = int32_t(c.ci % size_t(size)), cy = int32_t(c.ci / size_t(size) % size_t(size)),
                      cz = int32_t(c.ci / (size_t(size) * size_t(size)));
        std::vector<h3::map::Dwelling>& dws = c.game.map.map.objects.dwellings;
        uint8_t* const first = reinterpret_cast<uint8_t*>(uintptr_t(h3mtest::U32At(c.g + 0x4e398 + 4)));
        size_t di = dws.size();
        for (size_t k = 0; k < dws.size(); ++k)
            if (dws[k].x == cx && dws[k].y == cy && dws[k].z == cz) di = k;
        if (di == dws.size() || !first) {
            c.skip = true;
            return;
        }
        h3::map::Dwelling& d = dws[di];
        uint8_t* const e = first + 0x5c * di;
        static const int32_t kLevel0[] = {0, 14, 28, 42, 56, 70, 84, 98, 118};
        static const int16_t kStocks[] = {0, 1, 5, 32767, 0, 1};
        const bool multi = c.cell.objectType == o::kDwellingMulti;
        int free = 0, paid = 0, empty = 0;
        for (int k = 0; k < 4; ++k) {
            if (!multi && k > 0) {
                d.creatures[k] = -1;
                d.counts[k] = 0;
                continue;
            }
            const bool level0 = r() % 2 == 0;
            d.creatures[k] = k > 0 && r() % 6 == 0 ? -1 : level0 ? kLevel0[r() % 9] : int32_t(1 + r() % 117);
            d.counts[k] = kStocks[r() % 6];
            if (d.creatures[k] == -1) continue;
            if (d.counts[k] == 0) ++empty;
            else (level0 ? free : paid)++;
        }
        d.guards = h3::map::Army{};
        const int8_t owners[] = {h.owner, int8_t(c.local), int8_t(-1), int8_t(r() % 8)};
        d.owner = uint8_t(owners[r() % 4]);
        std::memcpy(e + 4, d.creatures, 0x10);
        std::memcpy(e + 0x14, d.counts, 8);
        std::memcpy(e + 0x1c, d.guards.types, 0x1c);
        std::memcpy(e + 0x38, d.guards.counts, 0x1c);
        e[0x57] = d.owner;
        // The visitor's army: full of other types, one slot free, or holding a dwelling's type.
        const int army = int(r() % 3);
        for (int k = 0; k < 7; ++k) {
            h.armyTypes[k] = int32_t(119 + (k * 3 + int(r() % 3)) % 26);  // 119..144: no dwelling's level-0 type
            h.armyCounts[k] = int32_t(1 + r() % 20);
        }
        if (army == 1) {
            h.armyTypes[r() % 7] = -1;
        } else if (army == 2 && d.creatures[0] >= 0) {
            h.armyTypes[r() % 7] = d.creatures[0];
        }
        for (int k = 0; k < 7; ++k)
            if (h.armyTypes[k] == -1) h.armyCounts[k] = 0;
        std::string arm = multi ? "multi" : "single";
        arm += free ? " free" : "";
        arm += paid ? " paid" : "";
        arm += empty ? " empty" : "";
        arm += army == 0 ? ", army full" : army == 1 ? ", a slot free" : ", the type held";
        vt::Tally(arm + (c.human ? " (human)" : " (AI)"));
        if (multi) vt::Tally(std::string("multi") + (c.human ? " (human)" : " (AI)"));
        vt::Tally(std::string("owner ") + (d.owner == uint8_t(h.owner) ? "visitor" : d.owner == 0xff ? "none" : "other") +
                  (c.human ? " (human)" : " (AI)"));
    };
    for (const char* w : {" (human)", " (AI)"}) {
        for (const char* a : {"single free, army full", "single free, a slot free", "single paid, a slot free",
                              "single empty, a slot free", "owner visitor", "owner none", "owner other", "multi"})
            t.required.push_back(std::string(a) + w);
    }
    return t;
}

// SP-F41: doEventSpellScroll 0x4a5ea0 with the spell past the 70 spells: the creature abilities 70..80 (their names
// exist), 81, 255, 0x100, 0x7fffffff (the human's message reads akSpellTraits[spell].m_name unchecked past the 81 rows:
// refused by ours), and customised scrolls (bit 31, the map's treasure 0) with the low byte 70..255. Human / AI.
vt::Target ScrollTarget() {
    vt::Target t;
    t.name = "SP-F41 spell scrolls";
    t.seed = 0x4a5ea0;
    t.types = {o::kSpellScroll};
    t.craft = [](vt::Case& c) {
        std::mt19937& r = c.r;
        const std::string who = c.human ? " (human)" : " (AI)";
        const uint32_t k = r() % 8;
        int32_t spell;
        if (k < 2) spell = int32_t(r() % 70);
        else if (k < 5) spell = 70 + int32_t(r() % 11);
        else {
            static const int32_t kPast[] = {81, 82, 127, 255, 0x100, 0x7fffffff};
            spell = kPast[r() % 6];
        }
        const bool custom = !c.game.map.map.objects.treasures.empty() && r() % 3 == 0;
        if (custom) {
            spell &= 0xff;
            c.cell.setup = 0x80000000u | uint32_t(spell);  // the treasure 0
        } else {
            c.cell.setup = uint32_t(spell);
        }
        vt::Tally(std::string(spell < 70 ? "spell" : spell <= 80 ? "spell 70..80" : "spell past the traits") +
                  (custom ? " custom" : "") + who);
    };
    t.required = {"spell (human)", "spell 70..80 (human)", "spell past the traits (human)", "spell (AI)",
                  "spell 70..80 (AI)", "spell past the traits (AI)"};
    return t;
}

// AI-18 (re/tasks/ai.md): doEventWanderingMonster's join / bribe / flee / fight answer (GOG 0x4a79c0; the AI's
// aiJoinDecision and aiBribeMonsters behind it) over a grid on the maps' own wandering monsters: the disposition
// (setup bits 12..16) 0 compliant .. 4 hostile, 10 (the savage value) and the hacked -16, -1, 15; the "never flees" bit
// (0x20000); the stack's count 1 / 5 / 20 / 100 / 500 / 4095 (with the hero's army: the force modifier's ratios from far
// above to far below); the visitor's Diplomacy 0..3; the owner's gold 0 or 50000 (a bribe paid or not). Human / AI by
// the stand (the AI's answers are the target; the human's dialogs ride along). The answer, the army, the gold, the
// map and the RNG compared by the stand.
vt::Target JoinTarget() {
    vt::Target t;
    t.name = "AI-18 monster answers";
    t.seed = 0x4a79c0;
    t.types = {o::kMonster};
    t.retype = false;
    t.craft = [](vt::Case& c) {
        std::mt19937& r = c.r;
        static const int32_t kDispositions[] = {0, 1, 2, 3, 4, 10, -16, -1, 15};
        static const uint32_t kCounts[] = {1, 5, 20, 100, 500, 4095};
        const int32_t disposition = kDispositions[r() % 9];
        const bool neverFlees = r() % 3 == 0;
        const uint32_t count = kCounts[r() % 6];
        const int32_t diplomacy = int32_t(r() % 4);
        const bool rich = r() % 2 == 0;
        c.cell.setup = (c.cell.setup & ~0x3ffffu) | count | (uint32_t(disposition) & 0x1f) << 12 |
                       (neverFlees ? 0x20000u : 0u);
        c.hero.secSkill[4] = int8_t(diplomacy);  // Diplomacy
        SetResource(c, 6, rich ? 50000 : 0);
        const std::string who = c.human ? " (human)" : " (AI)";
        vt::Tally("disposition " + std::to_string(disposition) + who);
        vt::Tally("diplomacy " + std::to_string(diplomacy) + who);
        vt::Tally(std::string(neverFlees ? "never flees" : "may flee") + (rich ? ", rich" : ", poor") + who);
    };
    for (int d : {0, 1, 2, 3, 4, 10, -16, -1, 15}) t.required.push_back("disposition " + std::to_string(d) + " (AI)");
    for (int d = 0; d < 4; ++d) t.required.push_back("diplomacy " + std::to_string(d) + " (AI)");
    for (const char* a : {"never flees, rich", "never flees, poor", "may flee, rich", "may flee, poor"})
        t.required.push_back(std::string(a) + " (AI)");
    return t;
}

// ADV-G10: doEventCreatureBank 0x4a15a0, doEventDragonCity 0x4a2140, the undead lairs 0x4ac490 and creatureBankEvent
// 0x4abdc0 over crafted bank records (game +0x4e3d8, 0x6c each; ours and the image's written together, put back after
// the visit): the reward count 0 / 1 / 2 / 100 / 255 (tested signed: none); the reward type valid / -1 / past the
// table; 0..4 artifacts with the backpack full or not; each resource 0 / negative / positive / huge; the guards: one
// of one (the singular leader name), every slot set, a type with count 0 (guard total 0), two leaders of equal AI
// value; the empty bit; the cell visited by the player before; the visitor's army full of other types (the join
// window / aiJoinDecision). The answers (accept / decline, the AI's value <= 0) and the battle's outcome are the
// stand's scripted draws. Human / AI by the stand.
int32_t g_vtBankArtifacts[4];
void VtPointVector(uint8_t* v, void* data, size_t bytes) {
    const uint32_t first = uint32_t(uintptr_t(data)), last = first + uint32_t(bytes);
    std::memcpy(v + 4, &first, 4);
    std::memcpy(v + 8, &last, 4);
    std::memcpy(v + 0xc, &last, 4);
}
vt::Target BankTarget() {
    vt::Target t;
    t.name = "ADV-G10 creature banks";
    t.seed = 0x4a15a0;
    t.types = {o::kCreatureBank, o::kDerelictShip, o::kDragonUtopia, o::kCrypt, o::kShipwreck};
    t.retype = false;
    t.moreRounds = 2;
    t.moreVisits = 8;
    t.craft = [](vt::Case& c) {
        std::mt19937& r = c.r;
        std::vector<h3::map::CreatureBank>& banks = c.game.lists.creatureBanks;
        const uint32_t bi = (c.cell.setup >> 13) & 0xfff;
        const uint32_t base = h3mtest::U32At(c.g + 0x4e3d8 + 4);
        if (bi >= banks.size() || !base) {
            c.skip = true;
            return;
        }
        uint8_t* e = reinterpret_cast<uint8_t*>(uintptr_t(base)) + 0x6c * bi;
        h3::map::CreatureBank& bank = banks[bi];
        const h3::map::CreatureBank was = bank;
        std::array<uint8_t, 0x6c> imageWas{};
        std::memcpy(imageWas.data(), e, 0x6c);
        h3::map::NewMapGame& game = c.game;
        HeroState& h = c.hero;
        const HeroState heroWas = h;
        uint8_t* const g = c.g;
        const int32_t id = c.heroId;
        c.undo = [&game, bi, was, imageWas, e] {
            if (bi < game.lists.creatureBanks.size()) game.lists.creatureBanks[bi] = was;
            std::memcpy(e, imageWas.data(), 0x6c);
        };
        (void)heroWas, (void)g, (void)id;
        const std::string who = c.human ? " (human)" : " (AI)";
        const std::vector<h3::game::CreatureInfo>& cr = *c.tables.creatures;
        auto someType = [&] { return int32_t(r() % std::min<size_t>(cr.size(), 118)); };
        // The cell: the empty bit one time in six, visited by the player's team before one time in four.
        c.cell.setup &= ~0x2000000u;
        if (r() % 6 == 0) {
            c.cell.setup |= 0x2000000u;
            vt::Tally("empty" + who);
        }
        if (r() % 4 == 0) {
            h3::adv::SetCellVisited(c.game, c.cell.setup, h.owner);
            vt::Tally("visited before" + who);
        }
        // The guards.
        switch (r() % 5) {
        case 0: {  // one guard of one: the leader's singular name
            bank.guards = h3::map::Army{};
            bank.guards.types[size_t(r() % 7)] = someType();
            for (int k = 0; k < 7; ++k) bank.guards.counts[k] = bank.guards.types[k] == -1 ? 0 : 1;
            vt::Tally("guard total 1" + who);
            break;
        }
        case 1:  // every slot
            for (int k = 0; k < 7; ++k) bank.guards.types[k] = someType(), bank.guards.counts[k] = int32_t(1 + r() % 40);
            vt::Tally("all guard slots" + who);
            break;
        case 2: {  // a type with count 0 (the guard total 0 when it is the only one)
            const bool only = r() % 2 == 0;
            if (only) bank.guards = h3::map::Army{};
            const int k = int(r() % 7);
            bank.guards.types[k] = someType();
            bank.guards.counts[k] = 0;
            vt::Tally(std::string(only ? "guard total 0" : "a guard of count 0") + who);
            break;
        }
        case 3: {  // two leaders of equal AI value (the same type twice)
            bank.guards = h3::map::Army{};
            const int32_t type = someType();
            bank.guards.types[1] = type, bank.guards.counts[1] = int32_t(1 + r() % 20);
            bank.guards.types[4] = type, bank.guards.counts[4] = int32_t(1 + r() % 20);
            bank.guards.types[2] = int32_t(r() % 2 ? someType() : -1);
            bank.guards.counts[2] = bank.guards.types[2] == -1 ? 0 : 3;
            vt::Tally("equal leaders" + who);
            break;
        }
        default:
            vt::Tally("map's guards" + who);
            break;
        }
        // The reward creatures.
        static const uint8_t kCounts[] = {0, 1, 2, 100, 255, 1, 3};
        bank.rewardCount = kCounts[r() % 7];
        const uint32_t typeKind = r() % 8;
        if (typeKind == 0) bank.rewardType = -1;
        else if (typeKind == 1) bank.rewardType = r() % 2 ? 151 : 200;
        else bank.rewardType = someType();
        if (bank.rewardCount == 0) vt::Tally("reward count 0" + who);
        else if (bank.rewardCount == 255) vt::Tally("reward count 255" + who);
        else if (typeKind < 2) vt::Tally("reward type odd" + who);
        else vt::Tally("reward creatures" + who);
        // The artifacts (0..4), the backpack full one time in two.
        const int arts = int(r() % 5);
        for (int k = 0; k < arts; ++k) g_vtBankArtifacts[k] = int32_t(7 + r() % 137);
        bank.artifacts.assign(g_vtBankArtifacts, g_vtBankArtifacts + arts);
        const bool full = arts > 0 && r() % 2 == 0;
        if (arts > 0) FillBackpack(h, full);
        vt::Tally(std::to_string(arts) + " artifacts" + (full ? ", backpack full" : "") + who);
        // The resources.
        static const int32_t kRes[] = {0, 0, -5, 100, 0x7fffffff, -0x7fffffff, 5000, 1};
        const uint32_t resKind = r() % 4;
        for (int k = 0; k < 7; ++k)
            bank.resources[size_t(k)] = resKind == 0 ? 0 : resKind == 1 ? kRes[r() % 8] : resKind == 2 ? (k == 6 ? 4000 : 0) : bank.resources[size_t(k)];
        if (resKind == 1) SetResource(c, int(r() % 7), ResourceEdge(r));
        vt::Tally(std::string(resKind == 0 ? "no resources" : resKind == 1 ? "resources edges" : resKind == 2 ? "only gold" : "map's resources") + who);
        // The visitor's army full of other types one time in three (the join window / aiJoinDecision).
        if (r() % 3 == 0) {
            for (int k = 0; k < 7; ++k) {
                int32_t type = someType();
                if (type == bank.rewardType) type = (type + 1) % 118;
                h.armyTypes[k] = type;
                h.armyCounts[k] = int32_t(1 + r() % 30);
            }
            vt::Tally("army full" + who);
        }
        std::memcpy(e, bank.guards.types, 0x1c);
        std::memcpy(e + 0x1c, bank.guards.counts, 0x1c);
        std::memcpy(e + 0x38, bank.resources.data(), 0x1c);
        std::memcpy(e + 0x54, &bank.rewardType, 4);
        e[0x58] = bank.rewardCount;
        VtPointVector(e + 0x5c, g_vtBankArtifacts, 4 * size_t(arts));
        vt::Tally("type " + std::to_string(c.cell.objectType));
    };
    for (const char* w : {" (human)", " (AI)"})
        for (const char* a : {"empty", "visited before", "guard total 1", "all guard slots", "equal leaders",
                              "reward count 0", "reward count 255", "reward type odd", "reward creatures", "0 artifacts",
                              "4 artifacts, backpack full", "no resources", "resources edges", "only gold", "army full"})
            t.required.push_back(std::string(a) + w);
    return t;
}

// ADV-G13: monstersGiveReward 0x4a6b30, monstersSellOut 0x4a7250, monstersJoin 0x4a7000 and doWanderingMonsterResult
// 0x4a7740 on the maps' own wandering monsters made customised (bit 31, the record of bits 19..26): the records are a
// table of four (ours and the image's NewfullMap +0x40 vector pointed at it for the visit, put back after; empty
// messages), each an artifact -1 / valid with the backpack full or not and every resource zero / negative / positive.
// The answer is steered: a strong visitor (seven stacks of Archangels: the force modifier 11) with Diplomacy 1..3 and the
// disposition 0 (join) or Diplomacy + 2 (sell out for gold) with the owner's gold at the cost or one below (the AI's
// aiBribeMonsters both ways); a weak visitor (one Pikeman against thousands: the force -3) with the disposition
// Diplomacy - 3 (join, wantToFight 1) or Diplomacy - 4 (wantToFight 0): a human's decline is insulted or not; a
// fight (the disposition 15 against a weak visitor). The monster's type is not the visitor's kin (like 0).
uint8_t g_vtMonsterRecords[4 * 0x30];
vt::Target MonsterRewardTarget() {
    vt::Target t;
    t.name = "ADV-G13 monster rewards and bribes";
    t.seed = 0x4a6b30;
    t.types = {o::kMonster};
    t.retype = false;
    t.moreRounds = 1;
    t.moreVisits = 4;
    t.craft = [](vt::Case& c) {
        std::mt19937& r = c.r;
        HeroState& h = c.hero;
        const std::string who = c.human ? " (human)" : " (AI)";
        const int32_t type = int16_t(c.cell.objectSubtype);
        if (type < 14 || type > 117) {  // not the Archangels' kin, inside the table
            c.skip = true;
            return;
        }
        std::vector<h3::map::MonsterMessage>& list = c.game.map.map.objects.monsterMessages;
        uint8_t* const vec = c.g + h3mtest::o::kFullMap + 0x40;
        const std::vector<h3::map::MonsterMessage> listWas = list;
        std::array<uint8_t, 0x10> vecWas{};
        std::memcpy(vecWas.data(), vec, 0x10);
        h3::map::NewMapGame& game = c.game;
        c.undo = [&game, listWas, vecWas, vec] {
            game.map.map.objects.monsterMessages = listWas;
            std::memcpy(vec, vecWas.data(), 0x10);
        };
        list.assign(4, h3::map::MonsterMessage{});
        std::memset(g_vtMonsterRecords, 0, sizeof g_vtMonsterRecords);
        static const int32_t kRes[] = {0, 0, 0, -1, -1000, 1, 500, 0x7fffffff};
        bool artifact = false, negative = false, positive = false;
        for (int k = 0; k < 4; ++k) {
            h3::map::MonsterMessage& m = list[size_t(k)];
            m.artifact = r() % 2 ? int32_t(7 + r() % 137) : -1;
            for (int j = 0; j < 7; ++j) m.resources[j] = r() % 3 ? 0 : kRes[r() % 8];
            uint8_t* e = g_vtMonsterRecords + 0x30 * k;
            std::memcpy(e + 0x10, m.resources, 0x1c);
            std::memcpy(e + 0x2c, &m.artifact, 4);
        }
        VtPointVector(vec, g_vtMonsterRecords, sizeof g_vtMonsterRecords);
        const uint32_t index = r() % 4;
        {
            const h3::map::MonsterMessage& m = list[index];
            artifact = m.artifact != -1;
            for (const int32_t q : m.resources) negative |= q < 0, positive |= q > 0;
        }
        const bool full = artifact && r() % 2 == 0;
        FillBackpack(h, full);
        int32_t diplomacy = int32_t(1 + r() % 3);
        const uint32_t kind = r() % 6;
        uint32_t count;
        int32_t disposition;
        std::string arm;
        if (kind < 3) {  // strong visitor: join or sell out
            for (int k = 0; k < 7; ++k) h.armyTypes[k] = 13, h.armyCounts[k] = 100;
            count = 1 + r() % 20;
            const bool sell = kind != 0;
            disposition = sell ? diplomacy + 2 : 0;
            if (sell) {
                const int32_t cost = (*c.tables.creatures)[size_t(type)].cost[6] * int32_t(count);
                const bool short1 = r() % 2 == 0;
                SetResource(c, 6, cost - (short1 ? 1 : 0));
                arm = std::string("sell out, gold ") + (short1 ? "cost - 1" : "cost");
            } else {
                arm = "join";
            }
        } else if (kind < 5) {  // weak visitor: join, wantToFight 1 / 0
            for (int k = 0; k < 7; ++k) h.armyTypes[k] = -1, h.armyCounts[k] = 0;
            h.armyTypes[0] = 0, h.armyCounts[0] = 1;
            count = 2000 + r() % 2000;
            const int32_t eff = c.human && c.game.difficulty == 0 ? std::min(3, diplomacy + 1) : diplomacy;
            const bool want = kind == 3;
            disposition = eff - 3 - (want ? 0 : 1);
            arm = want ? "join, want to fight" : "join, no fight wanted";
        } else {  // a fight
            for (int k = 0; k < 7; ++k) h.armyTypes[k] = -1, h.armyCounts[k] = 0;
            h.armyTypes[0] = 13, h.armyCounts[0] = int32_t(1 + r() % 200);
            count = 1 + r() % 30;
            disposition = 15;
            diplomacy = 0;
            arm = "fight";
        }
        h.secSkill[4] = int8_t(diplomacy);
        c.cell.setup = 0x80000000u | index << 19 | (uint32_t(disposition) & 0x1f) << 12 | count;
        vt::Tally(arm + who);
        vt::Tally(std::string(artifact ? (full ? "artifact, backpack full" : "artifact") : "no artifact") + who);
        if (negative) vt::Tally("negative resource" + who);
        if (positive) vt::Tally("positive resource" + who);
    };
    for (const char* w : {" (human)", " (AI)"})
        for (const char* a : {"sell out, gold cost - 1", "sell out, gold cost", "join", "join, want to fight",
                              "join, no fight wanted", "fight", "artifact, backpack full", "artifact", "no artifact",
                              "negative resource", "positive resource"})
            t.required.push_back(std::string(a) + w);
    return t;
}

// ADV-G12: advManager::combatMonsterEvent 0x4ac580 called directly on both sides (the target's ours / image in place
// of the dispatch) on a monster's cell (the map's or a host retyped): the first type with numMons {1, 2, 6, 7, 8, 100,
// 4095}; type2 / type3 absent or present with numGroups2 / numGroups3 0..6 (kReorder's rows); the visitor's army sized
// so the ratio of its AI value over the monsters' lands just below / at / above each threshold (3, 2, 1.5, 1, 0.67,
// 0.5); the upgrade roll Range(1, 100) (the seed is the cell's point: tallied by our own draw). The returned winner and
// the first type's survivors compared here; the army handed to doCombat (a human's battle record), the RNG state,
// lastSeed and the rest by the stand. More than 7 stacks (unreachable from the game's callers: the pyramid's 2 golem
// stacks leave at most 5) and the reorder past its rows are refused by ours (counted).
struct CmeArgs {
    int32_t type = -1, number = 0, type2 = -1, number2 = 0, groups2 = 0, type3 = -1, number3 = 0, groups3 = 0;
    int32_t oursNumber = 0, oursWinner = 0, imageNumber = 0, imageWinner = 0;
    bool oursRan = false;
};
CmeArgs g_cme;
constexpr ref::Addr kCombatMonsterEvent = {0x4ac270, 0};  // thiscall advManager::combatMonsterEvent
vt::Target CombatMonsterTarget() {
    vt::Target t;
    t.name = "ADV-G12 combatMonsterEvent group splits";
    t.seed = 0x4ac580;
    t.types = {o::kMonster};
    t.moreVisits = 8;
    t.craft = [](vt::Case& c) {
        std::mt19937& r = c.r;
        HeroState& h = c.hero;
        const std::vector<h3::game::CreatureInfo>& cr = *c.tables.creatures;
        const std::string who = c.human ? " (human)" : " (AI)";
        auto someType = [&] { return int32_t(r() % std::min<size_t>(cr.size(), 118)); };
        static const int32_t kNums[] = {1, 2, 6, 7, 8, 100, 4095};
        CmeArgs a;
        a.type = someType();
        a.number = kNums[r() % 7];
        const uint32_t kind = r() % 4;  // 0: one type, 1: + type2, 2: + type3, 3: both
        if (kind & 1) a.type2 = someType(), a.number2 = kNums[r() % 7], a.groups2 = int32_t(r() % 7);
        if (kind & 2) a.type3 = someType(), a.number3 = kNums[r() % 7], a.groups3 = int32_t(r() % 7);
        // The extra types' groups mostly leave room (the first type's stacks at least 1).
        if (kind == 3 && r() % 4 != 0)
            while (a.groups2 + a.groups3 > 5) (a.groups2 > a.groups3 ? a.groups2 : a.groups3)--;
        uint32_t monsters = uint32_t(cr[size_t(a.type)].aiValue) * uint32_t(a.number);
        if (a.type2 != -1) monsters += uint32_t(cr[size_t(a.type2)].aiValue) * uint32_t(a.number2);
        if (a.type3 != -1) monsters += uint32_t(cr[size_t(a.type3)].aiValue) * uint32_t(a.number3);
        // The visitor's army: one type, its count set for the ratio at a threshold -1 / 0 / +1 creature, else 1..7
        // stacks of any size.
        static const double kThr[] = {3.0, 2.0, 1.5, 1.0, 0.67, 0.5};
        for (int k = 0; k < 7; ++k) h.armyTypes[k] = -1, h.armyCounts[k] = 0;
        const int32_t mine = someType();
        const int32_t unit = std::max(1, cr[size_t(mine)].aiValue);
        if (r() % 4 != 0) {
            const int ti = int(r() % 6);
            const int64_t want = int64_t(std::ceil(kThr[ti] * double(int32_t(monsters)) / double(unit))) + int64_t(r() % 3) - 1;
            h.armyTypes[0] = mine;
            h.armyCounts[0] = int32_t(std::max<int64_t>(1, std::min<int64_t>(want, 0x7fffffff)));
            vt::Tally("ratio at " + std::to_string(ti));
        } else {
            for (int k = 0, n = int(1 + r() % 7); k < n; ++k) h.armyTypes[k] = someType(), h.armyCounts[k] = int32_t(1 + r() % 500);
            vt::Tally("any army");
        }
        // The roll (the seed of the cell's point, as both sides draw it).
        const int32_t size = c.game.map.map.body.size;
        const uint32_t px = uint32_t(c.ci % size_t(size)), py = uint32_t(c.ci / size_t(size) % size_t(size)),
                       pz = uint32_t(c.ci / (size_t(size) * size_t(size)));
        h3::Random roll;
        roll.Seed(px * 0x3c907u + pz * 0x4bb5fu + py * 0x4386du + 0x25ea7u);
        const int chance = roll.Range(1, 100);
        vt::Tally(chance <= 20 ? "roll <= 20" : chance >= 80 ? "roll >= 80" : "roll between");
        const int over = (a.type2 != -1 ? a.groups2 : 0) + (a.type3 != -1 ? a.groups3 : 0);
        vt::Tally(std::string(kind == 0 ? "one type" : kind == 1 ? "type2" : kind == 2 ? "type3" : "type2 and type3") +
                  (over > 5 ? ", many groups" : "") + who);
        vt::Tally("number " + std::to_string(a.number));
        for (int k = 0; k < 7; ++k) if (over == k && kind) vt::Tally("other groups " + std::to_string(k));
        g_cme = a;
    };
    t.ours = [](h3::adv::VisitWorld& w, int32_t hero, h3::map::MapCell* cell, uint32_t point, bool human) {
        g_cme.oursNumber = g_cme.number;
        g_cme.oursWinner = 0;
        g_cme.oursRan = true;
        return h3::adv::CombatMonsterEventDirect(w, hero, cell, point, human, g_cme.type, g_cme.oursNumber, g_cme.type2,
                                                 g_cme.number2, g_cme.groups2, g_cme.type3, g_cme.number3,
                                                 g_cme.groups3, g_cme.oursWinner);
    };
    t.image = [](void* adv, void* hero, void* cell, uint32_t point, bool) {
        g_cme.imageNumber = g_cme.number;
        g_cme.imageWinner = ref::CallThis<int32_t>(kCombatMonsterEvent, adv, hero, g_cme.type, &g_cme.imageNumber, cell,
                                                   point, g_cme.type2, g_cme.number2, g_cme.groups2, g_cme.type3,
                                                   g_cme.number3, g_cme.groups3);
        return true;
    };
    t.check = [] {
        if (g_cme.oursNumber != g_cme.imageNumber)
            return "survivors " + std::to_string(g_cme.oursNumber) + " vs " + std::to_string(g_cme.imageNumber);
        if (g_cme.oursWinner != g_cme.imageWinner)
            return "winner " + std::to_string(g_cme.oursWinner) + " vs " + std::to_string(g_cme.imageWinner);
        return std::string();
    };
    for (int k = 0; k < 6; ++k) t.required.push_back("ratio at " + std::to_string(k));
    for (const char* a : {"roll <= 20", "roll >= 80", "roll between", "number 1", "number 4095"}) t.required.push_back(a);
    for (int k = 0; k < 7; ++k) t.required.push_back("other groups " + std::to_string(k));
    for (const char* w : {" (human)", " (AI)"})
        for (const char* a : {"one type", "type2", "type3", "type2 and type3"}) t.required.push_back(std::string(a) + w);
    return t;
}

// ADV-G15: advManager::townEvent 0x4aafd0's victory and loss arms on the maps' own towns: the victory "transport the
// artifact" at this town (mapInfo +0x30, at game +0x1f86c; applies to the computers) with the carrier (the current
// hero) holding the artifact, all parts of a combination (the local player wins), or neither; the loss "lose the town"
// at this town; the garrison emptied (with a garrison hero: its army; the town taken without a battle: heroLoses, the
// claim, destroyExtraCapitol, checkForDefeatedTownLoss, checkEndGame, then the transport check); the current hero the
// visitor or another of the player's (townEvent's getCurrHero is the left side). checkEndGame returns at once on both
// sides (quietEndGame): the met conditions' flags are compared. Headers put back after; the towns keep the visit's
// changes (the claim updates the players' lists).
vt::Target TownTarget() {
    vt::Target t;
    t.name = "ADV-G15 townEvent victory and loss arms";
    t.seed = 0x4aafd0;
    t.types = {o::kTown};
    t.retype = false;
    t.moreVisits = 8;
    t.moreRounds = 1;
    t.craft = [](vt::Case& c) {
        std::mt19937& r = c.r;
        h3::map::NewMapGame& game = c.game;
        uint8_t* const g = c.g;
        if (c.cell.setup >= game.towns.size()) {
            c.skip = true;
            return;
        }
        const size_t ti = c.cell.setup;
        h3::game::TownState& town = game.towns[ti];
        const std::string who = c.human ? " (human)" : " (AI)";
        // The current hero: the visitor two times in three, else another hero of the player (the player's list).
        h3::map::PlayerState& ps = game.players[size_t(c.player)];
        int32_t current = ps.currentHero;
        if (r() % 3 != 0) {
            current = c.heroId;
        } else {
            for (int k = 0; k < ps.heroCount && k < 8; ++k)
                if (ps.heroes[size_t(k)] >= 0 && ps.heroes[size_t(k)] != c.heroId) current = ps.heroes[size_t(k)];
        }
        if (current < 0 || size_t(current) >= game.heroes.size()) current = c.heroId;
        ps.currentHero = current;
        std::memcpy(nmtest::PlayerAt(g, c.player) + 4, &current, 4);
        vt::Tally(std::string(current == c.heroId ? "current is the visitor" : "current another") + who);
        HeroState& carrier = current == c.heroId ? c.hero : game.heroes[size_t(current)];
        // The garrison emptied one time in two (a garrison hero's army instead when there is one).
        const bool sameTeam = h3::game::OnSameTeam(game, town.owner, c.local);
        if (r() % 2) {
            if (town.garrisonHero >= 0 && size_t(town.garrisonHero) < game.heroes.size()) {
                HeroState& gh = game.heroes[size_t(town.garrisonHero)];
                for (int k = 0; k < 7; ++k) gh.armyTypes[k] = -1, gh.armyCounts[k] = 0;
                nmtest::WriteHero(nmtest::HeroAt(g, town.garrisonHero), gh);
                vt::Tally("garrison hero emptied" + who);
            } else {
                vt::Tally("garrison emptied" + who);
            }
            for (int k = 0; k < 7; ++k) town.garrisonTypes[k] = -1, town.garrisonCounts[k] = 0;
            nmtest::WriteTown(g, ti, town);
        }
        if (town.visitingHero >= 0) vt::Tally("visiting hero" + who);
        if (town.garrisonHero >= 0) vt::Tally("garrison hero" + who);
        vt::Tally(std::string(sameTeam ? (town.owner == c.local ? "own town" : "allied town") : "enemy town") + who);
        // The header's conditions (put back after).
        h3::map::MapHeader& hd = game.map.header;
        std::array<uint8_t, 0x70> ourWas{}, imageWas{};
        for (uint32_t k = 0; k < 0x70; ++k) ourWas[k] = hd.U8(0x30 + k);
        std::memcpy(imageWas.data(), g + 0x1f86c + 0x30, 0x70);
        c.undo = [&game, g, ourWas, imageWas] {
            for (uint32_t k = 0; k < 0x70u; ++k) game.map.header.SetU8(0x30 + k, ourWas[k]);
            std::memcpy(g + 0x1f86c + 0x30, imageWas.data(), 0x70);
        };
        bool quiet = false;
        if (r() % 4 != 0) {
            hd.SetU8(0x30, uint8_t(h3::game::kVictoryTransportArtifact));
            hd.SetU8(0x31, uint8_t(r() % 2));
            hd.SetU8(0x32, 1);
            hd.SetI32(0x48, town.x), hd.SetI32(0x4c, town.y), hd.SetI32(0x50, town.z & 0xf);
            hd.SetU8(0x78, 0), hd.SetU8(0x79, 0xff);
            const uint32_t how = r() % 3;
            int32_t art;
            if (how == 2) {
                const h3::game::CombinationArtifact& combo =
                    h3::game::kCombinationArtifacts[r() % h3::game::kCombinationArtifactCount];
                art = combo.id;
                // Every part into the backpack (the combination itself not held).
                int slot = 0;
                for (int32_t a = 0; a < 32 * int32_t(h3::game::kArtifactSetWords) && slot < 60; ++a)
                    if (combo.parts[a / 32] >> (a % 32) & 1) carrier.backpack[slot++] = {a, -1};
                carrier.backpackCount = uint8_t(slot);
                vt::Tally("transport, all parts" + who);
            } else {
                art = int32_t(7 + r() % 120);
                if (how == 1) {
                    carrier.backpack[0] = {art, -1};
                    if (carrier.backpackCount == 0) carrier.backpackCount = 1;
                    vt::Tally("transport, carried" + who);
                } else {
                    vt::Tally("transport, not carried" + who);
                }
            }
            hd.SetI32(0x34, art);
            quiet = true;
        }
        if (r() % 3 == 0) {
            hd.SetU8(0x7c, uint8_t(h3::game::kLossTown));
            hd.SetI32(0x80, town.x), hd.SetI32(0x84, town.y), hd.SetI32(0x88, town.z & 0xf);
            hd.SetU8(0x9e, 0);
            vt::Tally("lose this town" + who);
            quiet = true;
        }
        for (uint32_t k = 0; k < 0x70; ++k) g[0x1f86c + 0x30 + k] = hd.U8(0x30 + k);
        if (current != c.heroId) nmtest::WriteHero(nmtest::HeroAt(g, current), carrier);
        if (quiet) c.quietEndGame();
    };
    for (const char* w : {" (human)", " (AI)"})
        for (const char* a : {"current is the visitor", "current another", "garrison emptied", "own town", "enemy town",
                              "transport, all parts", "transport, carried", "transport, not carried", "lose this town"})
            t.required.push_back(std::string(a) + w);
    t.required.push_back("garrison hero (AI)");
    return t;
}

// ADV-G11: the visits' network sends in Diff_ObjectVisits_Net's mode: every sendMapChange of the image (trapped at its
// entry; ours records each change) with the visits' transmits and doCombat's records, on the objects whose visits send:
// the pickups (resource, campfire, flotsam, sea chest, survivor, artifact, scholar, Pandora's box), prisons, shipyards,
// mines and dwellings (claims), the cover of darkness, monsters, border guards. g_thisNetGotAdventureControl 1 or 0
// (quietEndGame) for the visit. The records are compared in order by the stand.
vt::Target NetSendTarget() {
    vt::Target t;
    t.name = "ADV-G11 network sends of the visits";
    t.seed = 0x482390;
    t.net = true;
    t.types = {o::kResource, o::kCampfire, o::kFlotsam, o::kSeaChest, o::kShipwreckSurvivor, o::kArtifact, o::kScholar,
               o::kPandorasBox, o::kPrison, o::kShipyard, o::kMine, o::kDwelling, o::kDwellingMulti,
               o::kCoverOfDarkness, o::kMonster, o::kBorderGuard};
    t.retypeTo = {o::kCampfire, o::kFlotsam, o::kSeaChest, o::kShipwreckSurvivor, o::kScholar, o::kCoverOfDarkness};
    t.moreVisits = 4;
    t.craft = [](vt::Case& c) {
        const std::string who = c.human ? " (human)" : " (AI)";
        const bool control = c.r() % 2 == 0;
        if (!control) c.quietEndGame();
        vt::Tally("type " + std::to_string(c.cell.objectType) + who);
        vt::Tally(std::string(control ? "adventure control" : "no adventure control") + who);
    };
    for (const char* w : {" (human)", " (AI)"}) {
        for (const int32_t type : {o::kCampfire, o::kFlotsam, o::kSeaChest, o::kShipwreckSurvivor, o::kScholar,
                                   o::kCoverOfDarkness, o::kMonster, o::kMine})
            t.required.push_back("type " + std::to_string(type) + w);
        t.required.push_back(std::string("adventure control") + w);
        t.required.push_back(std::string("no adventure control") + w);
    }
    return t;
}

// ADV-G17: doCombat 0x4ad470's remote and odd arms in Diff_ObjectVisits_Net's mode (the remote message's winner -1..1
// and past it, retreat / surrender, the owners, a town without a right hero: the stand's draws) over the fights:
// monsters, heroes, towns; the visitor given Necromancy 1..3 one time in two (the raised creatures of a won battle:
// 1 or many, the stand's draw) - the local human's arm when the visitor's player is the local one; a town's garrison
// hero (heroLoses' sound by the right hero's owner); an ownerless visitor against a town one time in eight (doCombat
// runs; hero::deallocate of an unowned hero refuses later: ADV-F40 / ADV-F10's class).
vt::Target NetCombatTarget() {
    vt::Target t;
    t.name = "ADV-G17 doCombat remote and odd arms";
    t.seed = 0x4ad470;
    t.net = true;
    t.types = {o::kMonster, o::kHero, o::kTown};
    t.retype = false;
    t.moreVisits = 4;
    t.craft = [](vt::Case& c) {
        std::mt19937& r = c.r;
        HeroState& h = c.hero;
        const std::string who = c.human ? " (human)" : " (AI)";
        if (r() % 2) {
            h.secSkill[12] = int8_t(1 + r() % 3);  // Necromancy
            vt::Tally(std::string(c.human && c.player == c.local ? "necromancy, local human" : "necromancy") + who);
        }
        if (c.cell.objectType == o::kTown && c.cell.setup < c.game.towns.size()) {
            const h3::game::TownState& town = c.game.towns[c.cell.setup];
            if (town.garrisonHero >= 0) vt::Tally("town with a garrison hero" + who);
            if (town.visitingHero < 0 && town.garrisonHero < 0) vt::Tally("town without heroes" + who);
            // townEvent's left side is g_currentPlayer's current hero (getCurrHero): the visitor (else the original's
            // NULL read: our refusal), put back after.
            uint8_t* const g = c.g;
            h3::map::NewMapGame& game = c.game;
            const int32_t p = c.player, id = c.heroId;
            int32_t current = -1;
            if (p >= 0 && p < 8) {
                current = game.players[size_t(p)].currentHero;
                game.players[size_t(p)].currentHero = id;
                std::memcpy(nmtest::PlayerAt(g, p) + 4, &id, 4);
            }
            const int8_t was = h.owner;
            const bool ownerless = r() % 8 == 0;
            if (ownerless) {
                h.owner = -1;
                vt::Tally("ownerless visitor at a town" + who);
            }
            c.undo = [&h, &game, g, p, id, was, current, ownerless] {
                if (p >= 0 && p < 8) {
                    game.players[size_t(p)].currentHero = current;
                    std::memcpy(nmtest::PlayerAt(g, p) + 4, &current, 4);
                }
                if (ownerless) {
                    h.owner = was;
                    nmtest::WriteHero(nmtest::HeroAt(g, id), h);
                }
            };
        }
        vt::Tally("type " + std::to_string(c.cell.objectType) + who);
    };
    for (const char* w : {" (human)", " (AI)"})
        for (const char* a : {"necromancy", "town without heroes", "ownerless visitor at a town"})
            t.required.push_back(std::string(a) + w);
    t.required.push_back("necromancy, local human (human)");
    return t;
}

// RNG-G5: the visits whose effects draw (hero::checkLevel's level-ups: the skill offers, the primary skill; the
// complete draw's fizzles): the witch hut, the tree of knowledge, the learning stone, the scholar, the three shrines,
// Pandora's boxes and events of the map, spell scrolls; visited by the player's team before or not (the visited bits
// 5..12 of the cell); the visitor's skills: none, eight known at basic, eight at expert, one of each school at expert;
// the level 1 / 20 / 74 / 75 / 88 against the experience 0 / just below a level / huge (several level-ups); the
// complete draw on / off. Human / AI by the stand; the RNG state, lastSeed, samples and state compared by it.
vt::Target DrawVisitTarget() {
    vt::Target t;
    t.name = "RNG-G5 visit objects with draws";
    t.seed = 0x4da990;
    t.types = {o::kWitchHut, o::kTreeOfKnowledge, o::kLearningStone, o::kScholar, o::kShrine1, o::kShrine2, o::kShrine3,
               o::kPandorasBox, o::kSpellScroll};
    t.retypeTo = {o::kWitchHut, o::kTreeOfKnowledge, o::kLearningStone, o::kScholar, o::kShrine1};
    t.moreVisits = 2;
    t.craft = [](vt::Case& c) {
        std::mt19937& r = c.r;
        HeroState& h = c.hero;
        const std::string who = c.human ? " (human)" : " (AI)";
        // Visited before by the team, or not.
        const bool visited = r() % 3 == 0;
        if (visited) h3::adv::SetCellVisited(c.game, c.cell.setup, h.owner);
        else c.cell.setup &= ~(0xffu << 5);
        // The skills.
        const uint32_t skills = r() % 4;
        if (skills) {
            std::fill(std::begin(h.secSkill), std::end(h.secSkill), int8_t(0));
            std::fill(std::begin(h.secSkillPosition), std::end(h.secSkillPosition), int8_t(0));
            h.secSkillCount = 0;
            static const int32_t kSchools[] = {14, 15, 16, 17};  // Fire, Air, Water, Earth Magic
            for (int k = 0; k < (skills == 3 ? 4 : 8); ++k) {
                const int32_t s = skills == 3 ? kSchools[k] : int32_t((r() % 28 + uint32_t(k) * 7) % 28);
                if (h.secSkill[s]) continue;
                h.secSkill[s] = int8_t(skills == 1 ? 1 : 3);
                h.secSkillPosition[s] = int8_t(++h.secSkillCount);
            }
        }
        // The level and the experience.
        static const int16_t kLevels[] = {1, 20, 74, 75, 88};
        static const int32_t kExp[] = {0, 999, 1999, 23999, 1000000, 100000000, 0x7fffff00};
        const int li = int(r() % 5), ei = int(r() % 7);
        h.level = kLevels[li];
        h.experience = kExp[ei];
        const bool draw = r() % 2 == 0;
        c.completeDraw(draw);
        vt::Tally(std::string(visited ? "visited" : "not visited") + who);
        vt::Tally((skills == 0 ? "map's skills" : skills == 1 ? "eight basic" : skills == 2 ? "eight expert" : "schools expert") + who);
        vt::Tally("level " + std::to_string(h.level) + who);
        vt::Tally("experience " + std::to_string(ei) + who);
        vt::Tally(std::string(draw ? "complete draw" : "no complete draw") + who);
        vt::Tally("type " + std::to_string(c.cell.objectType) + who);
    };
    for (const char* w : {" (human)", " (AI)"}) {
        for (const char* a : {"visited", "not visited", "eight basic", "eight expert", "schools expert", "complete draw",
                              "no complete draw", "level 1", "level 74", "level 75", "level 88"})
            t.required.push_back(std::string(a) + w);
        for (const int32_t type : {o::kWitchHut, o::kTreeOfKnowledge, o::kLearningStone, o::kScholar, o::kShrine1})
            t.required.push_back("type " + std::to_string(type) + w);
    }
    return t;
}

}  // namespace

TEST(Diff_VisitGen_DrawVisits) {
    vt::Target t = DrawVisitTarget();
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_NetSends) {
    vt::Target t = NetSendTarget();
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_NetCombat) {
    vt::Target t = NetCombatTarget();
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_TownEvent) {
    vt::Target t = TownTarget();
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_CombatMonsterEvent) {
    vt::Target t = CombatMonsterTarget();
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_MonsterRewards) {
    vt::Target t = MonsterRewardTarget();
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_Banks) {
    vt::Target t = BankTarget();
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_Scrolls) {
    vt::Target t = ScrollTarget();
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_Shrines) {
    vt::Target t = ShrineTarget();
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_DayStates) {
    vt::Target t = DayTarget();
    t.moreVisits = 2;  // 3840 cases with the per-test seeds against 3904 before them (the floor)
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_BoatAnchor) {
    vt::Target t = BoatTarget();
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_Prisons) {
    vt::Target t = PrisonTarget();
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_HeroFusion) {
    vt::Target t = FusionTarget();
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_EmptyGuards) {
    vt::Target t = GuardTarget();
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_BoxPages) {
    vt::Target t = BoxPageTarget();
    t.moreRounds = 1;  // 711 cases with the per-test seeds against 736 before them (the floor)
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_Scholars) {
    vt::Target t = ScholarTarget();
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_Pickups) {
    vt::Target t = PickupTarget();
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_BoughtArtifacts) {
    vt::Target t = BoughtArtifactTarget();
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_BoxOor) {
    vt::Target t = BoxOorTarget();
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_Leftovers) {
    vt::Target t = LeftoverTarget();
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_LithHeroes) {
    vt::Target t = LithHeroTarget();
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_ObeliskOor) {
    vt::Target t = ObeliskOorTarget();
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_Pyramids) {
    vt::Target t = PyramidTarget();
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_DwellingCombos) {
    vt::Target t = DwellingComboTarget();
    RunTargetedVisits(t);
}

TEST(Diff_VisitGen_MonsterAnswers) {
    vt::Target t = JoinTarget();
    RunTargetedVisits(t);
}

// Split by map across the suite runner's workers (ObjectVisits' ForEachMap; its final checks are NEED_*).
TEST_PARTS(Diff_VisitGen_Shrines);
TEST_PARTS(Diff_VisitGen_DayStates);
TEST_PARTS(Diff_VisitGen_BoatAnchor);
TEST_PARTS(Diff_VisitGen_Prisons);
TEST_PARTS(Diff_VisitGen_HeroFusion);
TEST_PARTS(Diff_VisitGen_ObeliskOor);
TEST_PARTS(Diff_VisitGen_EmptyGuards);
TEST_PARTS(Diff_VisitGen_BoxPages);
TEST_PARTS(Diff_VisitGen_Scholars);
TEST_PARTS(Diff_VisitGen_Pickups);
TEST_PARTS(Diff_VisitGen_BoughtArtifacts);
TEST_PARTS(Diff_VisitGen_BoxOor);
TEST_PARTS(Diff_VisitGen_MonsterAnswers);
TEST_PARTS(Diff_VisitGen_Leftovers);
TEST_PARTS(Diff_VisitGen_LithHeroes);
TEST_PARTS(Diff_VisitGen_DwellingCombos);
TEST_PARTS(Diff_VisitGen_Scrolls);
TEST_PARTS(Diff_VisitGen_Pyramids);
TEST_PARTS(Diff_VisitGen_Banks);
TEST_PARTS(Diff_VisitGen_MonsterRewards);
TEST_PARTS(Diff_VisitGen_CombatMonsterEvent);
TEST_PARTS(Diff_VisitGen_TownEvent);
TEST_PARTS(Diff_VisitGen_NetSends);
TEST_PARTS(Diff_VisitGen_NetCombat);
TEST_PARTS(Diff_VisitGen_DrawVisits);
