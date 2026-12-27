// The viewer's panel: its drawing. Every row is one line high; what does not fit in it stands in the box under the list.
#include <algorithm>
#include <iterator>
#include <map>

#include "app/replay/panel_parts.h"
#include "app/replay/text_code.h"
#include "h3/adv/object_visit.h"
#include "h3/combat/battle.h"
#include "h3/game/hero_state.h"
#include "h3/game/town_state.h"
#include "h3/ui/hd_box.h"
#include "h3/ui/mods/mods_widgets.h"
#include "h3/ui/sprite.h"

namespace app::replay {

using h3::ui::Bitmap16;
using h3::ui::mods::FrameBox;
using h3::ui::mods::Pack;

namespace {
// Pictures of the map's and the battle's pointers and of the small creatures, by frame.
constexpr int kMapHero = 2, kMapCastle = 3, kMapHorse = 4, kMapSwords = 5, kMapMeeting = 8, kMapHand = 9;
constexpr int kFieldBow = 3, kFieldWall = 16, kFieldHeal = 17, kBallista = 147;
constexpr int kLossRows = 2;  // ours, theirs
constexpr int kWhite = 1, kGold = 7;  // the game's text colours (TColor)
constexpr uint32_t kFrameLight = 0xC8A050, kFrameDark = 0x3A2810, kFrameEdge = 0x100A04, kNowRow = 0x66491C, kHoverRow = 0x3C3020, kRoundRow = 0x161008,
                   kOpenRound = 0x38280F, kLine = 0x4A3C28;
constexpr uint32_t kPassed = 0xD8A840, kAhead = 0x58606C, kFight = 0xE04030, kFightHover = 0xFF9080, kQuiet = 0x605850,
                   kOurs = 0x3078E0, kTheirs = 0xC83020, kNote = 0x90C8F0, kAsk = 0xFFC030, kDimSign = 0x5C5850,
                   kBright = 0xFFFFFF, kSpentRgb = 0xF05038;
// The players' colours, a little brighter than the flags': thin bands on dark glass.
constexpr uint32_t kPlayerRgb[] = {0xE82818, 0x3870F0, 0xC8A070, 0x40A020, 0xF09020, 0x9838B0, 0x20A8B0, 0xE08898};
// A town's buildings as its hall shows them, by the town's kind.
constexpr const char* kBuildings[] = {"HALLCSTL.def", "HALLRAMP.def", "HALLtowr.def", "HALLINFR.def", "HALLNECR.def",
                                      "HALLDUNG.def", "HALLSTRN.def", "HALLFORT.def", "HALLELEM.def"};
constexpr int kIcon = 22, kFace = 33, kObjectWidth = 36, kBubble = 14, kPadX = 3, kLineRoom = 1;
constexpr int kWider = 6;  // a picture that is wider than high
}  // namespace

void Panel::Parts::Glass(Bitmap16& to, const Rect& r) const { to.FillColour(r.x, r.y, r.w, r.h, Pack(kGlass)); }
// The game's gold, one line of it between two dark ones: it is seen on the black of the unknown and on the grass alike.
void Panel::Parts::Frame(Bitmap16& to, const Rect& r) const {
    FrameBox(to, r.x, r.y, r.w, r.h, Pack(kFrameEdge), 1);
    FrameBox(to, r.x + 1, r.y + 1, r.w - 2, r.h - 2, Pack(kFrameLight), 1);
    FrameBox(to, r.x + 2, r.y + 2, r.w - 4, r.h - 4, Pack(kFrameEdge), 1);
}
void Panel::Parts::Text(Bitmap16& to, const h3::res::Font* font, const std::string& s, const Rect& r, int color,
                        uint32_t align) const {
    if (font && !s.empty() && r.w > 0 && r.h > 0)
        font->DrawBoundedString(s.c_str(), to.Text(), r.x, r.y, r.w, r.h, color, align, -1);
}
std::string Panel::Parts::Cut(const h3::res::Font* font, std::string s, int w) const {
    if (!font || font->StringWidth(s.c_str()) <= w) return s;
    while (!s.empty() && font->StringWidth((s + "...").c_str()) > w) s.pop_back();
    return s + "...";
}

void Panel::Parts::DrawButton(Bitmap16& to, const PanelButton& b, bool down) {
    const Rect& r = b.at;
    const bool hover = b.on && r.Has(hoverX, hoverY);
    const int move = down ? 1 : 0;
    const bool plated = b.command == Command::kStopHere || ((b.command == Command::kToMap || b.command == Command::kToResults || b.command == Command::kIntoBattle) && !b.text.empty());
    if (b.command == Command::kFollow) {
        to.FillColour(r.x, r.y, r.w, r.h, Pack(hover ? kNowRow : kRoundRow));
        FrameBox(to, r.x, r.y, r.w, r.h, Pack(kFrameLight), 1);
    }
    if (plated) {
        constexpr int kExitSize = 15, kExitLeft = 6, kExitRoom = 4;
        to.FillColour(r.x, r.y, r.w, r.h, Pack(down ? kFrameDark : hover ? kNowRow : kRoundRow));
        FrameBox(to, r.x, r.y, r.w, r.h, Pack(kFrameLight), 1);
        if (b.sign == Sign::kExit) pictures.Of(b.sign, kExitSize, !b.on ? kDimSign : hover ? kBright : kGoldRgb).DrawIn(to, r.x + kExitLeft, r.y + move, kExitSize + kExitRoom, r.h);
        return Text(to, medium, b.text, {r.x + move, r.y + move, r.w, r.h}, !b.on ? grey : hover ? kWhite : kGold, kMiddle);
    }
    const uint32_t own = b.command == Command::kNextComment    ? kNote
                         : b.command == Command::kNextQuestion ? kAsk
                         : b.command == Command::kReveal && player.Reveal() ? kBright
                                                                             : kGoldRgb;
    const Picture& sign = pictures.Of(b.sign, b.size, !b.on ? kDimSign : hover || down ? kBright : own);
    if (b.text.empty()) return sign.DrawIn(to, r.x, r.y + move, r.w, r.h);
    sign.DrawIn(to, r.x, r.y + move, b.size + 4, r.h);
    Text(to, small, b.text, {r.x + b.size + 5, r.y + move, r.w - b.size - 5, r.h}, hover ? kWhite : kGold, kLeft);
}

void Panel::Parts::DrawBar(Bitmap16& to, const Scroll& s) const {
    if (s.all <= s.seen) return;
    const Rect t = s.Thumb();
    const bool hover = s.bar.Has(hoverX, hoverY);
    to.FillColour(s.bar.x + 5, s.bar.y, s.bar.w - 8, s.bar.h, Pack(kLine));
    to.FillColour(t.x + 3, t.y, t.w - 4, t.h, Pack(hover || held == Held::kRows ? kPassed : kAhead));
}

// A thin line: gold as far as the play is; small swords for the battles; at the end a band of each other player's turn.
void Panel::Parts::DrawTime(Bitmap16& to) {
    constexpr int kThick = 3;
    const int now = player.StepNow(), y = time.y + (time.h - kThick) / 2, current = CurrentRow();
    for (const TimePart& p : parts) {
        if (p.kind == TimePart::kTurn) {
            const bool hover = Rect{p.x, time.y, p.w, time.h}.Has(hoverX, hoverY) || p.entry == current;
            to.FillColour(p.x + 1, hover ? y - 3 : y, p.w - 1, hover ? kThick + 6 : kThick,
                          Pack(kPlayerRgb[size_t(At(p.entry).player) % std::size(kPlayerRgb)]));
            continue;
        }
        const bool over = now >= p.to;
        const uint32_t done = p.kind == TimePart::kQuiet ? kQuiet : kPassed;
        const int gap = p.kind == TimePart::kRound && p.w > 3 ? 1 : 0;
        to.FillColour(p.x, y, std::max(1, p.w - gap), kThick, Pack(over ? done : kAhead));
        if (!over && now > p.from)
            to.FillColour(p.x, y, std::max(1, p.w * (now - p.from) / std::max(1, p.to - p.from)), kThick, Pack(done));
    }
    for (const TimePart& p : parts) {
        if (p.kind != TimePart::kFight) continue;
        const Rect at{p.x, time.y, p.w, time.h};
        const bool hover = at.Has(hoverX, hoverY) || (now >= p.from && now < p.to);
        constexpr int kSwords = 14;
        Glass(to, {at.x + 1, y, at.w - 2, kThick});
        pictures.Of(Sign::kSwords, kSwords, hover ? kFightHover : kFight).DrawIn(to, at.x, at.y, at.w, at.h);
    }
    const int x = std::max(time.x, std::min(XOfStep(now), time.Right() - 3));
    to.FillColour(x, y - 4, 3, kThick + 8, 0xffff);
    if (const RowNumber n = NumberOfRow(); n.of) Text(to, small, std::to_string(n.row) + " / " + std::to_string(n.of), progress, kGold, kRight);
}

const Picture& Panel::Parts::Gain(const Entry::Got& g, int size) {
    if (g.what == Entry::kTroops) return pictures.Creature(g.sub, size, size);
    if (g.what == Entry::kArtifact || g.what == Entry::kWorn) return pictures.Def("artifact.def", g.sub, size, size);
    if (g.what == Entry::kWalk) return pictures.Def("cradvntr.def", kMapHorse, size - 2, size - 2, true);
    if (g.what == Entry::kSkill) return pictures.Def("pskil32.def", g.sub, size - 2, size - 2);
    if (g.what == Entry::kSpell) return pictures.Def("spellint.def", g.sub + 1, size + kWider, size);
    if (g.what == Entry::kPerk) return pictures.Def("secsk32.def", (g.sub + 1) * h3::game::kSkillMasteryCount - 1 + g.count, size, size);
    return pictures.Def("resource.def", g.sub, size, size, true);
}

const Picture& Panel::Parts::Icon(const Entry& e, int size) {
    constexpr uint32_t kCheatRgb = 0xF05030;
    constexpr int kSmaller = 4;  // a drawn sign than a picture of the game
    switch (e.what) {
    case Entry::kWalk: return pictures.Def("cradvntr.def", kMapHorse, size, size, true);
    case Entry::kFight: return pictures.Def("pskil32.def", 0, size, size);
    case Entry::kSiege: return pictures.Def("cprsmall.def", kBallista, size, size);
    case Entry::kBuilding:
        if (e.town >= 0) return pictures.Def(kBuildings[size_t(app.state.game.towns[size_t(e.town)].type) % std::size(kBuildings)], e.sub, 2 * size, size);
        [[fallthrough]];
    case Entry::kTownGate: return pictures.Def("cradvntr.def", kMapCastle, size, size, true);
    case Entry::kMeeting: return pictures.Def("cradvntr.def", kMapMeeting, size, size, true);
    case Entry::kArtifact: return pictures.Def("artifact.def", e.sub, size, size);
    case Entry::kResource: return pictures.Def("resource.def", e.sub, size, size, true);
    case Entry::kTroops: return pictures.Creature(e.sub, size, size);
    case Entry::kNewHero: return pictures.Def("cradvntr.def", kMapHero, size, size, true);
    case Entry::kFlag: return pictures.Of(Sign::kFlag, size - kSmaller, kPlayerRgb[size_t(std::max(0, e.player)) % std::size(kPlayerRgb)]);
    case Entry::kEvent: return pictures.Object("avzevnt0.def", size + kWider, size);
    case Entry::kLost:
    case Entry::kCheat: return pictures.Of(Sign::kQuestion, size - kSmaller, kCheatRgb);
    case Entry::kOption:
    case Entry::kRules: return pictures.Of(Sign::kSettings, size - kSmaller, kGoldRgb);
    case Entry::kSpell:
        if (e.sub >= 0) return pictures.Def("spellint.def", e.sub + 1, size + kWider, size);
        return pictures.Def("iam007.def", 0, size, size);
    case Entry::kThoughts: return pictures.Def("iam004.def", 0, size, size);
    case Entry::kTurnOver: return pictures.Def("cradvntr.def", 1, size, size, true);
    case Entry::kStep: return pictures.Def("crcombat.def", 1, size, size, true);
    case Entry::kPlaced: return pictures.Of(Sign::kSwap, size - kSmaller, kGoldRgb);
    case Entry::kBegun:
    case Entry::kStrike: return pictures.Def("cradvntr.def", kMapSwords, size, size, true);
    case Entry::kShot: return pictures.Def("crcombat.def", kFieldBow, size, size, true);
    case Entry::kDefend: return pictures.Def("pskil32.def", 1, size, size);
    case Entry::kWait: return pictures.Def("cradvntr.def", 1, size, size, true);
    case Entry::kWall: return pictures.Def("crcombat.def", kFieldWall, size, size, true);
    case Entry::kHeal: return pictures.Def("crcombat.def", kFieldHeal, size, size, true);
    case Entry::kLeave: return pictures.Def(e.sub == Entry::kSurrendered ? "icm001.def" : "icm002.def", 0, size + kWider, size);
    default: return pictures.Deed(e, size);
    }
}

const Picture& Panel::Parts::TownPicture(int town, int w, int h) {
    const auto& t = app.state.game.towns[size_t(town)];
    return pictures.Def("itpa.def", h3::game::TownPortraitFrame(t, true), w, h);
}
// What a hero came to: the object as the map shows it, small; a town as the adventure screen's list does.
const Picture& Panel::Parts::ObjectOf(const Entry& e, int w, int h) {
    if (e.what == Entry::kTownGate && e.town >= 0) return TownPicture(e.town, w, h);
    if (e.what == Entry::kTroops || e.picture.empty() || e.picture == "default.def") return Icon(e, kIcon);  // the last: a map's object nobody is to see
    const Picture& p = pictures.Object(e.picture, w, h);
    return p.w ? p : Icon(e, kIcon);
}

// The sign of a comment or a question at the row's right end.
void Panel::Parts::DrawMark(Bitmap16& to, const Entry& e, const Rect& at, int& right, bool comment) {
    if (!comment) return;
    right -= kBubble;
    const Rect sign{right, at.y, kBubble, at.h};
    const bool asks = e.Asks();
    pictures.Of(asks ? Sign::kQuestion : Sign::kComment, kBubble, asks ? kAsk : kNote).DrawIn(to, sign.x, sign.y, sign.w, sign.h);
    tips.push_back({sign, CoreGameText(asks ? "replay.tip.isQuestion" : "replay.tip.isComment")});
    right -= 4;
}

static constexpr int kWordsGap = 3;  // between a picture and its words

int Panel::Parts::WidthOf(const Piece& p) const {
    const int own = p.picture ? std::max(p.room, p.picture->w) + (p.mark ? p.mark->w + 1 : 0) : 0;
    return own + (p.text.empty() ? 0 : small->StringWidth(p.text.c_str()) + (own ? kWordsGap : 0));
}
int Panel::Parts::DrawPiece(Bitmap16& to, const Piece& p, int x, int y, int h) const {
    if (p.picture) {
        const int room = std::max(p.room, p.picture->w);
        p.picture->DrawIn(to, x, y, room, h);
        x += room;
        if (p.mark) p.mark->DrawIn(to, x + 1, y, p.mark->w, h), x += p.mark->w + 1;
        x += p.text.empty() ? 0 : kWordsGap;
    }
    const int w = p.text.empty() ? 0 : small->StringWidth(p.text.c_str());
    Text(to, small, p.text, {x, y, w + 2, h}, p.color, kLeft);
    return x + w;
}

Panel::Parts::Piece Panel::Parts::HeroPiece(int hero) {
    const auto& heroes = app.state.game.heroes;
    return {&pictures.Hero(hero, kFace, kIcon), "", kWhite, kFace, hero >= 0 && size_t(hero) < heroes.size() ? std::string(heroes[size_t(hero)].name) : ""};
}

std::string Panel::Parts::GainName(const Entry::Got& g) const {
    const auto line = [&](h3::game::TextFileId file, int i) {
        const auto& lines = app.data.early.db.texts.File(file).lines;
        return i >= 0 && size_t(i) < lines.size() && lines[size_t(i)] ? std::string(lines[size_t(i)]) : "";
    };
    const auto name = [&](const auto* list, auto field) { return list && g.sub >= 0 && size_t(g.sub) < list->size() ? std::string((*list)[size_t(g.sub)].*field) : ""; };
    const auto& tables = app.data.heroTables;
    constexpr const char* kSkills[] = {"replay.skill.attack", "replay.skill.defense", "replay.skill.power", "replay.skill.knowledge", "replay.skill.experience"};
    switch (g.what) {
    case Entry::kTroops: return name(tables.creatures, &std::decay_t<decltype((*tables.creatures)[0])>::namePlural);
    case Entry::kWorn:
    case Entry::kArtifact: return name(tables.artifacts, &std::decay_t<decltype((*tables.artifacts)[0])>::name);
    case Entry::kSpell: return name(tables.spells, &std::decay_t<decltype((*tables.spells)[0])>::name);
    case Entry::kResource: return line(h3::game::TextFileId::ResourceNames, g.sub);
    case Entry::kSkill: return CoreGameText(kSkills[size_t(g.sub) % std::size(kSkills)]);
    case Entry::kPerk: {
        const auto& perks = app.data.early.db.secondarySkills;
        return (g.sub >= 0 && size_t(g.sub) < perks.size() ? std::string(perks[size_t(g.sub)].name) : "") + " (" + line(h3::game::TextFileId::SkillLevelNames, g.count - 1) + ")";
    }
    case Entry::kWalk: return CoreGameText("replay.skill.movement");
    default: return "";
    }
}

// The things of a line about troops or artifacts put in order are found by their names: the line is made of them.
std::vector<Panel::Parts::Piece> Panel::Parts::LinePieces(const std::string& line) {
    const size_t colon = line.rfind(": ");
    if (colon == std::string::npos) return {};
    const auto thing = [&](const std::string& text) {
        Entry::Got best;
        size_t longest = 0;
        const auto look = [&](int what, const auto* list) {
            Entry::Got g{what, 0, 0};
            for (; list && size_t(g.sub) < list->size(); ++g.sub)
                if (const std::string name = GainName(g); name.size() > longest && text.compare(0, name.size(), name) == 0 && (text.size() == name.size() || text[name.size()] == ' '))
                    longest = name.size(), best = g;
        };
        look(Entry::kTroops, app.data.heroTables.creatures);
        look(Entry::kArtifact, app.data.heroTables.artifacts);
        return std::pair{best, longest};
    };
    std::vector<Piece> out{{nullptr, line.substr(0, colon + 1), kWhite}};
    // What was put on or taken off has its arrow.
    const auto says = [&](const char* key) {
        const std::string words = CoreGameText(key, {{"artifact", ""}});
        return colon + 2 >= words.size() && line.compare(colon + 2 - words.size(), words.size(), words) == 0;
    };
    constexpr int kMark = 11;
    const Picture* const mark = says("replay.did.worn") ? &pictures.Of(Sign::kArrowUp, kMark, kOnRgb) : says("replay.did.unworn") ? &pictures.Of(Sign::kArrowDown, kMark, kOffRgb) : nullptr;
    bool any = false;
    constexpr std::string_view kThen = ": ", kAnd = ", ";
    for (size_t from = colon + kThen.size(); from < line.size();) {
        const size_t end = std::min(line.find(kAnd, from), line.size());
        const std::string one = line.substr(from, end - from);
        const auto [g, length] = thing(one);
        any |= length > 0;
        if (length) out.push_back({&Gain(g, kIcon), one.substr(std::min(one.size(), length + 1)), kGold, 0, one.substr(0, length), mark});
        else out.push_back({nullptr, one, kWhite});
        from = end + kAnd.size();
    }
    return any ? out : std::vector<Piece>{};
}

// What it brought, each with its number; `all`: also what it took.
std::vector<Panel::Parts::Piece> Panel::Parts::GotPieces(const Entry& e, bool all) {
    std::vector<Piece> out;
    // Everybody knows what a learning stone gives.
    constexpr int kExperience = 4;
    const auto& objects = app.data.early.db.texts.File(h3::game::TextFileId::AdvObjNames).lines;
    constexpr size_t kStone = size_t(h3::adv::object::kLearningStone);
    const bool stone = !all && e.kind == Entry::kVisit && e.what == Entry::kObject && kStone < objects.size() && objects[kStone] && FromUtf8(e.words) == objects[kStone];
    const auto trades = [&] { return e.kind == Entry::kExchange || e.what == Entry::kTrade || e.what == Entry::kArtifactSold || e.what == Entry::kArtifactBought || e.what == Entry::kTroopsSold; };
    const bool one = e.who - e.sub == 1;  // level
    const auto describe = [&](int artifact) {
        const auto* list = app.data.heroTables.artifacts;
        std::string text = list && artifact >= 0 && size_t(artifact) < list->size() ? (*list)[size_t(artifact)].description : "";
        std::erase_if(text, [](char c) { return c == '{' || c == '}' || c == '\r'; });
        return text;
    };
    for (const Entry::Got& g : e.got) {
        if (g.what == Entry::kWorn || (g.what == Entry::kSpell && g.count < 0)) continue;  // its lines say it; the other hero has learned it
        if (g.what == Entry::kUpgraded) {
            constexpr int kMark = 11;
            const Entry::Got from{Entry::kTroops, g.sub, 0}, into{Entry::kTroops, h3::game::CreatureUpgrade(g.sub, app.data.heroTables), 0};
            if (all) out.push_back({&Gain(from, kIcon), "", kWhite, 0, GainName(from)}), out.push_back({&pictures.Of(Sign::kNext, kMark, kGoldRgb)});
            out.push_back({&Gain(into, kIcon), std::to_string(g.count), kGold, 0, GainName(into), &pictures.Of(Sign::kUpgrade, kMark, kGoldRgb)});
            continue;
        }
        if (stone && g.what == Entry::kSkill && g.sub == kExperience) continue;
        if (!all && e.what == Entry::kLevel && (!one || (g.what == Entry::kSkill && g.sub == kExperience))) continue;  // the details say them
        if (!all && ((g.count < 0 && e.what != Entry::kDismissed && !trades()) || (g.what == Entry::kSkill && e.kind == Entry::kBattle))) continue;
        Piece p;
        // The row's own icon is this thing already.
        const bool same = !all && ((g.what == e.what && g.sub == e.sub && e.kind == Entry::kVisit) || (g.what == Entry::kArtifact && (e.what == Entry::kMachine || e.what == Entry::kBook)));
        if (!same) p.picture = &Gain(g, kIcon), p.tip = GainName(g);
        if (g.what == Entry::kArtifact && !same)
            if (const std::string text = describe(g.sub); !text.empty()) p.tip = text.find(p.tip) == std::string::npos ? p.tip + "\n" + text : text;
        if (g.count && !(g.what == Entry::kArtifact && g.count == 1)) p.text = (all && g.count > 0 ? "+" : "") + std::to_string(g.count), p.color = g.count > 0 ? green : red;
        if (g.what == Entry::kSpell) p.text.clear();
        if (g.what == Entry::kPerk) p.text.clear();  // its level is in the picture
        if (all && g.what == Entry::kArtifact && g.count == -1) p.text = "-1", p.color = red;
        if (p.picture || !p.text.empty()) out.push_back(std::move(p));
    }
    return out;
}

std::vector<Panel::Parts::Piece> Panel::Parts::PreparedPieces(const Entry& e, int room) {
    constexpr int kFew = 3, kMark = 11, kBetween = 5, kSign = kIcon - 5;
    std::vector<Piece> troops, things;
    int on = 0, off = 0, made = 0;
    for (const Entry::Got& g : e.got) {
        const Picture* const mark = g.what != Entry::kWorn ? nullptr : g.count > 0 ? &pictures.Of(Sign::kArrowUp, kMark, kOnRgb) : &pictures.Of(Sign::kArrowDown, kMark, kOffRgb);
        (g.what == Entry::kTroops ? troops : things).push_back({&Gain(g, kIcon), "", kWhite, 0, GainName(g), mark});
        (g.what == Entry::kTroops ? made : g.what != Entry::kWorn ? made : g.count > 0 ? on : off) += g.what == Entry::kTroops ? 0 : 1;
    }
    const auto width = [&] {
        int w = 0;
        for (const auto* const some : {&troops, &things})
            for (const Piece& p : *some) w += WidthOf(p) + kBetween;
        return w;
    };
    if (int(things.size()) > kFew || width() > room) {
        const bool many = things.size() > 1;
        if (many) {
            things.assign(1, {&pictures.Of(Sign::kArtifacts, kSign, kGoldRgb), made ? std::to_string(made) : "", kGold});
            if (on) things.push_back({&pictures.Of(Sign::kArrowUp, kMark, kOnRgb), std::to_string(on), green});
            if (off) things.push_back({&pictures.Of(Sign::kArrowDown, kMark, kOffRgb), std::to_string(off), red});
        }
    }
    if (width() > room && troops.size() > 1) troops.assign(1, {&pictures.Of(Sign::kTroops, kSign, kGoldRgb), std::to_string(troops.size()), kGold});
    troops.insert(troops.end(), things.begin(), things.end());
    return troops;
}

// With whom an exchange was: the other hero, a town's garrison.
Panel::Parts::Piece Panel::Parts::OtherOf(const Entry& e) {
    if (e.foeHero >= 0 || e.town < 0) return HeroPiece(e.foeHero);
    return {&TownPicture(e.town, kFace, kIcon), "", kWhite, kFace, std::string(app.state.game.towns[size_t(e.town)].name)};
}
std::vector<Panel::Parts::Piece> Panel::Parts::ExchangePieces(const Entry& e, bool first) {
    std::vector<Piece> out{first ? HeroPiece(e.hero) : OtherOf(e)};
    Entry one = e;
    one.got.clear();
    for (Entry::Got g : e.got)
        if (g.count = first ? g.count : -g.count; g.count > 0) one.got.push_back(g);
    for (Piece& p : GotPieces(one, true)) out.push_back(std::move(p));
    if (one.got.empty()) out.push_back({nullptr, CoreGameText("replay.did.gotNothing"), grey});
    return out;
}

bool Panel::Parts::IsPlace(const Entry& e) {
    return (e.town >= 0 && e.what == Entry::kTownGate) || e.DoneInTown();
}

// Its text, each line of it on its own.
std::string Panel::Parts::TextOf(const Entry& e) const {
    std::string text = FromUtf8(e.text);
    std::replace(text.begin(), text.end(), Entry::kLine, '\n');
    return text;
}

std::string Panel::Parts::TownName(const Entry& e) const {
    return IsPlace(e) || (e.what == Entry::kSiege && e.town >= 0) ? std::string(app.state.game.towns[size_t(e.town)].name) : "";
}

// Its sign and what it brought (or took) are the whole of it.
static bool PicturesSay(const Entry& e) {
    switch (e.what) {
    case Entry::kDismissed:
    case Entry::kJoined:
    case Entry::kUpgraded:
    case Entry::kRecruited:
    case Entry::kMachine:
    case Entry::kBook:
    case Entry::kTrade:
    case Entry::kArtifactBought:
    case Entry::kArtifactSold:
    case Entry::kTroopsSold:
    case Entry::kLearned:
    case Entry::kTownGift:
    case Entry::kPrepared:
    case Entry::kMeeting:
    case Entry::kIncome: return !e.got.empty();
    default: return false;
    }
}
// The words of a row: a place's name, and what no picture says.
std::string Panel::Parts::RowWords(const Entry& e, bool named) const {
    if (e.what == Entry::kFlag) return "";  // its colour
    if (e.what == Entry::kTownGate || e.kind == Entry::kBuild || e.kind == Entry::kBuy) return named ? TownName(e) : "";
    // A walk, a battle, a thing taken from the map are what their pictures show; what was done is always said.
    const bool own = e.kind == Entry::kMove || e.kind == Entry::kBattle || e.what == Entry::kWalk ||
                     (e.kind == Entry::kVisit && e.what != Entry::kObject && e.what != Entry::kJoined);
    if (PicturesSay(e) || (e.Found() && !e.got.empty())) return "";
    if (e.kind == Entry::kExchange) return CoreGameText("replay.did.nothingPassed");
    if (e.what == Entry::kLevel && named && e.who - e.sub > 1) return CoreGameText("replay.did.levels", {{"from", e.sub}, {"to", e.who}});
    return own ? "" : FromUtf8(e.words.empty() ? e.text : e.words);
}

Panel::Parts::Piece Panel::Parts::FoePiece(const Entry& e) {
    if (e.foeHero >= 0) return HeroPiece(e.foeHero);
    if (e.foe >= 0) return {&pictures.Creature(e.foe, kIcon, kIcon), std::to_string(e.foes), kGold, 0, GainName({Entry::kTroops, e.foe, 0})};
    return {nullptr, e.what == Entry::kSiege ? "" : FromUtf8(e.words), kGold};
}
// Another player's hero comes to us: it is the first of the row, ours the one that is attacked.
static bool Attacked(const Entry& e) { return e.kind == Entry::kBattle && e.side == 1 && e.foeHero >= 0; }

// Its creatures have the upgrade's sign each.
static bool Arrows(const Entry& e) { return e.what == Entry::kUpgraded && !e.got.empty(); }
// So has an income: what it brought is its picture.
static bool Itself(const Entry& e) { return Arrows(e) || (e.what == Entry::kIncome && !e.got.empty()); }

// What stands after a row's icon: the enemy, the other hero, the place's name, what it brought.
std::vector<Panel::Parts::Piece> Panel::Parts::Pieces(const Entry& e, bool named) {
    std::vector<Piece> out;
    if (e.kind == Entry::kBattle) {
        if (e.what == Entry::kSiege && e.town >= 0) out.push_back({&TownPicture(e.town, kFace, kIcon), named ? TownName(e) : "", kWhite, 0, TownName(e)});
        if (Attacked(e) && e.hero >= 0) {
            out.push_back(HeroPiece(e.hero));
        } else if (Attacked(e)) {  // a garrison: the most of its troops
            if (e.foe >= 0) out.push_back({&pictures.Creature(e.foe, kIcon, kIcon), std::to_string(e.foes), kGold, 0, GainName({Entry::kTroops, e.foe, 0})});
        } else {
            out.push_back(FoePiece(e));
        }
        if (e.what == Entry::kSiege && e.side == 0 && e.won == 1) {  // taken: ours now
            const auto& players = app.state.game.players;
            const auto us = std::find_if(std::begin(players), std::end(players), [](const auto& p) { return p.human; });
            constexpr int kFlagSize = 14;
            if (us != std::end(players)) {
                const int player1 = int(us - std::begin(players));
                out.push_back({&pictures.Of(Sign::kFlag, kFlagSize, kPlayerRgb[size_t(player1) % std::size(kPlayerRgb)]), "", kWhite, 0, app.ColorName(player1)});
            }
        }
        if (e.sub > 0) {  // it was left
            Entry way;
            way.what = Entry::kLeave, way.sub = e.sub;
            out.push_back({&Icon(way, kIcon), "", kWhite, 0, CoreGameText(EndOf(e).text)});
        }
    } else if (e.kind == Entry::kExchange) {
        out.push_back(OtherOf(e));
    }
    if (const std::string words = RowWords(e, named); !words.empty()) out.push_back({nullptr, words, kWhite});
    constexpr int kFlagSize = 14;
    if (e.what == Entry::kTownGate && e.player >= 0)
        out.push_back({&pictures.Of(Sign::kFlag, kFlagSize, kPlayerRgb[size_t(e.player) % std::size(kPlayerRgb)])});
    return out;
}

// A thing done on the map, in pictures: who, the horse if it took a way, what, what it brought; at the right the movement
// points, a battle's way in, in the colour of its end.
void Panel::Parts::DrawThing(Bitmap16& to, const Row& row, const Rect& at, bool comment) {
    const Entry& e = At(row.entry);
    const Entry* const way = row.from != row.entry && At(row.from).kind == Entry::kMove ? &At(row.from) : nullptr;
    constexpr int kBetween = 5, kHorse = 20, kFlagSize = 14;
    const int within = BattleIn(row);
    const bool fight = e.kind == Entry::kBattle, place = IsPlace(e);
    // The columns at the right, the same in every row: a battle's door, a remark's sign, the points left, the points spent. The row's own
    // things go on up to the first of those it has.
    constexpr int kApart = 3;
    const auto wide = [&](const char* text) { return small->StringWidth(text) + 1; };
    const int spentAt = at.x + at.w - kPadX, leftAt = spentAt - wide("(-8888)") - kApart, markAt = leftAt - wide("8888") - kApart, doorAt = markAt - kBubble - kApart;
    int x = at.x + kPadX, right = spentAt;
    if (within >= 0) {
        const int won = At(within).won;
        right = doorAt - kIcon;
        const Rect door{right, at.y, kIcon, at.h};
        doors.push_back({door, within});
        constexpr uint32_t kWonRgb = 0x60D040, kLostRgb = 0xF05038;
        // A button with crossed swords: green for a battle won, red for one lost.
        const bool over = door.Has(hoverX, hoverY);
        to.FillColour(door.x + 1, door.y + 2, door.w - 2, door.h - 4, Pack(over ? kNowRow : kRoundRow));
        FrameBox(to, door.x + 1, door.y + 2, door.w - 2, door.h - 4, Pack(kFrameLight), 1);
        pictures.Of(Sign::kSwords, 13, over ? kBright : won < 0 ? kGoldRgb : won ? kWonRgb : kLostRgb).DrawIn(to, door.x, door.y, door.w, door.h);
        std::string words = CoreGameText("replay.tip.enter");
        if (won >= 0) words = CoreGameText(EndOf(At(within)).text) + ". " + words;
        tips.push_back({door, words});
    }
    int mark = markAt;
    DrawMark(to, e, at, mark, comment);
    if (comment) right = std::min(right, mark);
    const auto put = [&](const std::string& text, int color, int end) {
        const int w = wide(text.c_str());
        Text(to, small, text, {end - w, at.y, w, at.h}, color, kRight);
        right = std::min(right, end - w);
    };
    const auto [spent, left1] = PointsOf(player.Entries(), row.All(), row.entry);
    if (spent > 0) put("(-" + std::to_string(spent) + ")", red, spentAt);
    if (spent > 0 && left1 >= 0) put(std::to_string(left1), kWhite, leftAt);
    right -= kBetween;  // or a number at the left would run into it

    const auto draw = [&](const Picture& p, int room) {
        p.DrawIn(to, x, at.y, room, at.h);
        x += room + kBetween;
    };
    if (e.what == Entry::kFlag) {  // each leads to its own turn
        for (const int i : row.All()) {
            const Rect flag{x, at.y, kIcon, at.h};
            draw(Icon(At(i), kIcon), kIcon);
            flags.push_back({flag, i});
            tips.push_back({flag, TextOf(At(i))});
        }
        return;
    }
    if (fight && e.player >= 0) draw(pictures.Of(Sign::kFlag, kFlagSize, kPlayerRgb[size_t(e.player) % std::size(kPlayerRgb)]), kFlagSize - 2);
    const int first = Attacked(e) ? e.foeHero : e.hero;
    const bool rider = first >= 0;
    if (rider) draw(pictures.Hero(first, kFace, kIcon), kFace);
    if (rider && (way || spent > 0 || e.what == Entry::kWalk)) draw(pictures.Def("cradvntr.def", kMapHorse, kHorse, kHorse, true), kHorse);
    if (place)
        draw(TownPicture(e.town, kFace, kIcon), kFace);
    else if (e.what != Entry::kWalk && !Itself(e)) {  // the horse says it, the arrow at each creature
        const Picture& p = e.kind == Entry::kVisit ? ObjectOf(e, kObjectWidth, at.h - 1) : Icon(e, kIcon);
        draw(p, rider ? std::max(kIcon, p.w) : kFace);
    }
    std::vector<Piece> pieces = Pieces(e, false);
    const size_t named = pieces.size();
    std::vector<int> done = row.more;
    if (e.kind == Entry::kBuild || e.kind == Entry::kBuy) done.insert(done.begin(), row.entry);
    if (row.from != row.entry && !way) done.insert(done.begin(), row.from);
    const auto brought = [&](const Entry& o) {
        int room = right - x;
        for (const Piece& p : pieces) room -= WidthOf(p) + kBetween;
        for (Piece& p : o.what == Entry::kPrepared ? PreparedPieces(o, room) : GotPieces(o, false)) pieces.push_back(std::move(p));
    };
    if (std::find(done.begin(), done.end(), row.entry) == done.end()) brought(e);
    for (const int i : done) {
        if (At(i).what == Entry::kFlag) continue;
        if (fight && e.what == Entry::kSiege && At(i).what == Entry::kTownGate) continue;  // the siege has the flag
        if (At(i).what == Entry::kTownGate && At(i).player >= 0) {  // taken: ours now
            pieces.push_back({&pictures.Of(Sign::kFlag, kFlagSize, kPlayerRgb[size_t(At(i).player) % std::size(kPlayerRgb)]), "", kWhite, 0, app.ColorName(At(i).player)});
            continue;
        }
        if ((At(i).what == Entry::kNewHero || At(i).what == Entry::kFreed) && e.kind == Entry::kVisit) {  // in a tavern, out of a prison
            pieces.push_back({&pictures.Hero(At(i).hero, kFace, kIcon)});
            continue;
        }
        // What came with it: its sign, if what it brought does not say all.
        if (const Entry& o = At(i); i != row.entry && o.what != Entry::kEvent && o.what != Entry::kRecruited && !Itself(o) && o.kind != Entry::kBuy && o.kind != Entry::kVisit && o.kind != Entry::kMove)
            pieces.push_back({&Icon(o, kIcon)});
        else if (o.kind == Entry::kBuild)
            pieces.push_back({&Icon(o, kIcon)});
        if (At(i).what == Entry::kLevel && i != row.entry) pieces.push_back({nullptr, FromUtf8(At(i).words), kWhite});
        brought(At(i));
    }
    for (size_t i = 0; i < pieces.size(); ++i) {
        Piece& p = pieces[i];
        const bool lastOne = i + 1 == pieces.size();
        const int dots = lastOne ? 0 : small->StringWidth("...") + kBetween;
        if (i < named && !p.picture) p.text = Cut(small, p.text, right - x);
        // What does not fit is told by the row's hint and the details.
        if (i >= named && x + WidthOf(p) + dots > right) {
            Text(to, small, "...", {x, at.y, std::max(0, right - x), at.h}, kWhite, kLeft);
            break;
        }
        x = DrawPiece(to, p, x, at.y, at.h) + kBetween;
    }
}

// A stack's action: the stack, what it does, to whom; the damage and the killed.
void Panel::Parts::DrawAction(Bitmap16& to, const Entry& e, int times, const Rect& at, bool comment) {
    constexpr int kSide = 3;
    int x = at.x;
    if (e.side >= 0) to.FillColour(x, at.y, kSide, at.h - 1, Pack(e.side == At(battle).side ? kOurs : kTheirs));
    x += kSide + 3;
    if (e.what == Entry::kNoIcon)  // the battle's own word
        return Text(to, small, Cut(small, FromUtf8(e.text), at.w - 12), {x, at.y, at.w - 12, at.h}, grey, kLeft);
    constexpr int kTower = 149;
    const Picture& who = e.who == kTower ? pictures.Def("cradvntr.def", kMapCastle, kIcon, kIcon, true)
                         : e.who >= 0    ? pictures.Creature(e.who, kIcon, kIcon)
                                         : pictures.Hero(e.hero, kFace, kIcon);
    who.DrawIn(to, x, at.y, kFace, at.h);
    x += kFace + 3;
    Icon(e, kIcon - 4).DrawIn(to, x, at.y, kIcon + 4, at.h);
    x += kIcon + 8;
    int right = at.x + at.w - kPadX;
    constexpr int kMarkGap = 6;
    int mark = right - small->StringWidth("8888 (88)") - kMarkGap;  // a column, whatever the harm's width
    DrawMark(to, e, at, mark, comment);
    if (e.damage) {
        std::string harm = std::to_string(e.damage);
        if (e.kills) harm += " (" + std::to_string(e.kills) + ")";
        const int w = small->StringWidth(harm.c_str()) + 2;
        Text(to, small, harm, {right - w, at.y, w, at.h}, e.kills ? kGold : kWhite, kRight);
        right -= w + 4;
    }
    if (comment) right = std::min(right, mark);
    for (const Entry::Got& g : e.got) {  // a surrender's gold
        const std::string count = std::to_string(g.count);
        constexpr int kClose = 2, kApart = 4;
        const int w = small->StringWidth(count.c_str()) + kClose;
        Text(to, small, count, {right - w, at.y, w, at.h}, g.count > 0 ? green : red, kRight);
        right -= w + kIcon + kClose;
        Gain(g, kIcon).DrawIn(to, right, at.y, kIcon, at.h);
        right -= kApart;
    }
    // A spell has its name; a step, a stroke, a shot, a defence, a wait are what their pictures show.
    const bool named = e.what == Entry::kSpell || e.what == Entry::kLeave || e.what == Entry::kWall || e.what == Entry::kHeal || e.what == Entry::kCheat || e.what == Entry::kOption || e.what == Entry::kLost || e.what == Entry::kBegun;
    const std::string all = (named ? FromUtf8(e.words) : "") + (times > 1 ? (named ? " x" : "x") + std::to_string(times) : "");
    const std::string words = Cut(small, all, right - x - (e.whom >= 0 ? kIcon + 4 : 0));
    Text(to, small, words, {x, at.y, right - x, at.h}, kWhite, kLeft);
    if (e.whom >= 0) pictures.Creature(e.whom, kIcon, kIcon).DrawIn(to, x + small->StringWidth(words.c_str()) + 5, at.y, kIcon, at.h);
}

void Panel::Parts::DrawRow(Bitmap16& to, const Row& row, const Rect& at) {
    const Entry& e = At(row.entry);
    const bool hover = at.Has(hoverX, hoverY);
    if (e.kind == Entry::kRound) {
        const bool open = !row.quiet && row.entry + 1 < int(player.Entries().size()) && &row + 1 < rows.data() + rows.size() &&
                          At((&row + 1)->entry).kind != Entry::kRound;
        to.FillColour(at.x, at.y, at.w, at.h - 1, Pack(row.current ? kNowRow : open ? kOpenRound : kRoundRow));
        const std::string text = row.rounds > 1 ? CoreGameText("replay.rounds", {{"from", e.round + 1}, {"to", e.round + row.rounds}})
                                                : FromUtf8(e.text);
        Text(to, small, text, {at.x + 8, at.y, at.w - 16, at.h}, row.quiet ? grey : hover ? kWhite : kGold, kLeft);
        return;
    }
    if (row.current || hover) to.FillColour(at.x, at.y, at.w, at.h - 1, Pack(row.current ? kNowRow : kHoverRow));
    const std::vector<int> all = row.All();
    const bool comment = std::any_of(all.begin(), all.end(), [&](int i) { return HasComment(i); });
    std::string words;
    // The list shows a town by its picture: its name is told here.
    const std::string town = TownName(e);
    for (const int i : all) words += (words.empty() ? "" : "\n") + TextOf(At(i));
    if (words.find(town) == std::string::npos) words = town + "\n" + words;
    tips.push_back({at, words});
    battle >= 0 && e.kind == Entry::kAction ? DrawAction(to, e, row.rounds, at, comment)
                                            : DrawThing(to, row, at, comment);
}

void Panel::Parts::DrawList(Bitmap16& to) {
    int free = body.Right();  // the heading ends where its signs begin
    for (const PanelButton& b : buttons)
        if (b.at.y < list.y && b.at.x >= body.x && b.at.y >= body.y) free = std::min(free, b.at.x);
    constexpr int kTitleLeft = 9, kTitleRoom = 12, kLineLeft = 6;
    const Rect title{body.x + kTitleLeft, body.y, free - body.x - kTitleRoom, list.y - kUnderHead - body.y};
    std::string text = CoreGameText(battle >= 0 ? "replay.battleSteps" : "replay.steps");
    if (battle >= 0) text += ": " + FromUtf8(At(battle).words);
    if (battle >= 0 && small->StringWidth(text.c_str()) > title.w) text = FromUtf8(At(battle).words);
    Text(to, small, Cut(small, text, title.w), title, kGold, kLeft);
    to.FillColour(body.x + kLineLeft, list.y - kUnderHead - 1, body.w - 2 * kLineLeft, 1, Pack(kFrameLight));
    if (rows.empty())
        Text(to, small, CoreGameText(battle >= 0 && BattleTold() ? "replay.list.noneBattle" : battle < 0 && player.IndexReady() ? "replay.list.none" : "replay.list.empty"), list, grey, kMiddle);
    const int width = list.w - kScrollWidth;  // the bar's place is always kept: the columns stand still
    for (int i = 0; i < rowsAt.seen && rowsAt.top + i < int(rows.size()); ++i)
        DrawRow(to, rows[size_t(rowsAt.top + i)], {list.x, list.y + i * kRowHeight, width, kRowHeight});
    DrawBar(to, rowsAt);
}

// Who, the sign of what was done, to whom or where, what came of it and what it took: an entry as the box shows it.
std::vector<Panel::Parts::Piece> Panel::Parts::BoxPieces(const Entry& t, const Entry* before) {
    std::vector<Piece> out;
    constexpr int kFlagSize = 14;
    if (t.kind == Entry::kAction) {
        constexpr int kTower = 149;
        if (t.what == Entry::kNoIcon) return out;
        if (t.who == kTower) out.push_back({&pictures.Def("cradvntr.def", kMapCastle, kIcon, kIcon, true)});
        else if (t.who >= 0) out.push_back({&pictures.Creature(t.who, kIcon, kIcon), "", kWhite, 0, GainName({Entry::kTroops, t.who, 0})});
        else if (t.hero >= 0) out.push_back(HeroPiece(t.hero));
        out.push_back({&Icon(t, kIcon), FromUtf8(t.words), kWhite, 0, FromUtf8(t.words)});
        if (t.whom >= 0) out.push_back({&pictures.Creature(t.whom, kIcon, kIcon), t.kills ? "-" + std::to_string(t.kills) : "", red, 0, GainName({Entry::kTroops, t.whom, 0})});
        if (t.damage) out.push_back({nullptr, CoreGameText("replay.damage", {{"count", t.damage}}), kGold});
        if (t.lost && t.who >= 0 && t.who != kTower) out.push_back({&pictures.Creature(t.who, kIcon, kIcon), "-" + std::to_string(t.lost), red, 0, CoreGameText("replay.lossesOwn")});
        for (Piece& p : GotPieces(t, true)) out.push_back(std::move(p));
        return out;
    }
    if (t.kind == Entry::kBattle && t.player >= 0) out.push_back({&pictures.Of(Sign::kFlag, kFlagSize, kPlayerRgb[size_t(t.player) % std::size(kPlayerRgb)]), "", kWhite, 0, app.ColorName(t.player)});
    if (const int first = Attacked(t) ? t.foeHero : t.hero; first >= 0 && !(before && before->hero == first)) out.push_back(HeroPiece(first));
    const std::string words = FromUtf8(t.words);
    if (t.town >= 0 && IsPlace(t) && !(before && before->town == t.town)) out.push_back({&TownPicture(t.town, kFace, kIcon), "", kWhite, 0, TownName(t)});
    // A town's own row is its picture; every deed in it has its sign.
    // A thing picked up, a spell book: what was got is the sign itself.
    const bool itself = std::any_of(t.got.begin(), t.got.end(), [&](const Entry::Got& g) {
        return t.kind == Entry::kVisit ? g.what == t.what && g.sub == t.sub : t.what == Entry::kBook && g.what == Entry::kArtifact;
    });
    if (!itself && !Itself(t) && t.kind != Entry::kRound && t.what != Entry::kTownGate && t.kind != Entry::kBuy && t.kind != Entry::kBuild)
        out.push_back({&(t.kind == Entry::kVisit ? ObjectOf(t, kObjectWidth, kIcon) : Icon(t, kIcon)), t.kind == Entry::kVisit && (t.what == Entry::kBoat || t.what == Entry::kAnchor) ? words : "", kWhite, 0, t.kind == Entry::kBattle ? CoreGameText(t.what == Entry::kSiege ? "replay.siege" : "replay.fight") : words});
    for (Piece& p : Pieces(t, !(before && before->town == t.town))) out.push_back(std::move(p));
    if (t.what == Entry::kFlag) out.push_back({nullptr, words, kWhite});
    if (t.kind == Entry::kBuild) out.push_back({&Icon(t, kIcon), words, kWhite, 0, words});
    if (t.kind == Entry::kBattle && t.won >= 0) out.push_back({nullptr, CoreGameText(EndOf(t).within), t.won ? green : red});
    // What it was only about stands in its lines.
    for (const Entry::Got& g : t.got)
        if (g.count) {
            Entry one = t;
            one.got = {g};
            for (Piece& p : GotPieces(one, true)) out.push_back(std::move(p));
        }
    return out;
}

// All the words of the chosen row: what it is, what came of it, why.
void Panel::Parts::DrawBox(Bitmap16& to) {
    to.FillColour(body.x + 6, box.y - 2, body.w - 12, 1, Pack(kFrameLight));
    if (editing) return;
    struct Line {
        std::string text;
        int color;
        std::vector<Piece> pieces;  // pictures: this line and the next one's height
    };
    std::vector<Line> lines;
    const int width = box.w - kScrollWidth - 2 * kPadX - 2;
    const auto write = [&](const std::string& text, int color) {
        for (std::string& line : small->FillLines(text.c_str(), width)) lines.push_back({std::move(line), color, {}});
    };
    constexpr int kBetween = 8;
    const auto show = [&](std::vector<Piece> pieces) {
        while (!pieces.empty()) {
            if (WidthOf(pieces[0]) > width && !pieces[0].picture) {  // words longer than the box
                write(pieces[0].text, pieces[0].color);
                pieces.erase(pieces.begin());
                continue;
            }
            int w = 0;
            size_t n = 0;
            for (; n < pieces.size() && (n == 0 || w + WidthOf(pieces[n]) <= width); ++n) w += WidthOf(pieces[n]) + kBetween;
            lines.push_back({"", 0, {pieces.begin(), pieces.begin() + int(n)}});
            lines.push_back({"", 0, {}});
            pieces.erase(pieces.begin(), pieces.begin() + int(n));
        }
    };
    const int current = CurrentRow();
    if (!said.empty()) write(said, kWhite);
    if (player.What() != Player::Trouble::kNone) write(player.TroubleText(), red);
    else if (!player.Notice().empty()) write(player.Notice(), kGold);
    if (summary && battle < 0) {
        for (const std::string* s : {&about.result, &about.why})
            if (!s->empty()) write(FromUtf8(*s), kWhite);
        if (!about.ask.empty()) write(CoreGameText("replay.ask"), kGold), write(FromUtf8(about.ask), kWhite);
    } else if (current >= 0) {
        const bool comes = !player.Playing() && player.AtNextStep();
        const bool over = battle >= 0 && ResultsOpen(false);  // nothing of the fight comes any more
        const EntryPlace at = PlaceOf(player.Entries(), current);
        const bool done = comes && At(current).AtItsEnd() && at.step == player.StepNow();
        write(CoreGameText(over ? "replay.results" : done ? "replay.done" : comes ? "replay.comes" : "replay.goes"), kGold);
        const auto row = std::find_if(rows.begin(), rows.end(), [](const Row& r) { return r.current; });
        std::vector<int> told{current};  // a walk and what it led to
        if (row != rows.end()) told = row->All();
        if (over) told = {battle};
        const Entry& e = At(told[0]);
        const RowPoints points = PointsOf(player.Entries(), told, over || row == rows.end() ? told[0] : row->entry);
        const Entry* before = nullptr;
        for (const int i : told) {
            const Entry& t = At(i);
            if (t.kind == Entry::kMove) continue;
            // In pictures; under them what no picture says.
            const std::string words = TextOf(t);
            const bool passed = t.kind == Entry::kExchange && !t.got.empty();
            if (passed) show(ExchangePieces(t, true));
            std::vector<Piece> pieces = passed ? ExchangePieces(t, false) : BoxPieces(t, before);
            before = &t;
            const bool drawn = !pieces.empty();
            if (drawn) show(std::move(pieces));
            const size_t first = words.find('\n');
            const bool whole = !drawn || t.what == Entry::kLost || t.what == Entry::kCheat || t.what == Entry::kOption || t.what == Entry::kRules || t.what == Entry::kChanged ||
                               (t.kind == Entry::kAction && t.what != Entry::kLeave && t.what != Entry::kPlaced && words != FromUtf8(t.words) &&
                                words.find(": " + FromUtf8(t.words)) == std::string::npos);  // the game's line; its pictures say the rest
            for (size_t from = whole ? 0 : first == std::string::npos ? words.size() : first + 1; from < words.size();) {
                const size_t end = std::min(words.find('\n', from), words.size());
                const std::string line = words.substr(from, end - from);
                if (std::vector<Piece> things = whole ? std::vector<Piece>{} : LinePieces(line); !things.empty()) show(std::move(things));
                else write(line, kWhite);
                from = end + 1;
            }
        }
        if (points.spent) {
            constexpr int kHorse = 20;
            std::vector<Piece> pieces;
            if (told.size() == 1 && e.kind == Entry::kMove && e.hero >= 0) pieces.push_back({&pictures.Hero(e.hero, kFace, kIcon)});
            pieces.push_back({&pictures.Def("cradvntr.def", kMapHorse, kHorse, kHorse, true), std::to_string(std::max(points.left, 0)), kWhite});
            pieces.push_back({nullptr, "(-" + std::to_string(points.spent) + ")", red});
            show(std::move(pieces));
        }
        for (const int i : told) {
            if (At(i).Asks())
                write(FromUtf8(At(i).reason), kGold);
            else if (!IsEmptyRemark(At(i).reason))
                write(CoreGameText("replay.why") + " " + FromUtf8(At(i).reason), blue);
        }
        if (const int plan = PlanOf(player.Entries(), current); plan >= 0)
            write(CoreGameText("replay.word.plan"), kGold), write(FromUtf8(At(plan).text), blue);
        for (const Player::Comment& c : player.Comments())
            if (c.step == e.step || c.step == At(told.back()).step) write(CoreGameText("replay.comment.yours") + " " + FromUtf8(c.text), green);
    } else if (player.Ended()) {
        write(CoreGameText("replay.ended"), kWhite);
    }
    std::string all;
    for (const Line& l : lines) {
        all += l.text;
        for (const Piece& p : l.pieces) all += p.text;
    }
    if (all != boxText) boxText = all, textAt.top = 0;
    const int h = small->Height() + kLineRoom;
    textAt.all = int(lines.size()), textAt.seen = (box.h - 2 * kPadX) / h;
    if (!player.IndexReady()) {  // under the text that scrolls, always seen
        --textAt.seen;
        const int y = box.y + kPadX + textAt.seen * h;
        Text(to, small, CoreGameText("replay.indexing", {{"percent", std::to_string(player.IndexPercent())}}), {box.x + kPadX + 2, y, width, h}, grey, 0);
    }
    textAt.Keep();
    for (int i = 0; i < textAt.seen && textAt.top + i < int(lines.size()); ++i) {
        const Line& l = lines[size_t(textAt.top + i)];
        if (l.pieces.empty()) {
            Text(to, small, l.text, {box.x + kPadX + 2, box.y + kPadX + i * h, width, h}, l.color, 0);
        } else if (i + 1 < textAt.seen) {
            int x = box.x + kPadX + 2;
            for (const Piece& p : l.pieces) {
                const int from = x, y = box.y + kPadX + i * h;
                const int high = 2 * h;
                x = DrawPiece(to, p, x, y, high) + kBetween;
                if (p.picture && !p.tip.empty()) tips.push_back({{from, y, std::max(p.room, p.picture->w), high}, p.tip});
            }
        }
    }
    DrawBar(to, textAt);
}

// What both sides have lost since the battle's beginning.
void Panel::Parts::DrawLosses(Bitmap16& to) {
    if (!losses.w || !app.battle) return;
    to.FillColour(body.x + 6, losses.y - 2, body.w - 12, 1, Pack(kLine));
    const int ours = std::max(0, At(battle).side), h = losses.h / 2;
    for (int row = 0; row < kLossRows; ++row) {
        const size_t side = size_t(row ? 1 - ours : ours);
        std::map<int32_t, int> lost;
        for (const auto& s : app.battle->stacks[side])
            if (s.startCount > 0 && s.type >= 0) lost[s.type] += s.startCount - (s.isDead ? 0 : std::max(0, s.count));
        const Rect at{losses.x, losses.y + row * h, losses.w, h};
        constexpr int kCaption = 88, kOne = 58;
        Text(to, small, CoreGameText(row ? "replay.lossesTheirs" : "replay.lossesOurs"), {at.x + 5, at.y, kCaption, at.h},
             row ? red : blue, kLeft);
        int x = at.x + kCaption;
        bool any = false;
        for (const auto& [type, count] : lost) {
            if (count <= 0 || x + kOne > at.Right()) continue;
            any = true;
            pictures.Creature(type, kIcon, kIcon).DrawIn(to, x, at.y, kIcon, at.h);
            Text(to, small, std::to_string(count), {x + kIcon + 3, at.y, kOne - kIcon - 4, at.h}, kWhite, kLeft);
            x += kOne;
        }
        if (!any) Text(to, small, CoreGameText("replay.noLosses"), {x, at.y, kOne, at.h}, grey, kLeft);
    }
}

void Panel::Parts::DrawEdit(Bitmap16& to) const {
    if (!editing) return;
    Text(to, small, CoreGameText("replay.comment.hint"), {edit.x, box.y, edit.w, small->Height() + 2}, kGold, 0);
    to.FillColour(edit.x, edit.y, edit.w, edit.h, Pack(kRoundRow));
    FrameBox(to, edit.x, edit.y, edit.w, edit.h, Pack(kFrameLight), 1);
    const int h = small->Height() + kLineRoom;
    const std::vector<std::string> lines = small->FillLines((edited + "_").c_str(), edit.w - 2 * kPadX);
    const int room = (edit.h - kPadX) / h;
    const size_t from = lines.size() > size_t(room) ? lines.size() - size_t(room) : 0;
    for (size_t i = from; i < lines.size(); ++i)
        Text(to, small, lines[i], {edit.x + kPadX, edit.y + 2 + int(i - from) * h, edit.w - kPadX, h}, kWhite, 0);
}

void Panel::Parts::DrawTip(Bitmap16& to) {
    std::string text;
    Rect of;
    for (const auto& [at, words] : tips)
        if (at.Has(hoverX, hoverY)) text = words, of = at;
    for (const PanelButton& b : buttons)
        if (b.at.Has(hoverX, hoverY)) text = b.tip, of = b.at;
    if (text.empty() || held != Held::kNothing || plate.w) return;
    constexpr int kWidest = 300, kEdge = 6, kBelow = 22;
    const std::vector<std::string> lines = small->FillLines(text.c_str(), kWidest);
    int w = 0;
    for (const std::string& l : lines) w = std::max(w, small->StringWidth(l.c_str()));
    const int h = small->Height() + kLineRoom;
    const Size whole = app.platform.Shown();
    Rect r{hoverX + kEdge, hoverY + kBelow, w + 2 * kEdge, int(lines.size()) * h + 2 * kEdge};
    // Under the small panel, not over its buttons; a row's beside the list.
    if (head.Has(hoverX, hoverY)) r.y = head.Bottom() + 4;
    if (list.w && list.Has(hoverX, hoverY)) r.x = body.x - r.w - 4, r.y = of.y;
    r.x = std::max(0, std::min(r.x, whole.w - r.w));
    if (r.Bottom() > whole.h) r.y = hoverY - r.h - kEdge;
    to.FillColour(r.x, r.y, r.w, r.h, Pack(0x201810));
    FrameBox(to, r.x, r.y, r.w, r.h, Pack(kFrameLight), 1);
    for (size_t i = 0; i < lines.size(); ++i)
        Text(to, small, lines[i], {r.x + kEdge, r.y + kEdge + int(i) * h, r.w - kEdge, h}, kWhite, 0);
    tipAt = r;
}

void Panel::Parts::DrawDays(Bitmap16& to) {
    if (!days.w) return;
    Glass(to, days);
    Frame(to, days);
    constexpr int kSwords = 11, kHeading = 24, kInner = 8;
    Text(to, small, CoreGameText("replay.month", {{"month", monthShown + 1}}), {days.x, days.y + kInner - 2, days.w, kHeading}, kGold, kMiddle);
    for (const DayCell& c : dayCells) {
        const bool now = c.day == DayShown(), recorded = c.entry >= 0;
        if (now) to.FillColour(c.at.x + 1, c.at.y + 1, c.at.w - 2, c.at.h - 2, Pack(kNowRow));
        if (recorded && c.at.Has(hoverX, hoverY)) to.FillColour(c.at.x + 1, c.at.y + 1, c.at.w - 2, c.at.h - 2, Pack(kHoverRow));
        if (now) FrameBox(to, c.at.x + 1, c.at.y + 1, c.at.w - 2, c.at.h - 2, Pack(kFrameLight), 1);
        Text(to, small, std::to_string(c.day), {c.at.x, c.at.y, c.at.w - (c.fight ? kSwords : 0), c.at.h}, recorded ? kWhite : grey, kMiddle);
        if (c.fight) pictures.Of(Sign::kSwords, kSwords, kFight).DrawIn(to, c.at.Right() - kSwords - 3, c.at.y, kSwords, c.at.h);
    }
}

void Panel::Parts::DrawPlate(Bitmap16& to) {
    if (!plate.w) return;
    const int32_t own = app.state.game.players.empty() ? 0 : std::max(0, app.world.localPlayer);
    h3::ui::HdBox::DrawOn(to, app.ui, plate.x, plate.y, plate.w, plate.h, own, false);
    const Rect inner{plate.x + 28, plate.y + 28, plate.w - 56, 80};
    constexpr int kWords = 24, kBarHeight = 8;
    Text(to, medium, CoreGameText("replay.rewinding"), {inner.x, inner.y, inner.w, kWords}, kGold, kMiddle);
    const Player::Rest rest = player.JumpRest();
    if (rest.whole <= 0) return;
    constexpr int kMs = 1000;
    Text(to, medium, CoreGameText("replay.rewinding.left", {{"seconds", int(rest.left / kMs) + 1}}),
         {inner.x, inner.y + kWords, inner.w, kWords - 4}, kWhite, kMiddle);
    const Rect bar{inner.x, inner.y + 2 * kWords + 2, inner.w, kBarHeight};
    to.FillColour(bar.x, bar.y, bar.w, bar.h, Pack(kRoundRow));
    to.FillColour(bar.x, bar.y, int(bar.w * (1 - rest.left / rest.whole)), bar.h, Pack(kPassed));
    FrameBox(to, bar.x - 1, bar.y - 1, bar.w + 2, bar.h + 2, Pack(kFrameLight), 1);
}

void Panel::Parts::DrawQuestion(Bitmap16& to) {
    if (!ask.w) return;
    h3::ui::HdBox::DrawOn(to, app.ui, ask.x, ask.y, ask.w, ask.h, app.state.game.players.empty() ? 0 : std::max(0, app.world.localPlayer), false);
    constexpr int kInner = 24, kOverAnswers = 8;
    Text(to, medium, question, {ask.x + kInner, ask.y + kInner, ask.w - 2 * kInner, answers[0].y - ask.y - kInner - kOverAnswers}, kWhite, kMiddle);
    for (int i = 0; i < 2; ++i) {
        const Rect& r = answers[i];
        const bool hover = r.Has(hoverX, hoverY), down = answerDown == i;
        to.FillColour(r.x, r.y, r.w, r.h, Pack(down ? kFrameDark : hover ? kNowRow : kRoundRow));
        FrameBox(to, r.x, r.y, r.w, r.h, Pack(kFrameLight), 1);
        Text(to, medium, CoreGameText(i ? "replay.no" : "replay.yes"), {r.x + down, r.y + down, r.w, r.h}, hover ? kWhite : kGold, kMiddle);
    }
}

void Panel::Parts::DrawAll(Bitmap16& to) {
    tipAt = {};
    Arrange();
    Glass(to, head);
    Frame(to, head);
    if (battle >= 0) {
        std::string words = FromUtf8(At(battle).words);
        if (const int round = CurrentRound(); round >= 0) words += ", " + CoreGameText("replay.roundNow", {{"round", round + 1}});
        Text(to, small, Cut(small, words, date.w), date, kWhite, kLeft);
    } else {
        const bool any = std::any_of(dateParts.begin(), dateParts.end(), [&](const auto& p) { return p.first.Has(hoverX, hoverY); });
        for (const auto& [at, words] : dateParts) Text(to, small, words, at, any || choosing ? kGold : kWhite, kMiddle);
    }
    DrawTime(to);
    char text[16];
    std::snprintf(text, sizeof text, "x%g", Player::kSpeeds[player.Speed()]);
    Text(to, small, text, speed, kWhite, kMiddle);
    if (trial.w) {
        Glass(to, trial);
        Frame(to, trial);
        Text(to, small, CoreGameText(player.Altered() ? "replay.trial" : "replay.trial.deaf"), trial, kGold, kMiddle);
    }
    Glass(to, body);
    Frame(to, body);
    if (!Folded()) {
        DrawList(to);
        DrawBox(to);
        DrawEdit(to);
        DrawLosses(to);
    }
    DrawDays(to);
    DrawPlate(to);
    for (size_t i = 0; i < buttons.size(); ++i) DrawButton(to, buttons[i], int(i) == pressed);
    if (question.empty()) DrawTip(to);
    DrawQuestion(to);
}

// A picture for the choice of the rows' height: objects of every kind as a row would show them, the common sign beside.
void Panel::ObjectSheet(int height) {
    namespace o = h3::adv::object;
    Parts& p = *parts_;
    constexpr struct {
        int type, first, last;
    } kKinds[] = {{o::kDwelling, 0, 79},  {o::kDwellingMulti, 0, 1}, {o::kMine, 0, 7},         {o::kCreatureBank, 0, 6}, {o::kCrypt, 0, 0},
                  {o::kDragonUtopia, 0, 0}, {o::kDerelictShip, 0, 0}, {o::kShipwreck, 0, 0},    {o::kPyramid, 0, 0},      {o::kStables, 0, 0},
                  {o::kFountainOfYouth, 0, 0}, {o::kFountainOfFortune, 0, 0}, {o::kMagicSpring, 0, 0}, {o::kMagicWell, 0, 0}, {o::kObelisk, 0, 0},
                  {o::kObservatory, 0, 0}, {o::kGarrison, 0, 1}, {o::kWindmill, 0, 0}, {o::kWaterWheel, 0, 0}, {o::kTavern, 0, 0},
                  {o::kTradingPost, 0, 0}, {o::kUniversity, 0, 0}, {o::kLibrary, 0, 0}, {o::kArena, 0, 0}, {o::kHillFort, 0, 0},
                  {o::kSchoolOfMagic, 0, 0}, {o::kSchoolOfWar, 0, 0}, {o::kMarlettoTower, 0, 0}, {o::kStarAxis, 0, 0}, {o::kMercenaryCamp, 0, 0},
                  {o::kGardenOfRevelation, 0, 0}, {o::kLearningStone, 0, 0}, {o::kWitchHut, 0, 0}, {o::kSeerHut, 0, 0}, {o::kShrine1, 0, 0},
                  {o::kSubterraneanGate, 0, 0}, {o::kMonolithTwoWay, 0, 0}, {o::kMonolithEntrance, 0, 0}, {o::kKeymaster, 0, 0}, {o::kBorderGuard, 0, 0},
                  {o::kTreasureChest, 0, 0}, {o::kCampfire, 0, 0}, {o::kPandorasBox, 0, 0}, {o::kArtifact, 7, 9}, {o::kResource, 0, 6},
                  {o::kPrison, 0, 0}, {o::kSwanPond, 0, 0}, {o::kFaerieRing, 0, 0}, {o::kOasis, 0, 0}, {o::kTemple, 0, 0}, {o::kWarriorsTomb, 0, 0},
                  {o::kWagon, 0, 0}, {o::kCorpse, 0, 0}, {o::kLighthouse, 0, 0}, {o::kShipyard, 0, 0}, {o::kTreeOfKnowledge, 0, 0}, {o::kEvent, 0, 0}};
    h3::ui::Bitmap16& to = *app_.platform.Board();
    to.FillColour(0, 0, to.Width(), to.Height(), Pack(kGlass));
    constexpr int kEdge = 14, kColumn = 330, kWidth = 36;
    int x = kEdge, y = kEdge;
    const h3::map::ObjectLibrary& library = app_.data.early.library;
    const auto& texts = app_.data.early.db.texts;
    for (const auto& k : kKinds)
        for (int sub = k.first; sub <= k.last; ++sub) {
            const int level = k.type == o::kDwelling ? sub % 7 : 0;  // the first ones are the towns', by level
            if (k.type == o::kDwelling && (sub > 62 || (level != 0 && level != 3 && level != 6))) continue;
            const auto& all = library[size_t(k.type)];
            const auto it = std::find_if(all.begin(), all.end(), [&](const auto& t) { return t.subtype == sub; });
            if (it == all.end()) continue;
            const auto& names = texts.File(k.type == o::kDwelling ? h3::game::TextFileId::CrGen1 : k.type == o::kMine ? h3::game::TextFileId::MineNames : h3::game::TextFileId::AdvObjNames).lines;
            const size_t at = size_t(k.type == o::kDwelling || k.type == o::kMine ? sub : k.type);
            const std::string name = at < names.size() && names[at] ? names[at] : "?";
            p.pictures.Object(it->defName, kWidth, height - 1).DrawIn(to, x, y, kWidth, height);
            p.pictures.Def("cradvntr.def", kMapHand, 22, 22, true).DrawIn(to, x + kWidth + 8, y, 24, height);
            p.Text(to, p.small, name, {x + kWidth + 40, y, kColumn - kWidth - 50, height}, kWhite, kLeft);
            y += height;
            if (y + height > to.Height() - kEdge) y = kEdge, x += kColumn;
        }
}

}  // namespace app::replay
