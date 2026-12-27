#pragma once
// The numbers SUPER_RUS.DLL (HD.Pack.SuperRus, the module of the Russian MegaPack) writes into the English exe, as the
// places of our MenuLayout::MegaPack / mod::Options::superRus: each address (ENG) with the number it holds. The HD
// stand checks every one against HD's image (hd_diff_superrus.cpp); the GOG tests write them into the GOG image and
// compare the windows' pixels (SuperRusScope).
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/mod/options.h"
#include "h3/ui/combat/combat_window.h"
#include "h3/ui/menu/main_menu.h"
#include "h3/ui/menu/progress_bar.h"
#include "h3/ui/screens/hero_screen.h"

namespace superrus {

struct Row {
    uint32_t address;  // ENG
    int size;          // 1 (a push imm8), 2 (a table's int16), 4
    int original, pack;
};

// TSingleSelectionWindow: `push 0; jmp 0x57a29b` over the random choice of the background.
constexpr uint32_t kLobbyBackground = 0x57a283, kLobbyBackgroundCode = 0x14eb006a, kLobbyBackgroundLands = 0x57a29b;
// The HiHooks: TCampaignSetWindow's constructor, _Fiopen's call in CampaignHeaderStruct::load.
constexpr uint32_t kOldMain = 0x4eea70, kOldMainEnd = 0x4f0000;
constexpr uint32_t kCampaignSetCtor = 0x456ba0, kCampaignOpenCall = 0x4884a5;

inline void AddRects(std::vector<Row>& rows, uint32_t table, const h3::ui::menu::MenuRect* original, const h3::ui::menu::MenuRect* pack,
                     int count) {
    for (int i = 0; i < count; ++i) {
        const int a[4] = {original[i].x, original[i].y, original[i].w, original[i].h};
        const int b[4] = {pack[i].x, pack[i].y, pack[i].w, pack[i].h};
        for (int k = 0; k < 4; ++k) rows.push_back({table + uint32_t(8 * i + 2 * k), 2, a[k], b[k]});
    }
}

// The menus' tables and the new / load picture (`layout`: MegaPack, or Russian for the same rows of Pack.ini).
inline std::vector<Row> MenuRows(h3::ui::menu::MenuLayout layout) {
    using namespace h3::ui::menu;
    const MenuPlaces &o = PlacesOf(MenuLayout::Reference), &p = PlacesOf(layout);
    std::vector<Row> rows;
    const MenuRect setOriginal[3] = {o.setRoe, o.setCustom, o.setExit}, setPack[3] = {p.setRoe, p.setCustom, p.setExit};
    AddRects(rows, 0x63bbf0, setOriginal, setPack, 3);
    AddRects(rows, 0x63e6b0, o.gameType, p.gameType, 5);
    AddRects(rows, 0x63ff38, o.mainMenu, p.mainMenu, 5);
    rows.push_back({0x4d57e4, 1, o.newLoad.h, p.newLoad.h});
    rows.push_back({0x4d57e6, 4, o.newLoad.w, p.newLoad.w});
    rows.push_back({0x4d57eb, 4, o.newLoad.y, p.newLoad.y});
    rows.push_back({0x4d57f0, 1, o.newLoad.x, p.newLoad.x});
    return rows;
}

// Every number of the module.
inline std::vector<Row> Rows() {
    std::vector<Row> rows = MenuRows(h3::ui::menu::MenuLayout::MegaPack);
    const auto add = [&rows](std::initializer_list<uint32_t> at, int size, int original, int pack) {
        for (uint32_t a : at) rows.push_back({a, size, original, pack});
    };
    const h3::ui::PanelPlaces &po = h3::ui::kPanelPlaces[0], &pp = h3::ui::kPanelPlaces[1];
    // TCombatHeroSubWindow 0x46bec0, TCombatCreatureSubWindow 0x46ca00: push width; push height; push y; push x.
    add({0x46c079, 0x46c0ca, 0x46c13f, 0x46c190, 0x46c205, 0x46c256, 0x46c2cb, 0x46c31c, 0x46c391, 0x46c45b, 0x46cbe0, 0x46cc34,
         0x46ccac, 0x46cd00, 0x46cd78, 0x46cdcc, 0x46ce44, 0x46ce98, 0x46cf10, 0x46cfe2},
        1, po.textW, pp.textW);
    add({0x46c07d, 0x46c0ce, 0x46c143, 0x46c194, 0x46c209, 0x46c25a, 0x46c2cf, 0x46c320, 0x46c398, 0x46c462, 0x46cbe4, 0x46cc38,
         0x46ccb0, 0x46cd04, 0x46cd7c, 0x46cdd0, 0x46ce48, 0x46ce9c, 0x46cf17, 0x46cfe9},
        1, po.textX, pp.textX);
    add({0x46c3ea, 0x46c4b4, 0x46cf6e, 0x46d040}, 1, po.iconX, pp.iconX);
    add({0x46c502}, 1, po.manaH, pp.manaH);
    add({0x46c506}, 4, po.manaY, pp.manaY);
    const auto& so = h3::ui::screens::hero_screen_ids::kSpecialtyLines[0];
    const auto& sp = h3::ui::screens::hero_screen_ids::kSpecialtyLines[1];
    add({0x4ded18}, 4, so.captionY, sp.captionY);
    add({0x4e11f2}, 1, so.h, sp.h);
    add({0x4e11f4}, 1, so.w, sp.w);
    add({0x4e11f6}, 4, so.y, sp.y);
    const h3::ui::ProgressStripPlace &bo = h3::ui::kProgressStripPlaces[0], &bp = h3::ui::kProgressStripPlaces[1];
    add({0x4ed8d8, 0x4ed964, 0x4ed9cc, 0x4eda67, 0x4ef918, 0x4efbfb, 0x4efd59, 0x4efdd2, 0x4efe06, 0x4efe5a}, 4, bo.x, bp.x);
    add({0x4ed903, 0x4ed98f, 0x4ed9c7, 0x4eda93, 0x4ef913, 0x4efbf6, 0x4efd54, 0x4efdcd, 0x4efe26, 0x4efe55}, 4, bo.y, bp.y);
    return rows;
}

inline int ReadAt(const uint8_t* p, int size) {
    if (size == 1) return *reinterpret_cast<const int8_t*>(p);
    int16_t s;
    int32_t v;
    std::memcpy(&s, p, 2);
    if (size == 2) return s;
    std::memcpy(&v, p, 4);
    return v;
}

// While in scope: ours with the module's places, the GOG image (whichever stand is armed inside) with its numbers.
// 0x456ba0's handler is the campaign set test's (SetCampaignPlates below).
class SuperRusScope {
public:
    SuperRusScope() : saved_(h3::mod::Current().superRus) {
        h3::mod::Current().superRus = true;
        const auto put = [this](uint32_t eng, int size, uint32_t original, uint32_t value) {
            const uint32_t at = ref::GogOf(eng);
            const uint32_t mask = size == 4 ? 0xffffffffu : (1u << (8 * size)) - 1;
            ok_ = ok_ && ((uint32_t(ReadAt(reinterpret_cast<const uint8_t*>(uintptr_t(at)), size)) ^ original) & mask) == 0;
            std::vector<uint8_t> bytes(static_cast<size_t>(size));
            std::memcpy(bytes.data(), &value, size_t(size));
            patches_.push_back(std::make_unique<uistand::BytePatch>(at, std::move(bytes)));
        };
        // oldmain's inlined copies of the bar have no address in the GOG map, and no GOG test runs oldmain.
        for (const Row& r : Rows())
            if (r.address < kOldMain || r.address >= kOldMainEnd) put(r.address, r.size, uint32_t(r.original), uint32_t(r.pack));
        const uint32_t lobby = ref::GogOf(kLobbyBackground);
        put(kLobbyBackground, 4, uint32_t(ReadAt(reinterpret_cast<const uint8_t*>(uintptr_t(lobby)), 4)), kLobbyBackgroundCode);
        ok_ = ok_ && ref::GogOf(kLobbyBackgroundLands) - lobby == kLobbyBackgroundLands - kLobbyBackground;
    }
    ~SuperRusScope() {
        while (!patches_.empty()) patches_.pop_back();
        h3::mod::Current().superRus = saved_;
    }
    SuperRusScope(const SuperRusScope&) = delete;
    SuperRusScope& operator=(const SuperRusScope&) = delete;
    // The GOG image held the original's numbers at every address.
    bool Ok() const { return ok_; }

private:
    bool saved_, ok_ = true;
    std::vector<std::unique_ptr<uistand::BytePatch>> patches_;
};

// What the handlers of 0x456ba0 do after TCampaignSetWindow's constructor (SUPER_RUS.DLL 0x100012df, HD's own for a
// compatibility folder's Pack.ini 0x10071f90): the places of the widgets 100 and 101 (heroWindow::GetWidget 0x5ff5b0).
inline void SetCampaignPlates(void* window, const h3::ui::menu::MenuPlaces& p) {
    for (int id : {100, 101}) {
        auto* widget = ref::CallThis<uint8_t*>(ref::CurrentBuild() == ref::Build::Gog ? ref::GogOf(0x5ff5b0) : 0x5ff5b0u, window, id);
        if (!widget) continue;
        const h3::ui::menu::MenuRect& r = id == 100 ? p.setSod : p.setAb;
        const int16_t place[4] = {int16_t(r.x), int16_t(r.y), int16_t(r.w), int16_t(r.h)};
        std::memcpy(widget + 0x18, place, sizeof place);
    }
}

// HD.SoD's own part for the Russian game: MenuRows of the compatibility folder's Pack.ini written into the exe, which the
// stand copies of the whole pictures have not applied. Both sides' menus then stand at the Russian places.
class PackIniScope {
public:
    PackIniScope() {
        for (const Row& r : MenuRows(h3::ui::menu::MenuLayout::Russian)) {
            std::vector<uint8_t> bytes(static_cast<size_t>(r.size));
            std::memcpy(bytes.data(), &r.pack, bytes.size());
            patches_.push_back(std::make_unique<uistand::BytePatch>(r.address, std::move(bytes)));
        }
    }
    ~PackIniScope() {
        while (!patches_.empty()) patches_.pop_back();
    }
    PackIniScope(const PackIniScope&) = delete;
    PackIniScope& operator=(const PackIniScope&) = delete;

private:
    std::vector<std::unique_ptr<uistand::BytePatch>> patches_;
};

}  // namespace superrus
