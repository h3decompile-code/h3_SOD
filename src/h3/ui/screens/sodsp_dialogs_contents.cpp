// SoD_SP's Advanced Dialogs of what an object holds: things lying on the map, chests, banks, boxes and events. The
// bits of a cell's data are the game's own (re/notes/adventure.md), each window's sizes and places the mod's.
#include <algorithm>
#include <array>

#include "h3/town/recruit.h"
#include "h3/ui/message.h"
#include "h3/ui/screens/sodsp_dialogs_impl.h"
#include "h3/ui/screens/sodsp_options_window.h"

namespace h3::ui::screens::sodsp {

namespace {
constexpr int kPlainWidth = 0xa0, kPlainHeight = 0x82;  // most windows of one thing

SodSpCanvas Make(const Object& o) { return sodsp::Make(o, kPlainWidth, kPlainHeight); }

// What lies on the map may be guarded: the record of the message and the guards.
constexpr uint32_t kCustomBit = 0x80000000u, kRecordBits = 0xfff, kAmountOnMap = 0x7ffff;
constexpr int kRecordShift = 19, kGuardedLeast = 0x96, kGuardEdges = 0x32;

struct Guards {
    const map::Army* army = nullptr;
    int stacks = 0;
    bool known = true;  // false: a record outside the list
};
Guards GuardsOf(const Object& o) {
    Guards g;
    if (!(o.setup & kCustomBit)) return g;
    const std::vector<map::Treasure>& list = o.Lists().treasures;
    const uint32_t index = o.Bits(kRecordShift, kRecordBits);
    if (index >= list.size()) return g.known = false, g;
    if (!list[index].hasGuards) return g;
    g.army = &list[index].guards;
    g.stacks = Filled(g.army->counts);
    return g;
}
SodSpCanvas GuardedWindow(const Object& o, const Guards& g, int height, int guardedHeight) {
    return Make(o, std::max(kGuardedLeast, g.stacks * kSmallStep + kGuardEdges), g.stacks ? guardedHeight : height);
}
void DrawGuards(SodSpCanvas& c, const Guards& g, int y) {
    if (g.stacks) c.Army(y, g.army->types, g.army->counts, g.stacks);
}
}  // namespace

// 0x1001dbb0: the artifact's name is the title.
Result Artifact(const Object& o) {
    constexpr int kHeight = 0x70, kGuardedHeight = 0x9e, kGuardsY = 0x60;
    const std::vector<game::ArtifactInfo>& artifacts = o.world.quick->screens->db->artifacts;
    const Guards g = GuardsOf(o);
    if (!g.known || o.subtype < 0 || size_t(o.subtype) >= artifacts.size()) return Result::kNotReproduced;
    Object named = o;
    named.title = artifacts[size_t(o.subtype)].name;
    SodSpCanvas c = GuardedWindow(named, g, kHeight, kGuardedHeight);
    c.Artifact(kMiddle, kFirstRow, o.subtype);
    DrawGuards(c, g, kGuardsY);
    return Show(c);
}

// 0x1001dd40: a pile's gold is counted in hundreds.
Result Resource(const Object& o) {
    constexpr int kHeight = 0x6e, kGuardsMore = 0x2e, kGuardsY = 0x5c;
    const Guards g = GuardsOf(o);
    if (!g.known || o.subtype < 0 || o.subtype >= kSlots || !o.world.texts->resources) return Result::kNotReproduced;
    Object named = o;
    named.title = o.world.texts->resources[o.subtype];
    SodSpCanvas c = GuardedWindow(named, g, kHeight, kHeight + kGuardsMore);
    constexpr int kLeftOfMiddle = 0xf, kHundred = 100;
    const int32_t amount = int32_t(o.setup & kAmountOnMap);
    c.Resource((c.Width() >> 1) - kLeftOfMiddle, kFirstRow, o.subtype, o.subtype == kGold ? amount * kHundred : amount);
    DrawGuards(c, g, kGuardsY);
    return Show(c);
}

// 0x1001def0: the guards stand above the spell.
Result Scroll(const Object& o) {
    constexpr int kHeight = 0x6a, kGuardedHeight = 0x98, kUnderGuards = 0x5b;
    const Guards g = GuardsOf(o);
    if (!g.known) return Result::kNotReproduced;
    SodSpCanvas c = GuardedWindow(o, g, kHeight, kGuardedHeight);
    DrawGuards(c, g, kFirstRow);
    c.Spell(kMiddle, g.stacks ? kUnderGuards : kFirstRow, uint8_t(o.setup));
    return Show(c);
}

// 0x1001e090: the resource, and as many hundreds of gold.
Result Campfire(const Object& o) {
    constexpr int kWidth = 0x8c, kHeight = 0x73, kAmountShift = 4;
    SodSpCanvas c = Make(o, kWidth, kHeight);
    const int x = (c.Width() - kSmallStep - kSmallStep) / 2;
    const int32_t amount = int32_t(o.setup >> kAmountShift);
    constexpr int kHundred = 100;
    c.Resource(x, kFirstRow, kGold, amount * kHundred);
    c.Resource(x + kSmallStep, kFirstRow, int32_t(o.setup & kAmountBits), amount);
    return Show(c);
}

// 0x1001e1b0
Result Corpse(const Object& o) {
    constexpr int kArtifactY = 0x32;
    constexpr uint32_t kHasArtifact = 0x10000;
    constexpr int kArtifactShift = 6;
    SodSpCanvas c = Make(o);
    if (o.setup & kHasArtifact) c.Artifact(kMiddle, kArtifactY, int32_t(o.Bits(kArtifactShift, kArtifactBits)));
    else c.Nothing();
    return Show(c);
}

// 0x1001e3e0: one of the four finds.
Result Flotsam(const Object& o) {
    constexpr int kWidth = 0x8c, kHeight = 0x7d;
    constexpr int kWoodY = 0x30, kGoldY = 0x34;
    constexpr int32_t kLittleWood = 5, kLittleGold = 200, kMuchWood = 10, kMuchGold = 500;
    constexpr int kWood = content::Raw(content::Resource::Wood);
    SodSpCanvas c = Make(o, kWidth, kHeight);
    const int middle = c.Width() / 2;
    const auto woodAndGold = [&](int32_t wood, int32_t gold) {
        c.Resource(middle - kSmallStep, kWoodY, kWood, wood);
        c.Resource(middle, kGoldY, kGold, gold);
    };
    switch (o.setup) {
    case 0: c.Nothing(); break;
    case 1: c.Resource(middle - (kSmallStep >> 1), kGoldY, kWood, kLittleWood); break;
    case 2: woodAndGold(kLittleWood, kLittleGold); break;
    case 3: woodAndGold(kMuchWood, kMuchGold); break;
    default: break;
    }
    return Show(c);
}

// 0x1001e540
Result LeanTo(const Object& o) {
    constexpr int kAmountShift = 6, kKindShift = 10;
    constexpr int kResourceY = 0x34;
    SodSpCanvas c = Make(o);
    if (const uint32_t amount = o.Bits(kAmountShift, kAmountBits))
        c.Resource(kMiddle, kResourceY, int32_t(o.Bits(kKindShift, kAmountBits)), int32_t(amount));
    else c.Nothing();
    return Show(c);
}

// 0x10020020
Result Garden(const Object& o) {
    constexpr int kKindShift = 6;
    constexpr int kResourceY = 0x36;
    constexpr uint32_t kFull = 0x400;
    constexpr int32_t kGemsAmount = 5, kGoldAmount = 500;
    SodSpCanvas c = Make(o);
    const int32_t resource = int32_t(o.Bits(kKindShift, kAmountBits));
    if (o.setup & kFull) c.Resource(kMiddle, kResourceY, resource, resource == kGold ? kGoldAmount : kGemsAmount);
    else c.Nothing();
    return Show(c);
}

// 0x100204a0: nothing, gold, or less gold with an artifact.
Result SeaChest(const Object& o) {
    enum Holds : uint32_t { kNothing = 0, kGoldAlone = 1, kWithArtifact = 2, kHoldsBits = 3 };
    constexpr int kAloneY = 0x32, kBesideY = 0x38, kArtifactShift = 3, kBothWidth = 0x4c;
    constexpr int32_t kGoldAmount = 1500, kLessGold = 1000;
    constexpr int kArtifactY = 0x32;
    SodSpCanvas c = Make(o);
    const int x = (c.Width() - kBothWidth) >> 1;
    switch (o.setup & kHoldsBits) {
    case kNothing: c.Nothing(); break;
    case kGoldAlone: c.Resource(kMiddle, kAloneY, kGold, kGoldAmount); break;
    case kWithArtifact:
        c.Resource(x, kBesideY, kGold, kLessGold);
        c.Artifact(x + kSmallStep, kArtifactY, int32_t(o.Bits(kArtifactShift, kArtifactBits)));
        break;
    default: break;
    }
    return Show(c);
}

// 0x100205f0
Result Survivor(const Object& o) {
    constexpr int kHeight = 0x73;
    SodSpCanvas c = Make(o, kPlainWidth, kHeight);
    c.Artifact(kMiddle, kFirstRow, int32_t(o.setup));
    return Show(c);
}

// 0x100206e0: an artifact, or gold and 500 less of experience.
Result Chest(const Object& o) {
    constexpr int kHeight = 0x87, kArtifactY = 0x32, kResourceY = 0x37, kPrimaryY = 0x32;
    constexpr int kGoldShift = 11, kLeftOfMiddle = 0x25;
    constexpr uint32_t kHasArtifact = 0x400;
    constexpr int32_t kStep = 500;
    SodSpCanvas c = Make(o, kPlainWidth, kHeight);
    if (o.setup & kHasArtifact) {
        c.Artifact(kMiddle, kArtifactY, int32_t(o.setup & kArtifactBits));
    } else {
        const int32_t gold = int32_t(o.Bits(kGoldShift, kAmountBits)) * kStep;
        c.Resource((c.Width() >> 1) - kLeftOfMiddle, kResourceY, kGold, gold);
        c.PrimarySkill(c.Width() >> 1, kPrimaryY, kExperienceFrame, gold - kStep);
    }
    return Show(c);
}

// 0x10020980
Result Wagon(const Object& o) {
    constexpr int kHeight = 0x7d, kArtifactY = 0x30, kResourceY = 0x34;
    constexpr uint32_t kFull = 0x2000, kHasArtifact = 0x4000, kFewBits = 0x1f;
    constexpr int kArtifactShift = 15, kKindShift = 25;
    SodSpCanvas c = Make(o, kPlainWidth, kHeight);
    if (!(o.setup & kFull)) c.Nothing();
    else if (o.setup & kHasArtifact) c.Artifact(kMiddle, kArtifactY, int32_t(o.Bits(kArtifactShift, kArtifactBits)));
    else c.Resource(kMiddle, kResourceY, int32_t(o.Bits(kKindShift, kAmountBits)), int32_t(o.setup & kFewBits));
    return Show(c);
}

// 0x10020ae0
Result Tomb(const Object& o) {
    constexpr int kArtifactShift = 13;
    constexpr int kArtifactY = 0x32;
    SodSpCanvas c = Make(o);
    if (o.setup & 1) c.Artifact(kMiddle, kArtifactY, int32_t(o.Bits(kArtifactShift, kArtifactBits)));
    else c.Nothing();
    return Show(c);
}

// 0x10020c20: gold in five hundreds, at a place of its own in a wide window too.
Result WaterWheel(const Object& o) {
    constexpr int kResourceX = 0x40;
    constexpr int kResourceY = 0x38;
    constexpr uint32_t kFewBits = 0x1f;
    constexpr int32_t kStep = 500;
    SodSpCanvas c = Make(o);
    if (const uint32_t gold = o.setup & kFewBits) c.Resource(kResourceX, kResourceY, kGold, int32_t(gold) * kStep);
    else c.Nothing();
    return Show(c);
}

// 0x10020d60
Result Windmill(const Object& o) {
    constexpr int kAmountShift = 13;
    constexpr int kResourceY = 0x38;
    SodSpCanvas c = Make(o);
    if (const uint32_t amount = o.Bits(kAmountShift, kAmountBits)) c.Resource(kMiddle, kResourceY, int32_t(o.setup & kAmountBits), int32_t(amount));
    else c.Nothing();
    return Show(c);
}

// 0x10021800: the guards, the resources, the artifacts and the creatures of a bank, each when there are any.
Result Bank(const Object& o, int kind) {
    constexpr uint32_t kEmptied = 0x2000000, kIndexBits = 0xfff;
    constexpr int kIndexShift = 13, kLeast = 0x104, kEmptySide = 0x78;
    constexpr int kBare = 0x46, kGuarded = 0x78, kAfterGuards = 0x60;
    constexpr int kResourcesHeight = 0x32, kArtifactsHeight = 0x36, kArtifactsStep = 0x38, kCreaturesHeight = 0x38;
    const std::vector<std::string>* names = o.world.texts->bankNames;
    if (!names || kind < 0 || size_t(kind) >= names->size()) return Result::kNotReproduced;
    Object named = o;
    named.title = (*names)[size_t(kind)];
    if (o.setup & kEmptied) {
        SodSpCanvas c = Make(named, kEmptySide, kEmptySide);
        c.Nothing();
        return Show(c);
    }
    const std::vector<map::CreatureBank>& banks = o.Game().lists.creatureBanks;
    const uint32_t index = o.Bits(kIndexShift, kIndexBits);
    if (index >= banks.size()) return Result::kNotReproduced;
    const map::CreatureBank& bank = banks[index];
    const int guards = kSlots - int(std::count(bank.guards.types, bank.guards.types + kSlots, -1));  // getNumArmies
    const int resources = Filled(bank.resources.data());
    const int artifacts = int(bank.artifacts.size() - size_t(std::count(bank.artifacts.begin(), bank.artifacts.end(), -1)));
    const int creatures = int8_t(bank.rewardCount);
    const int height = (guards ? kGuarded : kBare) + (resources ? kResourcesHeight : 0) + (creatures ? kCreaturesHeight : 0) +
                       (artifacts ? kArtifactsHeight : 0);
    SodSpCanvas c = Make(named, kLeast, height);
    int y = kFirstRow;
    if (guards) c.Army(y, bank.guards.types, bank.guards.counts, guards), y = kAfterGuards;
    if (resources) c.Resources(y, bank.resources.data(), resources), y += kResourcesHeight;
    if (artifacts) {
        int x = (kLeast - artifacts * kLargeStep) >> 1;  // the narrowest window's middle
        for (const int32_t artifact : bank.artifacts) c.Artifact(x, y, artifact), x += kLargeStep;
        y += kArtifactsStep;
    }
    if (creatures) c.Creature(kMiddle, y, bank.rewardType, creatures, true);
    return Show(c);
}

namespace {
// The long lists' rows.
constexpr int kArtifactsInRow = 8, kArtifactRow = 0x30, kSpellsInRow = 7, kSpellRow = 0x2a;

// The window of a box whose artifacts or spells do not fit: it stays until OK, a button shows each long list.
class BoxWindow : public SodSpDialogWindow {
public:
    BoxWindow(SodSpCanvas& canvas, const SodSpOptionsWorld& pointer, const map::BlackBox& box, int buttonsY, bool artifacts, bool spells)
        : SodSpDialogWindow(*canvas.world.quick->screens, pointer, canvas.Width(), canvas.Height()), canvas_(canvas), box_(box) {
        PlaceSodSpDialog(*this, canvas.world);
        Own(std::make_unique<PictureWidget>(ui, canvas.image));
        AddFramedButton((width >> 1) - kOkHalf, buttonsY, kOk, "iOkay.def", "Box64x30.pcx", kKeyEnter);
        const auto button = [&](int x, int y, int w, int h, int id, const char* picture, int key) {
            Own(std::make_unique<Button>(ui, x, y, w, h, id, picture, 0, kPressedFrame, false, key, kButtonStyle));
        };
        if (artifacts) button(kArtifactsX, buttonsY - 1, kArtifactsW, kArtifactsH, kArtifacts, "AltArt.def", kKeyA);
        if (spells) button(width - kSpellsLeft, buttonsY - kSpellsUp, kSpellsW, kSpellsH, kSpells, "icm005.def", kKeyS);
        AddAll();
    }

