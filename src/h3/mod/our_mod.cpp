#include "h3/mod/our_mod.h"

namespace h3::mod {

namespace {

using O = Options::Ours;

constexpr const char* kTown = "town";

struct Feature {
    const char* key;       // in h3_mod.ini, in saved games and in recordings: never renamed
    bool O::*field;
    const char* section;   // one of OurModTexts().sections
    bool onByDefault;
    bool everyones;        // BuiltinRow::everyones
    const char *labelEn, *hintEn, *labelRu, *hintRu;
};

constexpr Feature kFeatures[] = {
    {"exchangeHeroes", &O::exchangeHeroes, kTown, true, false,
     "Heroes' exchange in towns",
     "The key E in a town with a hero in the garrison and another at the gates opens the window of their meeting, and "
     "so does the button with two arrows between their portraits. They exchange troops, artifacts and war machines there.",
     "Обмен между героями в городе",
     "Если в городе один герой стоит в гарнизоне, а другой у ворот, клавиша E и кнопка с двумя стрелками "
     "между их портретами открывают окно встречи. В нём герои обмениваются войсками, артефактами и боевыми машинами."},
};

}  // namespace

const GroupTexts& OurModTexts() {
    static const GroupTexts texts = {
        kOursGroupId,
        "Extended Logic",
        "Features of this version of the game that are in neither HD Mod nor SoD_SP. It works with them and without them. "
        "Off: none of these features.",
        "Extended Logic",
        "Возможности этой версии игры, которых нет ни в HD Mod, ни в SoD_SP. Работает и вместе с ними, и без них. "
        "Выключено - этих возможностей нет.",
        "Standard",
        "Обычный",
        {{kTown, {"Town", "Город"}}},
    };
    return texts;
}

std::vector<BuiltinRow> OurModRows() {
    std::vector<BuiltinRow> rows;
    for (const Feature& f : kFeatures) {
        BuiltinRow r;
        r.group = kOursGroupId;
        r.key = f.key;
        r.ours = f.field;
        r.shipped = f.onByDefault;
        r.midGame = true;
        r.everyones = f.everyones;
        r.section = f.section;
        r.labelEn = f.labelEn, r.hintEn = f.hintEn, r.labelRu = f.labelRu, r.hintRu = f.hintRu;
        rows.push_back(r);
    }
    return rows;
}

}  // namespace h3::mod
