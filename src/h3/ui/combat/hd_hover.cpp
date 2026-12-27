// Block B1 part 1b: HD.TE's hover parts of the combat screen (h3/ui/combat/hd_hover.h). Handlers of HD_SOD.dll:
// updateMouseGrid 0x010b4570, checkSetMouseDirection 0x010b4a40, main 0x010b3e70 with its helper 0x010b3cb0,
// drawBackground's updateGrid call 0x010b3a00 (asm read with HdPlusProbe.java on a scratch copy of
// Reference/HD_Stand/ui_research/ghidra; the decompiler drops the getArmy calls' cells).
#include "h3/ui/combat/hd_hover.h"

#include "h3/combat/human.h"
#include "h3/core/refusal.h"
#include "h3/ui/combat/combat_screen.h"

namespace h3::ui {

namespace {

using combat::Battle;
using combat::kHexColumns;
using combat::kHexCount;
using combat::StackRef;

constexpr int32_t kLastColumn = kHexColumns - 1;  // column 16 (invisible, as column 0)
constexpr uint8_t kCellObstacle = 2;               // squares[i] +0x10 & 2: a wall or an obstacle on the cell
// The getArmy range main's helper and tactics arms take a cell from (`cmp eax, 1; jl` / `cmp eax, 0xb9; jg`).
constexpr int32_t kFirstPickHex = 1, kLastPickHex = 0xb9;
constexpr int32_t kCellWidth = 45, kCellHeight = 52;  // the shadow's rectangle (`push 0x34; push 0x2d`)
// The war machines and the arrow tower the tactics pick skips (army +0x34).
constexpr int32_t kCatapult = 0x91, kBallista = 0x92, kFirstAidTent = 0x93, kAmmoCart = 0x94, kArrowTower = 0x96;

bool CurrentInRecords(const Battle& b) {
    return b.currentMonSide >= 0 && b.currentMonSide < combat::kSides && b.currentMonIndex >= 0 &&
           b.currentMonIndex < combat::kStacksPerSide;
}

StackRef Current(const Battle& b) { return StackRef{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)}; }

// hexcell::getArmy of the cell is a stack and not the acting one (HD compares the army pointers: a cell's stack past
// the records is another stack).
bool OtherStack(const Battle& b, int32_t hex) {
    const StackRef r = combat::CellStack(b, hex);
    return !r.Null() && r != Current(b);
}

void RefuseHd(CombatScreen& s, int line) {
    ::h3::refusal::Note("ui/combat/hd_hover.cpp", line);
    if (!s.refused++) s.refusedAt = line, s.refusedFile = "hd_hover.cpp";
}

}  // namespace

std::optional<HdMouseGridCall> HdMouseGridHexes(combat::HdCombatHover& h, const Battle& b, int32_t hex,
                                                bool allowDuringAction, bool processingAction, bool shadeMoves) {
    HdMouseGridCall c;
    if (processingAction && !allowDuringAction) return c;
    if (!CurrentInRecords(b)) return H3_REFUSED;
    const bool wide = (b.At(Current(b)).info.flags & combat::kDoubleWide) != 0;
    const auto& shade = b.gridShade;
    bool plain = true;
    if (hex < 0 || hex >= kHexCount || hex % kHexColumns == 0 || hex % kHexColumns == kLastColumn) {
        hex = -1;
    } else {
        const bool other = OtherStack(b, hex);
        plain = !other;
        if (!wide) {
            if ((b.field.obstacleBits[size_t(hex)] & kCellObstacle) || other || !shade[size_t(hex)])
                hex = -1;
            else
                c.hexes.push_back(hex);
        } else if (other || !shade[size_t(hex)]) {
            hex = -1;
        } else {
            // The tail first on the side the stack faces from (the attacker's left, the defender's right), then the
            // other; each must hold no other stack, stay off the edge columns and be shaded. Pushed: the pair's
            // first cell, then its second.
            int32_t first = -1, second = -1;
            const int32_t back = b.currentMonSide == 0 ? -1 : 1;
            const int32_t t = hex + back, u = hex - back;
            auto fits = [&](int32_t cell) {
                const int32_t col = cell % kHexColumns;
                return !OtherStack(b, cell) && col >= 1 && col <= kLastColumn - 1 && shade[size_t(cell)];
            };
            if (fits(t)) {
                first = t, second = hex;
            } else if (fits(u)) {
                first = hex, second = u;
            } else {
                hex = -1;
            }
            if (hex != -1) {
                c.hexes.push_back(first);
                c.hexes.push_back(second);
            }
        }
    }
    if (plain) {
        c.call = true;
        c.hex = hex;
        return c;
    }
    // Over another stack: the shadow is cleared (forced) unless an attack shadow stands; the attack statics reset.
    if (shadeMoves && !(h.lastCursor >= kHdFirstAttackCursor && h.lastCursor <= kHdLastAttackCursor) &&
        h.lastHex == -1) {
        c.call = true;
        c.hex = hex;
        c.force = true;
    }
    h.lastCursor = h.lastHex = -1;
    return c;
}