    // 0x10022800: a click of either button.
    int WindowHandler(Message& msg) override {
        if (msg.id != kMsgWidget || (msg.codeX != kEvDeselect && msg.codeX != kEvRightSelect) ||
            (msg.codeY != kArtifacts && msg.codeY != kSpells))
            return SodSpDialogWindow::WindowHandler(msg);
        constexpr int kListTop = 0x14, kArtifactsWidth = 0x198, kSpellsWidth = 0x194;
        constexpr int kArtifactsHeight = 0x58, kSpellsHeight = 0x52;
        const bool artifacts = msg.codeY == kArtifacts;
        const int more = int(artifacts ? box_.artifacts.size() : box_.spells.size()) - 1;
        SodSpCanvas list(canvas_.world, artifacts ? kArtifactsWidth : kSpellsWidth,
                         artifacts ? more / kArtifactsInRow * kArtifactRow + kArtifactsHeight
                                   : more / kSpellsInRow * kSpellRow + kSpellsHeight,
                         "");
        if (artifacts) list.Artifacts(kListTop, box_.artifacts);
        else list.Spells(kListTop, box_.spells);
        Show(list);
        return 0;
    }

private:
    enum : int { kSpells = 0x4d2, kArtifacts = 0x4d3 };
    static constexpr int kKeyEnter = 0x1c, kKeyA = 0x1e, kKeyS = 0x1f, kPressedFrame = 3;
    static constexpr int kOkHalf = 0x20, kArtifactsX = 0x19, kArtifactsW = 0x40, kArtifactsH = 0x20, kSpellsLeft = 0x49,
                         kSpellsUp = 3, kSpellsW = 0x30, kSpellsH = 0x24;
    SodSpCanvas& canvas_;
    const map::BlackBox& box_;
};

constexpr int kExperience = 4, kMana = 3;  // pskil42.def
constexpr int kPictureSide = 0x2a;

// The morale's or the luck's picture with "+2" or "-1" under it.
void Mood(SodSpCanvas& c, const char* picture, int x, int y, int value) {
    constexpr int kNeutral = 3, kFrameSide = 0x2c, kTextY = 0x28, kTextHeight = 0x14, kPictureDown = 2;
    c.image.Darken(x, y, kPictureSide, kPictureSide);
    c.Picture(picture, value + kNeutral, x, y + kPictureDown, kPictureSide, kPictureSide);
    c.Frame(x - 1, y - 1, kFrameSide, kFrameSide);
    c.SmallText((value > 0 ? "+" : "") + std::to_string(value), x, y + kTextY, kLargeStep, kTextHeight, value > 0 ? kYellow : kRed,
                kCentreAll);
}

// The colours of the players an event is for: those who play on this machine, and all when it is for computers too.
constexpr int kPlayers = game::kPlayerCount;
std::array<bool, kPlayers> EventPlayers(const Object& o) {
    constexpr int kPlayersShift = 10;
    constexpr uint32_t kForComputers = 0x40000;
    std::array<bool, kPlayers> on{};
    for (int p = 0; p < kPlayers; ++p)
        on[size_t(p)] = (o.setup >> (kPlayersShift + p) & 1) && (o.world.quick->screens->playerIsLocal[size_t(p)] || (o.setup & kForComputers));
    return on;
}
}  // namespace

// 0x1001f330: a box or an event, a row for each kind of its contents.
Result Box(const Object& o, bool event) {
    constexpr int kLeast = 100, kEmptyHeight = 0x78, kBare = 0x42, kFortunes = 0x3a, kSmallRow = 0x2d, kResourceRow = 0x2f,
                  kSkillRow = 0x30, kPlayersRow = 0x2a, kButtonsRow = 0x23, kButtonsLeast = 300;
    constexpr int kArtifactsShown = 16;
    constexpr int kSpellsShown = 14, kSpellStep = 0x34;
    const std::vector<map::BlackBox>& boxes = o.Lists().blackBoxes;
    const uint32_t index = o.setup & kArtifactBits;
    if (index >= boxes.size()) return Result::kNotReproduced;
    const map::BlackBox& box = boxes[index];
    const std::array<bool, kPlayers> on = event ? EventPlayers(o) : std::array<bool, kPlayers>{};
    const int players = int(std::count(on.begin(), on.end(), true));
    const int fortunes = (box.experience != 0) + (box.mana != 0) + (box.luck != 0) + (box.morale != 0);
    const int artifacts = int(box.artifacts.size()), spells = int(box.spells.size()), skills = int(box.skills.size());
    const int guards = box.treasure.hasGuards ? Filled(box.treasure.guards.counts) : 0;
    const int creatures = Filled(box.creatures.counts), resources = Filled(box.resources);
    const int primary = int(game::kPrimarySkillCount - std::count(box.primary, box.primary + game::kPrimarySkillCount, 0));
    if (!fortunes && !artifacts && !spells && !skills && !guards && !creatures && !resources && !primary) {
        SodSpCanvas c = Make(o, kLeast, kEmptyHeight);
        c.Nothing();
        return Show(c);
    }
    const bool manyArtifacts = artifacts > kArtifactsShown, manySpells = spells > kSpellsShown, buttons = manyArtifacts || manySpells;

    int height = kBare + (fortunes ? kFortunes : 0) + (skills ? kSkillRow : 0) + (creatures ? kSmallRow : 0) +
                 (players ? kPlayersRow : 0) + (guards ? kSmallRow : 0) + (primary ? kFortunes : 0) + (resources ? kResourceRow : 0) +
                 (buttons ? kButtonsRow : 0);
    if (artifacts && !manyArtifacts) height += artifacts > kArtifactsInRow ? kArtifactRow + kArtifactRow : kArtifactRow;
    if (spells && !manySpells) height += spells > kSpellsInRow ? kSpellRow + kSpellRow : kSpellRow;
    // The artifacts do not widen the window.
    int width = std::max({SodSpCanvas::TitleWidth(o.world, o.title, kLeast), guards * kSmallStep + kEdges,
                          creatures * kSmallStep + kEdges, resources * kSmallStep + kEdges, players * kSmallStep + kEdges,
                          primary * kLargeStep + kEdges, fortunes * kLargeStep + kEdges, skills * kLargeStep + kEdges});
    if (spells && !manySpells) width = std::max(width, std::min(spells, kSpellsInRow) * kSpellStep + kEdges);
    if (buttons) width = std::max(width, kButtonsLeast);

    SodSpCanvas c(o.world, width, height, o.title);
    const auto first = [&](int count, int step) { return (width - count * step) >> 1; };
    int y = kFirstRow;
    if (players) {
        constexpr int kSide = 0x20, kFlagFrames = 19;  // VWsymbol.def: 19 pictures a player
        int x = first(players, kSmallStep);
        for (int p = 0; p < kPlayers; ++p) {
            if (!on[size_t(p)]) continue;
            c.image.Darken(x, y, kSide, kSide);
            c.Picture("VWsymbol.def", kFlagFrames * p + 1, x, y, kSide, kSide);
            c.Frame(x, y, kSide, kSide);
            x += kSmallStep;
        }
        y += kPlayersRow;
    }
    if (guards) c.Army(y, box.treasure.guards.types, box.treasure.guards.counts), y += kSmallRow;
    if (fortunes) {
        int x = first(fortunes, kLargeStep);
        if (box.experience) c.PrimarySkill(x, y, kExperience, box.experience), x += kLargeStep;
        if (box.mana) c.PrimarySkill(x, y, kMana, box.mana), x += kLargeStep;
        if (box.morale) Mood(c, "imrl42.def", x, y, box.morale), x += kLargeStep;
        if (box.luck) Mood(c, "ilck42.def", x, y, box.luck);
        y += kFortunes;
    }
    if (resources) c.Resources(y, box.resources), y += kResourceRow;
    if (primary) {
        int x = first(primary, kLargeStep);
        for (int i = 0; i < game::kPrimarySkillCount; ++i) {
            if (!box.primary[i]) continue;
            c.PrimarySkill(x, y, PrimaryFrame(i), int8_t(box.primary[i]));
            x += kLargeStep;
        }
        y += kFortunes;
    }
    if (skills) {
        int x = first(skills, kLargeStep);
        for (const auto& [skill, level] : box.skills) c.SecondarySkill(x, y, skill, level - 1), x += kLargeStep;
        y += kSkillRow;
    }
    if (artifacts && !manyArtifacts) y = c.Artifacts(y, box.artifacts);
    if (spells && !manySpells) y = c.Spells(y, box.spells);
    if (creatures) c.Army(y, box.creatures.types, box.creatures.counts, creatures, true), y += kSmallRow;
    if (!buttons) return Show(c);

    SodSpOptionsWorld pointer;
    pointer.pointerFrame = o.world.pointerFrame, pointer.pointerSet = o.world.pointerSet;
    BoxWindow window(c, pointer, box, y, manyArtifacts, manySpells);
    if (!o.world.shown || !o.world.shown(c, window, true)) window.Run();
    return Result::kShown;
}

}  // namespace h3::ui::screens::sodsp
