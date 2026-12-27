#include "h3/mod/sodsp_dialog.h"

#include <algorithm>

#include "h3/mod/builtin_options.h"
#include "h3/mod/mod_store.h"
#include "h3/res/text_color.h"

namespace h3::mod {

namespace {
using S = Options::SodSp;
constexpr std::string S::*kColourFields[SodSpDialog::kColours] = {
    &S::colorAdventureCoord, &S::colorHitPoints, &S::colorKillAll, &S::colorKillSome, &S::colorMoveSequence, &S::colorBattleCoord};
}  // namespace

SodSpDialog::SodSpDialog(ModStore& store) : store_(store), mod_(store.Find(kSodSpGroupId)) {
    options_.fill(-1), colours_.fill(-1);
    if (mod_ < 0) return;
    for (int o = 0; o < int(store.Mod(mod_).pkg.decl.options.size()); ++o) {
        const BuiltinRow* row = BuiltinRowOf(store, mod_, o);
        if (!row) continue;
        const int index = BuiltinSodSpIndex(*row);
        if (index >= 0 && !row->inDevelopment) options_[size_t(index)] = o;
        for (int c = 0; c < kColours; ++c)
            if (row->color && row->color == kColourFields[c]) colours_[size_t(c)] = o;
    }
}

SodSpDialog::State SodSpDialog::StateOf(int option) const {
    if (options_[size_t(option)] < 0) return State::kMissing;
    return SodSpSessionState().locks[size_t(option)] == SodSpSession::kNotLocked ? State::kFree : State::kLocked;
}

bool SodSpDialog::Value(int option) const {
    bool S::*field = SodSpOptionField(option);
    return field && Current().sodsp.*field;
}

bool SodSpDialog::Change(int o, const OptValue& v) {
    if (replaceOwn && store_.ReplacesOwn(mod_, o, v)) {
        if (!replaceOwn()) return false;
        store_.DropOwn(mod_);
    }
    if (!store_.Set(mod_, o, v, ChangeReason::kUser)) return false;
    // The value a map's lock left in force may differ from the store's: then the store sees no change.
    ChangeBuiltinOption(store_, mod_, o);
    return true;
}

bool SodSpDialog::Flip(int option) {
    if (StateOf(option) != State::kFree) return false;
    const int o = options_[size_t(option)];
    OptValue v;
    v.i = Value(option) ? 0 : 1;
    return Change(o, v);
}

const std::string& SodSpDialog::Colour(int i) const { return Current().sodsp.*kColourFields[i]; }

bool SodSpDialog::SetColour(int i, const std::string& name) {
    const int o = colours_[size_t(i)];
    if (o < 0) return false;
    OptValue v;
    v.text = name;
    return Change(o, v);
}

const std::vector<std::string>& SodSpColourNames() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> n;
        for (int i = 0; i < res::kNamedTextColourCount; ++i) n.push_back(res::kNamedTextColours[i].name);
        std::sort(n.begin(), n.end(),
                  [](const std::string& a, const std::string& b) { return res::CompareColourNames(a.c_str(), b.c_str()) < 0; });
        return n;
    }();
    return names;
}

int SodSpColourPlace(const std::vector<std::string>& names, const std::string& name) {
    for (size_t i = 0; i < names.size(); ++i)
        if (res::CompareColourNames(name.c_str(), names[i].c_str()) == 0) return int(i);
    return 0;
}

}  // namespace h3::mod