std::optional<HdMouseGridCall> HdAttackHexes(combat::HdCombatHover& h, const Battle& b, int32_t hex) {
    if (!CurrentInRecords(b)) return H3_REFUSED;
    const bool wide = (b.At(Current(b)).info.flags & combat::kDoubleWide) != 0;
    const int32_t cursor = b.lastAttackCursor;
    // `idiv 0x11; and 0x80000001` with the sign fix: the row's parity (-1 for a negative odd row).
    const int32_t p = (hex / kHexColumns) % 2;
    HdMouseGridCall c;
    auto& v = c.hexes;
    switch (cursor) {
    case 7:
        if (wide) v.push_back(hex + 16 - p);
        v.push_back(hex + 17 - p);
        break;
    case 8:
        if (wide) v.push_back(hex - 2);
        v.push_back(hex - 1);
        break;
    case 9:
        if (wide) v.push_back(hex - 18 - p);
        v.push_back(hex - 17 - p);
        break;
    case 10:
        v.push_back(hex - 16 - p);
        if (wide) v.push_back(hex - 15 - p);
        break;
    case 11:
        v.push_back(hex + 1);
        if (wide) v.push_back(hex + 2);
        break;
    case 12:
        v.push_back(hex + 18 - p);
        if (wide) v.push_back(hex + 19 - p);
        break;
    case 13:
        v.push_back(hex + 17 - p);
        v.push_back(hex + 18 - p);
        break;
    case 14:
        v.push_back(hex - 17 - p);
        v.push_back(hex - 16 - p);
        break;
    default:
        v.push_back(hex);
        break;
    }
    if (h.lastCursor != cursor || h.lastHex != hex) {
        c.call = true;
        c.hex = hex;
        c.force = true;
        h.lastCursor = cursor;
        h.lastHex = hex;
    }
    return c;
}

std::optional<bool> HdSetReach(combat::HdCombatHover& h, const Battle& b, int32_t x, int32_t y, bool shadeMoves,
                               bool haveWindow, const std::function<std::optional<bool>()>& isComputerAction) {
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (b.field.hidden)
    if (!shadeMoves || b.field.hidden || !haveWindow) return false;
    // combatManager::getGridIndex(x - window x, y - window y): our combat window stands at (0, 0).
    const int32_t hex = combat::GridIndex(x, y);
    StackRef a;
    if (hex >= kFirstPickHex && hex <= kLastPickHex) a = combat::CellStack(b, hex);
    if (!a.Null()) {
        if (a.Bad()) return H3_REFUSED;  // the army's fields read past the records
        const combat::BattleStack& st = b.At(a);
        if (st.sideIndex == b.currentMonIndex && st.side == b.currentMonSide && !b.tacticsPhase) a = StackRef{};
        // combatManager::isComputerAction(army) GOG 0x474bf0 of the acting stack.
        if (!CurrentInRecords(b)) return H3_REFUSED;
        const std::optional<bool> computer =
            isComputerAction ? isComputerAction() : combat::IsComputerAction(b, Current(b));
        if (!computer) return H3_REFUSED;
        if (*computer) a = StackRef{};
    }
    if (a == h.reach) return false;
    h.reach = a;
    return true;
}

