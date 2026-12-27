#pragma once
// The HD stand's option sets with everything as the mods ship it, one short name each (H3_HD_OPTIONS=set=<name>[,...]):
//   set=hd        HD Mod alone (the group HD Mod of the Mods window with its shipped preset, SoD_SP off)
//   set=hdsodsp   HD Mod and SoD_SP, both with their shipped presets
//   set=sodsp     SoD_SP alone
// The values come from the options registry (h3/mod/builtin_options.h), so a set follows the shipped presets. A set is
// expanded into the items of an ordinary option run; items after it win: "set=hdsodsp,HeroFusion=0".
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "difftest/hd_options.h"
#include "h3/mod/builtin_options.h"

namespace hdopt {

constexpr const char* kSetItem = "set";
constexpr const char* kSodSpItem = "sodsp";              // sodsp=0: the run without SoD_SP
constexpr const char* kHdPlusBehind = "HdPlusBehind";    // HD+'s handlers behind SoD_SP's options only (HdPlus: all)

using OptionItems = std::vector<std::pair<std::string, std::string>>;

inline void SetItem(OptionItems& items, const std::string& name, const std::string& value) {
    for (auto& [n, v] : items)
        if (n == name) {
            v = value;
            return;
        }
    items.push_back({name, value});
}

// The items of a set; false: no such set. `left`: the shipped options the run does not switch on in ours, because no
// injection of the image stands for them in an option run (their own Hd* tests call the handlers).
inline bool AddSet(const std::string& set, OptionItems& items, std::vector<std::string>& left) {
    const bool hd = set == "hd" || set == "hdsodsp", sodsp = set == "sodsp" || set == "hdsodsp";
    if (!hd && !sodsp) return false;
    const std::vector<h3::mod::BuiltinRow>& rows = h3::mod::BuiltinRows();
    if (!sodsp) SetItem(items, kSodSpItem, "0");
    SetItem(items, hd ? kHdPlus : kHdPlusBehind, "1");
    if (sodsp)
        for (const h3::mod::BuiltinRow& r : rows) {
            if (!r.sodsp) continue;
            bool found = false;
            for (const SodSpOptionInfo& o : PortedSodSpOptions())
                if (o.field == r.sodsp) SetItem(items, o.name, r.shipped ? "1" : "0"), found = true;
            if (!found && r.shipped) left.push_back(r.key);
        }
    if (hd) {
        for (const h3::mod::BuiltinRow& r : rows) {
            if (!r.hd) continue;
            bool found = false;
            for (const HdOptionInfo& o : PortedHdOptions()) {
                if (o.field != r.hd) continue;
                const bool link = r.hd == &h3::mod::Options::Hd::sodReplay;  // no injection of its own: a link
                if (o.injections.empty() && !link) continue;
                SetItem(items, o.name, r.shipped ? "1" : "0");
                found = true;
            }
            if (!found && r.shipped) left.push_back(r.key);
        }
        for (const char* always : {"HD+.Windows", "HD.SoD.Radar"}) SetItem(items, always, "1");  // the group's switch
        SetItem(items, "modfiles", "1");  // HD's pictures for the screens' stands (CommonFiles is on)
    }
    return true;
}

// The run's items with every set expanded, joined again; "" with an unknown set.
inline std::string ExpandSets(const std::string& spec) {
    OptionItems items;
    std::vector<std::string> left;
    for (size_t at = 0; at < spec.size();) {
        const size_t end = std::min(spec.find(',', at), spec.size());
        const std::string item = spec.substr(at, end - at);
        at = end + 1;
        const size_t eq = item.find('=');
        const std::string name = item.substr(0, eq), value = eq == std::string::npos ? "0" : item.substr(eq + 1);
        if (name != kSetItem) {
            SetItem(items, name, value);
        } else if (!AddSet(value, items, left)) {
            std::printf("[hd] H3_HD_OPTIONS: no set %s (hd, hdsodsp, sodsp)\n", value.c_str());
            return std::string();
        }
    }
    std::string out;
    for (const auto& [name, value] : items) out += (out.empty() ? "" : ",") + name + "=" + value;
    if (!left.empty()) {
        std::printf("[hd] shipped options not in an option run (their own Hd* tests):");
        for (const std::string& key : left) std::printf(" %s", key.c_str());
        std::printf("\n");
    }
    return out;
}

}  // namespace hdopt
