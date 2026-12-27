// SoD_SP's Advanced Dialogs of places and people. The guards' stacks are shown as the battle would have them
// (adv::PredictedMonsters), a monster's mood as it would answer the current hero.
#include <algorithm>

#include "h3/adv/object_visit.h"
#include "h3/map/quest_texts.h"
#include "h3/mod/options.h"
#include "h3/ui/message.h"
#include "h3/ui/screens/sodsp_dialogs_impl.h"
#include "h3/ui/screens/thieves_guild.h"

namespace h3::ui::screens::sodsp {

namespace {
constexpr int kPlainWidth = 0xa0;
constexpr uint32_t kSpellBits = 0x3ff;
constexpr int kDataShift = 13;     // where most places keep what they hold
constexpr int kNoCreature = -1;
constexpr uint32_t kMonsterBits = 0xfff;
constexpr int kLeastWidth = 0x78;

int RowWidth(const map::Army& army) { return Filled(army.counts) * kSmallStep + kEdges; }

// The local player's current hero, nullptr: none.
const game::HeroState* CurrentHero(const Object& o) {
    const map::NewMapGame& game = o.Game();
    const int player = o.world.quick->screens->currentPlayer;
    if (player < 0 || size_t(player) >= game.players.size()) return nullptr;
    const int32_t hero = game.players[size_t(player)].currentHero;
    return hero >= 0 && size_t(hero) < game.heroes.size() ? &game.heroes[size_t(hero)] : nullptr;
}

// 0x1003a0a0
std::optional<map::Army> Guards(const Object& o, int32_t type, int32_t count, int32_t type2 = kNoCreature, int32_t count2 = 0,
                                int32_t stacks2 = 0) {
    const int32_t width = o.world.mapWidth, height = o.world.mapHeight;
    if (width <= 0 || height <= 0) return std::nullopt;
    return adv::PredictedMonsters(o.Game(), *o.world.quick->screens->heroTables, CurrentHero(o), o.cell % width,
                                         o.cell / width % height, o.cell / width / height, type, count, type2, count2, stacks2);
}

// 0x1003b5d0: how the monsters would answer: one of these, or the gold they ask to join.
enum Mood : int32_t { kUnknown = -3, kFlee = -2, kFight = -1, kJoinFreely = 0 };
int32_t MoodOf(const Object& o, const game::HeroState* hero, const game::CreatureInfo& creature) {
    if (!hero) return kUnknown;
    constexpr uint32_t kNeverFlees = 0x20000;
    constexpr int kDiplomacy = 4, kMostDiplomacy = 3;
    constexpr int kMoodLeft = 15, kMoodRight = 27;  // the signed bits 12..16
    const ScreenWorld& w = *o.world.quick->screens;
    const uint32_t count = o.setup & kMonsterBits;
    const int32_t like = adv::LikeModifier(*hero, o.subtype, *w.heroTables, o.Game().mapKind);
    const float monsters = float(double(uint32_t(creature.aiValue) * count));
    const int32_t force = adv::ForceModifier(float(AiApproximateStrength(w, *hero)) / monsters);
    const int32_t diplomacy = std::min(kMostDiplomacy, hero->secSkill[kDiplomacy] + (o.Game().difficulty == 0));
    const int32_t disposition = int32_t(o.setup << kMoodLeft) >> kMoodRight;
    const int32_t sum = force + diplomacy + like;
    if (disposition > sum) return kFight;
    if (disposition <= diplomacy + 1 + like) return kJoinFreely;
    if (disposition <= diplomacy + diplomacy + 1 + like) return int32_t(count * uint32_t(creature.cost[kGold]));
    return (o.setup & kNeverFlees) || disposition == sum ? kFight : kFlee;
}
}  // namespace

// 0x1001d9d0
Result BlackMarket(const Object& o) {
    constexpr int kArtifactY = 0x34, kSides = 0x32, kHeight = 0x78, kEmptyHeight = 0x87;
    const std::vector<map::BlackMarket>& markets = o.Game().lists.blackMarkets;
    if (o.setup >= markets.size()) return Result::kNotReproduced;
    const std::array<int32_t, kSlots>& goods = markets[o.setup].artifacts;
    const int count = int(std::count_if(goods.begin(), goods.end(), [](int32_t a) { return a != kEmpty; }));
    SodSpCanvas c = Make(o, std::max(count * kLargeStep + kSides, kLeastWidth), count ? kHeight : kEmptyHeight);
    if (!count) c.Nothing();
    int x = (c.Width() - count * kLargeStep) / 2;
    for (int32_t artifact : goods) {
        if (artifact == kEmpty) continue;
        c.Artifact(x, kArtifactY, artifact);
        x += kLargeStep;
    }
    return Show(c);
}

// 0x1001d8a0
Result University(const Object& o) {
    constexpr int kWidth = 0xe2, kHeight = 0x78, kSkillY = 0x34, kSkillX = 0x15;
    constexpr uint32_t kIndexBits = 0xfff;
    const std::vector<map::University>& all = o.Game().lists.universities;
    const uint32_t index = o.Bits(kDataShift, kIndexBits);
    if (index >= all.size()) return Result::kNotReproduced;
    SodSpCanvas c = Make(o, kWidth, kHeight);
    int x = kSkillX;
    for (int32_t skill : all[index].skills) {
        c.SecondarySkill(x, kSkillY, skill, 0);
        x += kLargeStep;
    }
    return Show(c);
}

// 0x1001e900: the guards, then what is for hire.
Result Dwelling(const Object& o) {
    constexpr int kFourWidth = 0x88, kUnderGuards = 0x5b, kOneWidth = 100, kFourLeast = 0xb0, kHeight = 0x6f, kGuardsMore = 0x2d;
    constexpr int kGenerators1 = 80, kGenerators4 = 2;  // the types with a name
    const bool one = content::ObjectType(o.type) == content::ObjectType::CreatureGenerator1;
    const std::vector<map::Dwelling>& dwellings = o.Lists().dwellings;
    const char* const* names = one ? o.world.texts->generators1 : o.world.texts->generators4;
    if (o.setup >= dwellings.size() || !names) return Result::kNotReproduced;
    const map::Dwelling& d = dwellings[o.setup];
    if (int8_t(d.subtype) < 0 || d.subtype >= (one ? kGenerators1 : kGenerators4)) return Result::kNotReproduced;
    Object named = o;
    named.title = names[d.subtype];
    const bool guarded = Filled(d.guards.counts) != 0;
    SodSpCanvas c = Make(named, std::max(RowWidth(d.guards), one ? kOneWidth : kFourLeast), guarded ? kHeight + kGuardsMore : kHeight);
    if (guarded) c.Army(kFirstRow, d.guards.types, d.guards.counts);
    const int y = guarded ? kUnderGuards : kFirstRow;
    if (one) {
        c.Creature(kMiddle, y, d.creatures[0], d.counts[0], true);
    } else {
        for (int i = 0; i < int(std::size(d.creatures)); ++i)
            c.Creature(((c.Width() - kFourWidth) >> 1) + i * kSmallStep, y, d.creatures[i], d.counts[i], true);
    }
    return Show(c);
}

// 0x1001e680: a mine's garrison (none: the original's own view); an abandoned mine's guards until it is taken.
Result Mine(const Object& o) {
    constexpr int kAbandoned = 7, kMineNames = 8, kHeight = 0x6e, kEmptyHeight = 0x5a;
    const std::vector<map::Mine>& mines = o.Lists().mines;
    const char* const* names = o.world.texts->mines;
    if (o.setup >= mines.size() || !names) return Result::kNotReproduced;
    const map::Mine& mine = mines[o.setup];
    if (mine.type >= kMineNames) return Result::kNotReproduced;
    map::Army guards = mine.guards;
    Object named = o;
    named.title = names[mine.type];
    if (mine.abandoned) {
        named.title = std::string(names[kAbandoned]) + " (" + names[mine.type] + ")";
        if (int8_t(mine.owner) < 0) {
            const std::optional<map::Army> stacks = Guards(o, guards.types[0], guards.counts[0]);
            if (!stacks) return Result::kNotReproduced;
            guards = *stacks;
        }
    } else if (!Filled(guards.counts)) {
        return Result::kOriginal;
    }
    const bool any = Filled(guards.counts) != 0;
    SodSpCanvas c = Make(named, RowWidth(guards), any ? kHeight : kEmptyHeight);
    if (any) c.Army(kFirstRow, guards.types, guards.counts);
    return Show(c);
}

// 0x100211e0: the stacks, what the map's author gave them, and their mood.
Result Monster(const Object& o) {
    constexpr uint32_t kCustomBit = 0x80000000u;
    constexpr int kTextFree = 244, kTextPrice = 245, kTextFlee = 246, kTextFight = 247;  // genrltxt.txt
    constexpr int kTextWidth = 0xf0, kTextX = 0x14, kPriceTextHeight = 0x3c, kTextHeight = 0x28;
    constexpr int kWidth = 0x118, kPriceHeight = 0xaa, kHeight = 0x96, kArtifactMore = 0x36, kResourcesMore = 0x34;
    constexpr int kUnderGuards = 0x5b, kUnderResources = 0x88, kArtifactRow = 0x30;
    const game::HeroState* hero = CurrentHero(o);
    if (!hero) return Result::kOriginal;
    const std::vector<game::CreatureInfo>& creatures = *o.world.quick->screens->heroTables->creatures;
    if (o.subtype < 0 || size_t(o.subtype) >= creatures.size()) return Result::kNotReproduced;
    const game::CreatureInfo& creature = creatures[size_t(o.subtype)];
    const int32_t count = int32_t(o.setup & kMonsterBits);
    Object named = o;
    named.title = count <= 1 ? creature.nameSingular : creature.namePlural;
    const int32_t mood = MoodOf(o, hero, creature);
    const std::optional<map::Army> stacks = Guards(o, o.subtype, count);
    if (!stacks) return Result::kNotReproduced;

    int height = mood > 0 ? kPriceHeight : kHeight;
    const map::MonsterMessage* gift = nullptr;
    int resources = 0;
    if (o.setup & kCustomBit) {
        const std::vector<map::MonsterMessage>& list = o.Lists().monsterMessages;
        const uint32_t index = mod::MonsterRecordIndex(o.setup, list.size());
        if (index >= list.size()) return Result::kNotReproduced;
        gift = &list[index];
        resources = Filled(gift->resources);
        if (gift->artifact != kEmpty) height += kArtifactMore;
        if (resources) height += kResourcesMore;
    }
    SodSpCanvas c = Make(named, kWidth, height);
    c.Army(kFirstRow, stacks->types, stacks->counts);
    int y = kUnderGuards;
    if (resources) {
        c.Resources(y, gift->resources, resources);
        y = kUnderResources;
    }
    if (gift && gift->artifact != kEmpty) {
        c.Artifact(kMiddle, y, gift->artifact);
        y += kArtifactRow;
    }
    const int line = mood == kFlee ? kTextFlee : mood == kFight ? kTextFight : mood == kJoinFreely ? kTextFree : kTextPrice;
    std::string text = c.GeneralLine(line);
    if (mood > 0) text = map::FormatText(text, {mood}).value_or("");
    c.Text("smalfont.fnt", text, kTextX, y, kTextWidth, mood > 0 ? kPriceTextHeight : kTextHeight, kColorPrimary, kCentreAll);
    return Show(c);
}

// 0x10020170: the game's own message beside the pointer; a long one waits for a button.
Result Sign(const Object& o) {
    constexpr int kRandomSigns = 25, kMostLines = 13, kPopup = 4, kWithButton = 1;
    const std::vector<map::Sign>& signs = o.Lists().signs;
    if (o.setup >= signs.size()) return Result::kNotReproduced;
    const map::Sign& sign = signs[o.setup];
    std::string text = sign.message.c_str();
    if (!sign.hasMessage) {
        const std::vector<std::string>* random = o.world.randomSigns;
        const size_t index = o.world.mapWidth > 0 ? size_t(o.cell % o.world.mapWidth % kRandomSigns) : kRandomSigns;
        if (!random || index >= random->size()) return Result::kNotReproduced;
        text = (*random)[index];
    }
    NormalDialogArgs box;
    box.text = text;
    box.type = std::count(text.begin(), text.end(), '\n') <= kMostLines ? kPopup : kWithButton;
    box.x = o.world.mouseX, box.y = o.world.mouseY;
    o.world.quick->screens->host->NormalDialog(box);
    return Result::kShown;
}

// 0x10020fe0
Result Pyramid(const Object& o) {
    constexpr int kSpellY = 0x60;
    constexpr uint32_t kFull = 1;
    constexpr int32_t kGoldGolem = 0x74, kDiamondGolem = 0x75;
    constexpr int kHeight = 0x9b, kEmptyWidth = 100, kNothingY = 0x38;
    constexpr int32_t kGoldGolems = 40, kDiamondGolems = 20, kDiamondStacks = 2;
    constexpr uint32_t kSpellByte = 0xff;
    if (!(o.setup & kFull)) {
        SodSpCanvas c = Make(o, kEmptyWidth, kHeight);
        c.Nothing(kNothingY);
        return Show(c);
    }
    const std::optional<map::Army> guards = Guards(o, kGoldGolem, kGoldGolems, kDiamondGolem, kDiamondGolems, kDiamondStacks);
    if (!guards) return Result::kNotReproduced;
    SodSpCanvas c = Make(o, std::max(kPlainWidth, RowWidth(*guards)), kHeight);
    c.Army(kFirstRow, guards->types, guards->counts);
    c.Spell(kMiddle, kSpellY, int32_t(o.Bits(kDataShift, kSpellByte)));
    return Show(c);
}

// 0x10020260
Result RefugeeCamp(const Object& o) {
    constexpr int kHeight = 0x6e, kCreatureY = 0x30;
    SodSpCanvas c = Make(o, kPlainWidth, kHeight);
    c.Creature(kMiddle, kCreatureY, o.subtype, int32_t(o.setup), false);
    return Show(c);
}

// 0x10020350
Result Scholar(const Object& o) {
    constexpr int kHeight = 0x7c, kSkillY = 0x32, kSpellY = 0x34;
    enum Teaches : uint32_t { kPrimary = 0, kSecondary = 1, kSpell = 2, kTeachesBits = 7 };
    constexpr int kPrimaryShift = 3, kSecondaryShift = 6;
    constexpr uint32_t kPrimaryBits = 7, kSecondaryBits = 0x7f;
    SodSpCanvas c = Make(o, kPlainWidth, kHeight);
    switch (o.setup & kTeachesBits) {
    case kPrimary: c.PrimarySkill(kMiddle, kFirstRow, PrimaryFrame(int32_t(o.Bits(kPrimaryShift, kPrimaryBits))), 1); break;
    case kSecondary: c.SecondarySkill(kMiddle, kSkillY, int32_t(o.Bits(kSecondaryShift, kSecondaryBits)), 0); break;
    case kSpell: c.Spell(kMiddle, kSpellY, int32_t(o.Bits(kDataShift, kSpellBits))); break;
    default: break;
    }
    return Show(c);
}

// 0x1001e2f0
Result Shrine(const Object& o) {
    constexpr int kWidth = 300, kHeight = 0x6c;
    SodSpCanvas c = Make(o, kWidth, kHeight);
    c.Spell(kMiddle, kFirstRow, int32_t(o.Bits(kDataShift, kSpellBits)));
    return Show(c);
}

// 0x10020820: what the tree asks for a level.
Result TreeOfKnowledge(const Object& o) {
    constexpr int kHeight = 0x7d, kResourceY = 0x34;
    enum Asks : uint32_t { kNothing = 0, kGoldPile = 1, kGems = 2, kAsksBits = 3 };
    constexpr int32_t kGoldAsked = 2000, kGemsAsked = 10;
    constexpr int kTextNone = 32, kTextX = 0x14, kTextY = 0x5a, kGap = 2;  // genrltxt.txt: none
    SodSpCanvas c = Make(o, kPlainWidth, kHeight);
    switch (o.Bits(kDataShift, kAsksBits)) {
    case kNothing: {
        c.Artifact(kMiddle, kFirstRow, kEmpty);
        res::Font* font = c.ui.GetFont("smalfont.fnt");
        const int height = font ? font->Height() + kGap : 0;
        c.ui.Dispose(font);
        c.Text("smalfont.fnt", c.GeneralLine(kTextNone), kTextX, kTextY, c.Width() - kEdges, height, kColorPrimary, kCentreAll);
        break;
    }
    case kGoldPile: c.Resource(kMiddle, kResourceY, kGold, kGoldAsked); break;
    case kGems: c.Resource(kMiddle, kResourceY, content::Raw(content::Resource::Gems), kGemsAsked); break;
    default: break;
    }
    return Show(c);
}

// 0x10020ea0
Result WitchHut(const Object& o) {
    constexpr int kHeight = 0x82, kSkillY = 0x32;
    constexpr int kSkillLeft = 12, kSkillRight = 25;  // the signed bits 13..19
    SodSpCanvas c = Make(o, kPlainWidth, kHeight);
    const int32_t skill = int32_t(o.setup << kSkillLeft) >> kSkillRight;
    if (skill == kEmpty) c.Nothing();
    else c.SecondarySkill(kMiddle, kSkillY, skill, 0);
    return Show(c);
}

// 0x10022990: a hero, on the map or in prison, on its own screen.
Result Hero(const Object& o) {
    if (o.setup != uint32_t(-1)) {
        if (o.setup >= o.Game().heroes.size() || !o.world.lookAtHero) return Result::kNotReproduced;
        o.world.lookAtHero(int32_t(o.setup));
    }
    return Result::kShown;
}

// 0x100214f0, 0x10021690: the game's tavern without the rumour and the hiring.
Result Tavern(const Object& o) {
    if (!o.world.lookAtTavern) return Result::kNotReproduced;
    o.world.lookAtTavern();
    return Result::kShown;
}

}  // namespace h3::ui::screens::sodsp