bool HdTacticsPickActive(const Battle& b, int32_t quickCombat) {
    const int32_t side = b.currentActiveSide;
    return quickCombat == 0 && b.tacticsPhase && side >= 0 && side < combat::kSides &&
           b.localHuman[size_t(side)] != 0;
}

std::optional<StackRef> HdTacticsPickStack(const Battle& b, int32_t x, int32_t y) {
    const int32_t hex = combat::GridIndex(x, y);
    if (hex < kFirstPickHex || hex > kLastPickHex) return StackRef{};
    const StackRef r = combat::CellStack(b, hex);
    if (r.Null()) return r;
    if (r.Bad()) return H3_REFUSED;
    const combat::BattleStack& st = b.At(r);
    const int32_t t = st.type;
    if (st.sideIndex == b.currentMonIndex || t == kAmmoCart || t == kCatapult || t == kFirstAidTent ||
        t == kBallista || t == kArrowTower || st.side != b.currentActiveSide)
        return StackRef{};
    return r;
}

HdHoverResult HdHoverMainArms(combat::HdCombatHover& h, const Battle& b, int32_t quickCombat, Message& msg,
                              const HdHoverMainHost& host) {
    HdHoverResult r;
    auto refuse = [&r](const char* what) {
        r.step = HdHoverStep::Refused;
        r.what = what;
        return r;
    };
    // A mouse move at the pointer's place sent to the original main ({4, 0, -1, 0, x, y, 0, 0}): the hover redone.
    auto moveHere = [&host](int32_t x, int32_t y) {
        Message m;
        m.id = kMsgMouseMove;
        m.codeY = -1;
        m.mouseX = x;
        m.mouseY = y;
        if (host.original) host.original(m);
    };
    auto setReach = [&host](int32_t x, int32_t y) {
        return host.setReach ? host.setReach(x, y) : std::optional<bool>(false);
    };
    const bool reachKey = msg.codeX == kHdKeyCtrl || msg.codeX == kHdKeyShift;
    if (msg.id == kMsgKeyDown && reachKey && !h.keyDown) {
        h.ctrl = msg.codeX == kHdKeyCtrl;
        int32_t x = 0, y = 0;
        if (host.mouseCoords) host.mouseCoords(x, y);
        if (!setReach(x, y)) return refuse("HD's reach display");
        if (host.resetMouseGridIndex) host.resetMouseGridIndex();
        moveHere(x, y);
        h.keyDown = true;
    }
    if (msg.id == kMsgKeyUp && reachKey && h.keyDown) {
        int32_t x = 0, y = 0;
        if (host.mouseCoords) host.mouseCoords(x, y);
        if (!setReach(-1, -1)) return refuse("HD's reach display");
        if (host.resetMouseGridIndex) host.resetMouseGridIndex();
        moveHere(x, y);
        h.keyDown = false;
    }
    if (msg.id == kMsgWidget && msg.codeX == kHdClickEvent && HdTacticsPickActive(b, quickCombat)) {
        const std::optional<StackRef> pick = HdTacticsPickStack(b, msg.mouseX, msg.mouseY);
        if (!pick) return refuse("HD's tactics pick");
        if (!pick->Null()) {
            // The placement's Wait (0x8fc) until the stack's index is the acting one, drawn off screen (HD_SOD
            // 0x010ca1e0: the window manager's screen swapped with a copy around the loop; the final picture is the
            // same), then the whole screen updated.
            const combat::BattleStack& st = b.At(*pick);
            int guard = 0;
            while (st.sideIndex != b.currentMonIndex) {
                if (host.stopped && host.stopped()) return refuse("HD's tactics pick: the battle stopped");
                if (++guard > 2 * combat::kStacksPerSide) return refuse("HD's tactics pick: the Wait never reached it");
                Message w;
                w.id = kMsgWidget;
                w.codeX = kHdWaitEvent;
                w.codeY = kHdWaitButton;
                if (host.original) host.original(w);
            }
            if (host.updateScreen) host.updateScreen();
            r.step = HdHoverStep::Return;
            r.ret = 1;
            return r;
        }
    }
    if (msg.id == kMsgMouseMove) {
        if (h.keyDown && !setReach(msg.mouseX, msg.mouseY)) return refuse("HD's reach display");
        if (HdTacticsPickActive(b, quickCombat)) {
            const std::optional<StackRef> pick = HdTacticsPickStack(b, msg.mouseX, msg.mouseY);
            if (!pick) return refuse("HD's tactics pick");
            if (!pick->Null()) {
                if (host.original) host.original(msg);
                if (host.setPointer) host.setPointer(0, 0);  // the arrow of the adventure set
                r.step = HdHoverStep::Return;
                r.ret = 0;
                return r;
            }
        }
    }
    return r;
}

