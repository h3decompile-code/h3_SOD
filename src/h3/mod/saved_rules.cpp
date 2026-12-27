#include "h3/mod/saved_rules.h"

#include <set>

#include "h3/mod/builtin_options.h"
#include "h3/mod/mod_store.h"

namespace h3::mod {

namespace {

bool GroupOn(const ModStore& store, int m) {
    return store.Mod(m).pkg.decl.builtin && !store.Mod(m).pkg.broken && store.Active(m);
}

save::SavedRule RuleInForce(const BuiltinRow& row, const Options& o) {
    save::SavedRule r;
    if (row.color) {
        r.isText = true;
        r.text = o.sodsp.*(row.color);
    } else {
        r.number = row.sodsp ? o.sodsp.*(row.sodsp) : row.ours ? o.ours.*(row.ours) : o.hd.*(row.hd);
    }
    return r;
}

}  // namespace

bool BuiltinGroupOn(const ModStore& store) {
    for (int m = 0; m < store.Count(); ++m)
        if (GroupOn(store, m) && !store.Mod(m).pkg.decl.selfContained) return true;
    return false;
}

std::string RuleId(const ModStore& store, int m, int o) {
    const ModDecl& d = store.Mod(m).pkg.decl;
    return d.id + "." + d.options[size_t(o)].key;
}

std::vector<save::SavedRule> CollectRules(const ModStore& store, const Options& inForce, const RuleChangeDays& days,
                                          const std::vector<save::SavedRule>& loaded) {
    std::vector<save::SavedRule> rules;
    std::set<std::string> written;
    for (int m = 0; m < store.Count(); ++m) {
        if (!GroupOn(store, m)) continue;
        for (int o = 0; o < int(store.Mod(m).pkg.decl.options.size()); ++o) {
            const BuiltinRow* row = BuiltinRowOf(store, m, o);
            if (!row || row->inDevelopment) continue;
            save::SavedRule r = RuleInForce(*row, inForce);
            r.id = RuleId(store, m, o);
            if (const auto day = days.find(r.id); day != days.end()) r.changedDay = day->second;
            written.insert(r.id);
            rules.push_back(std::move(r));
        }
    }
    for (const save::SavedRule& r : loaded)
        if (written.insert(OptionIdNow(r.id)).second) rules.push_back(r), rules.back().id = OptionIdNow(r.id);
    return rules;
}

std::vector<std::string> RestoreRules(ModStore& store, const std::vector<save::SavedRule>& rules) {
    std::map<std::string, const save::SavedRule*> saved;
    for (const save::SavedRule& r : rules) saved[OptionIdNow(r.id)] = &r;
    std::vector<std::string> changed;
    for (int m = 0; m < store.Count(); ++m) {
        const ModDecl& d = store.Mod(m).pkg.decl;
        if (!GroupOn(store, m)) continue;
        std::map<int, OptValue> values;
        for (int o = 0; o < int(d.options.size()); ++o) {
            const auto it = saved.find(RuleId(store, m, o));
            if (it == saved.end()) continue;
            const save::SavedRule& r = *it->second;
            const OptionDecl& option = d.options[size_t(o)];
            if (option.midGame && (d.keepMidGame || option.keepMidGame)) continue;  // the player's setting
            // the game's own: fixed for the game, or changed while it ran
            if ((option.midGame && r.changedDay == 0) || r.isText != (option.type == OptType::kColor)) continue;
            OptValue v = store.Value(m, o);
            if (r.isText)
                v.text = r.text;
            else
                v.i = r.number;
            if (v == store.Value(m, o)) continue;
            values[o] = v;
        }
        for (int o : store.LoadGameRules(m, values)) changed.push_back(RuleId(store, m, o));
    }
    return changed;
}

}  // namespace h3::mod