bool HdDrawReach(CombatScreen& s, Battle& b, const std::function<std::optional<bool>(StackRef)>& setupGrid) {
    combat::HdCombatHover& h = combat::HdCombatHoverState();
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (b.field.hidden; the handler then returns 1 for
    // updateGrid's result, which drawBackground drops)
    if (!s.prefs.shadeLevel || b.field.hidden) return true;
    if (!s.window || h.reach.Null() || !h.reachAllowed) return true;
    if (h.reach.Bad() || !s.postGrid) {
        RefuseHd(s, __LINE__);
        return false;
    }
    // The state HD saves: the tactics flag, the stack (0x548 bytes), the cells (187 x 0x70) and the grid's shade.
    const uint8_t tactics = b.tacticsPhase;
    b.tacticsPhase = 0;
    const combat::BattleStack stack = b.At(h.reach);
    const auto squareX = b.squareX;
    const auto squareY = b.squareY;
    const auto dead = b.dead;
    const auto availableLeft = b.availableLeft, availableRight = b.availableRight;
    const auto obstacleIndex = b.obstacleIndex;
    const auto squareRect = b.squareRect;
    const auto mouseShaded = b.mouseShaded;
    const auto backgroundOffset = b.backgroundOffset;
    const auto obstacleBits = b.field.obstacleBits;
    const auto cellSide = b.field.cellSide, cellIndex = b.field.cellIndex, cellSecondHex = b.field.cellSecondHex;
    const auto shade = b.gridShade;
    if (h.ctrl) b.field.cellSide.fill(-1);  // every cell's army side 0xff: the reach as if no stack stood anywhere
    bool ok = true;
    // combatManager::setupGridForArmy GOG 0x4937d0 of the stack
    const std::optional<bool> set = setupGrid ? setupGrid(h.reach) : std::optional<bool>(true);
    if (!set) {
        RefuseHd(s, __LINE__);
        ok = false;
    } else {
        // ResourceManager's H3LoadedPcx::Load ENG 0x55aa10 ("CCNSShd.pcx": HD serves it from
        // _HD3_Data\Common\CCNSShd.bmp; ours reads it from our resources until HD's files are read, block D1).
        if (!s.hdReachShadow && s.ui) s.hdReachShadow = s.ui->GetBitmap816("CCNSShd.pcx");
        if (s.hdReachShadow)
            for (int32_t i = 0; i < kHexCount; ++i)
                if (b.gridShade[size_t(i)])
                    // Bitmap16Bit's masked Darken ENG 0x44e370 (GOG 0x44e6a0) on the saved battlefield
                    s.postGrid->Darken(b.squareRect[size_t(i)][0], b.squareRect[size_t(i)][1], kCellWidth,
                                       kCellHeight, s.hdReachShadow->pcx, 0, 0);
    }
    b.tacticsPhase = tactics;
    b.At(h.reach) = stack;
    b.squareX = squareX;
    b.squareY = squareY;
    b.dead = dead;
    b.availableLeft = availableLeft;
    b.availableRight = availableRight;
    b.obstacleIndex = obstacleIndex;
    b.squareRect = squareRect;
    b.mouseShaded = mouseShaded;
    b.backgroundOffset = backgroundOffset;
    b.field.obstacleBits = obstacleBits;
    b.field.cellSide = cellSide;
    b.field.cellIndex = cellIndex;
    b.field.cellSecondHex = cellSecondHex;
    b.gridShade = shade;
    return ok;
}

}  // namespace h3::ui
