#include "h3/save/sodsp_save.h"

#include <algorithm>
#include <cstring>

#include "h3/mod/options.h"
#include "h3/save/save_game.h"

namespace h3::save {

namespace {

constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
constexpr int kLineChars = 72;  // FUN_10017be0: '\n' once a line holds more than 0x47 characters
// DAT_1005ab2c: the event's signature, strncpy'd into the 28 resource bytes (the rest zeros).
constexpr uint8_t kSignature[20] = {0xfe, 0x3c, 0xac, 0x8b, 0x98, 0x30, 0xa8, 0x05, 0x9c, 0x9a,
                                    0xe5, 0x10, 0xab, 0x4c, 0xc9, 0x85, 0x73, 0xae, 0xb5, 0x72};
constexpr uint16_t kEventPeriod = 0x4a6;      // FUN_1001a760: local_14 = 0x4a60000 (firstDay 0, period 0x4a6)
constexpr uint16_t kEventMinPeriod = 0x493;   // FUN_1001a6e0
constexpr int32_t kQuickSpellsFrom = 0x122937, kFindMeFrom = 0x12299c;  // the event versions that carry them
constexpr uint32_t kQuickTargetBase = 0x54cc, kQuickTargetStride = 0x548;  // combatManager's stack records
constexpr int kQuickSlots = 10, kQuickSlotBytes = 3;
constexpr int kLockNoiseRedrawAbove = 0x7fd4, kLockNoiseStep = 0x181, kRandMax = 0x7fff;

uint8_t Fold(uint8_t c) { return c >= 'A' && c <= 'Z' ? uint8_t(c + 32) : c; }

}  // namespace

std::string SodSpBase64Encode(const uint8_t* p, size_t n) {
    std::string out;
    int line = 0;
    while (n > 2) {
        line += 4;
        n -= 3;
        out += kAlphabet[p[0] >> 2];
        out += kAlphabet[(p[0] & 3) << 4 | p[1] >> 4];
        out += kAlphabet[(p[1] & 0xf) << 2 | p[2] >> 6];
        out += kAlphabet[p[2] & 0x3f];
        p += 3;
        if (line >= kLineChars) {
            out += '\n';
            line = 0;
        }
    }
    if (n != 0) {  // the tail group: no line check after it
        out += kAlphabet[p[0] >> 2];
        const int low = (p[0] & 3) << 4;
        if (n == 1) {
            out += kAlphabet[low];
            out += '=';
        } else {
            out += kAlphabet[p[1] >> 4 | low];
            out += kAlphabet[(p[1] & 0xf) << 2];
        }
        out += '=';
        line += 4;
    }
    if (line != 0) out += '\n';
    return out;
}

bool SodSpBase64Decode(const uint8_t* p, size_t n, std::vector<uint8_t>& out) {
    constexpr int8_t kInvalid = -128;  // 0x80: not a base64 character
    int8_t table[256];
    std::memset(table, kInvalid, sizeof table);
    for (int i = 0; i < 64; ++i) table[uint8_t(kAlphabet[i])] = int8_t(i);
    table['='] = 0;  // local_df: the table's byte 0x3d cleared after the memset
    size_t counted = 0;
    for (size_t i = 0; i < n; ++i)
        if (table[p[i]] != kInvalid) ++counted;
    if (counted == 0 || (counted & 3) != 0) return false;
    std::vector<uint8_t> o;
    o.reserve(counted / 4 * 3);
    uint8_t q[4] = {};
    int k = 0, pads = 0;
    for (size_t i = 0; i < n; ++i) {
        const uint8_t c = p[i];
        if (table[c] == kInvalid) continue;
        q[k] = uint8_t(table[c]);
        if (c == '=') ++pads;
        if (++k < 4) continue;
        k = 0;
        o.push_back(uint8_t(q[0] << 2 | q[1] >> 4));
        o.push_back(uint8_t(q[2] >> 2 | q[1] << 4));
        o.push_back(uint8_t(q[2] << 6 | q[3]));
        if (pads != 0) {
            if (pads > 2) return false;
            o.resize(o.size() - size_t(pads));
            out = std::move(o);
            return true;
        }
    }
    out = std::move(o);
    return true;
}

std::string SodSpBase64x3Encode(const uint8_t* data, size_t size) {
    const std::string a = SodSpBase64Encode(data, size);
    const std::string b = SodSpBase64Encode(reinterpret_cast<const uint8_t*>(a.data()), a.size());
    return SodSpBase64Encode(reinterpret_cast<const uint8_t*>(b.data()), b.size());
}

bool SodSpBase64x3Decode(const uint8_t* data, size_t size, std::vector<uint8_t>& out) {
    std::vector<uint8_t> a, b, c;
    if (!SodSpBase64Decode(data, size, a)) return false;
    if (!SodSpBase64Decode(a.data(), a.size(), b)) return false;
    if (!SodSpBase64Decode(b.data(), b.size(), c)) return false;
    out = std::move(c);
    return true;
}

uint32_t& SodSpCombatManagerAddress() {
    static uint32_t address = 0;
    return address;
}

std::array<uint8_t, kSodSpBlobSize> SodSpSaveBlob(const mod::SodSpSession& s, uint32_t combatManager) {
    std::array<uint8_t, kSodSpBlobSize> b{};
    auto put32 = [&](size_t at, uint32_t v) { std::memcpy(b.data() + at, &v, 4); };
    put32(1, uint32_t(kSodSpSaveVersion));
    put32(6, uint32_t(mod::SodSpSession::kOptionCount));
    for (int i = 0; i < mod::SodSpSession::kOptionCount; ++i) {
        int r;
        do r = mod::SodSpRand();
        while (r > kLockNoiseRedrawAbove);
        b[10 + size_t(i)] = uint8_t(s.locks[size_t(i)] + uint8_t(r / kLockNoiseStep) * 3);
    }
    put32(0x32, uint32_t(mod::SodSpSession::kFeatureCount));
    for (int i = 0; i < mod::SodSpSession::kFeatureCount; ++i) {
        int r;
        do r = mod::SodSpRand();
        while (r > kRandMax);
        b[0x36 + size_t(i)] = uint8_t(s.features[size_t(i)] + uint8_t(r >> 8) * 2);
    }
    for (size_t at : {size_t(0), size_t(5)}) {
        int r;
        do r = mod::SodSpRand();
        while (r > kRandMax);
        b[at] = uint8_t(r >> 7);
    }
    b[0x5f] = uint8_t(s.findMe);
    const uint32_t base = combatManager + kQuickTargetBase;
    for (int j = 0; j < kQuickSlots; ++j) {
        const int32_t spell = s.quickSpells[size_t(3 * j)], hex = s.quickSpells[size_t(3 * j + 1)],
                      target = s.quickSpells[size_t(3 * j + 2)];
        const size_t at = 0x41 + size_t(kQuickSlotBytes * j);
        b[at] = uint8_t(spell);
        b[at + 1] = target != 0;
        b[at + 2] = target != 0 ? uint8_t(int8_t(int32_t(uint32_t(target) - base) / int32_t(kQuickTargetStride)))
                                : uint8_t(hex);
    }
    return b;
}

bool IsSodSpEvent(const std::vector<map::TimedEvent>& events) {
    if (events.empty()) return false;
    const map::TimedEvent& e = events.back();
    if (e.computers != 0 || e.humans != 0 || e.firstDay != 0 || e.players != 0) return false;
    if (e.period != 0) {
        if (e.period < kEventMinPeriod) return false;
        // _strcmpi(resources as a C string, the signature): players (+0x2c, 0) ends the string at the latest.
        uint8_t res[sizeof e.resources + 1] = {};
        std::memcpy(res, e.resources, sizeof e.resources);
        for (size_t i = 0;; ++i) {
            const uint8_t a = Fold(res[i]), c = i < sizeof kSignature ? Fold(kSignature[i]) : 0;
            if (a != c) return false;
            if (a == 0) break;
        }
    }
    return !e.text.empty();
}

void StripSodSpNoise(std::vector<map::TimedEvent>& events) {
    if (!IsSodSpEvent(events)) return;
    std::string& text = events.back().text;
    constexpr size_t kSecondNoise = 5, kLocks = 10, kFeatures = 0x36, kFeaturesEnd = 0x41;  // SodSpSaveBlob
    constexpr uint8_t kLockStates = 3;
    std::vector<uint8_t> b;
    if (!SodSpBase64x3Decode(reinterpret_cast<const uint8_t*>(text.data()), text.size(), b) || b.size() < kFeaturesEnd) return;
    b[0] = b[kSecondNoise] = 0;
    for (size_t i = 0; i < size_t(mod::SodSpSession::kOptionCount); ++i) b[kLocks + i] %= kLockStates;
    for (size_t i = 0; i < size_t(mod::SodSpSession::kFeatureCount); ++i) b[kFeatures + i] &= 1;
    text.assign(b.begin(), b.end());
}

void DropSodSpEvent(std::vector<map::TimedEvent>& events) {
    if (IsSodSpEvent(events)) events.pop_back();
}

void DropNoState(SaveGameState& s) {
    DropSodSpEvent(s.map.events);
    for (game::HeroState& h : s.heroes) {
        if (h.isVisible) continue;
        h.mixedPosition = 0, h.objectTypeUnder = 0, h.objectBelowFlag = 0, h.objectBelowSetup = 0;
    }
}

map::TimedEvent SodSpEvent(const std::string& text) {
    map::TimedEvent e;
    e.text = text;
    std::memcpy(e.resources, kSignature, sizeof kSignature);
    e.period = kEventPeriod;
    return e;
}

void SodSpApplyLiveEvents(SaveGameState& s, const mod::SodSpSession& session) {
    std::vector<map::TimedEvent>& events = s.map.events;
    if (session.liveDropped && !events.empty()) events.pop_back();
    for (const std::string& text : session.liveEvents) events.push_back(SodSpEvent(text));
}

void SodSpPrepareSave(SaveGameState& s, mod::SodSpSession& session) {
    std::vector<map::TimedEvent>& events = s.map.events;
    // The live list as the image has it after the earlier saves of this game.
    SodSpApplyLiveEvents(s, session);
    auto dropOurs = [&] {
        if (!IsSodSpEvent(events)) return;
        events.pop_back();
        if (!session.liveEvents.empty())
            session.liveEvents.pop_back();
        else
            session.liveDropped = true;
    };
    auto append = [&] {
        const auto blob = SodSpSaveBlob(session, SodSpCombatManagerAddress());
        session.liveEvents.push_back(SodSpBase64x3Encode(blob.data(), blob.size()));
        events.push_back(SodSpEvent(session.liveEvents.back()));
    };
    if (!session.extended) {
        bool feature = false;
        for (int i = 0; i < mod::SodSpSession::kFeatureCount; ++i)
            if (i != 5 && i != 6 && session.features[size_t(i)] == 1) feature = true;
        bool locked = false;
        for (uint8_t l : session.locks)
            if (l != mod::SodSpSession::kNotLocked) locked = true;
        const map::MapObjects& o = s.map.objects;
        if (o.garrisons.size() < 0x100 && o.mines.size() < 0x100 && o.signs.size() < 0x100 && !feature && !locked) {
            dropOurs();
            append();
            s.sodSpCounts = false;
            return;
        }
        session.extended = 1;
        if (session.saveVersion == 0) {
            session.saveVersion = kSodSpSaveVersion;
            append();
        }
    } else {
        dropOurs();
        append();
    }
    // NewSMapHeader::save's LoHook (0x4c4bf5): 0x1f into the game's mapInfo; the pools' LoHooks: dword counts.
    s.mapInfo.SetI32(0, kSodSpHeaderVersion);
    s.sodSpCounts = true;
}

SodSpLoadedEvent SodSpDecodeEvent(const std::vector<map::TimedEvent>& events) {
    SodSpLoadedEvent e;
    if (!IsSodSpEvent(events)) return e;
    const std::string& text = events.back().text;
    std::vector<uint8_t> b;
    if (!SodSpBase64x3Decode(reinterpret_cast<const uint8_t*>(text.data()), text.size(), b)) return e;
    const uint32_t size = uint32_t(b.size());
    auto u32 = [&](uint32_t at) {
        uint32_t v = 0;
        std::memcpy(&v, b.data() + at, 4);
        return v;
    };
    if (size < 10) return e;
    const uint32_t n1 = u32(6);
    if (size < n1 + 10 || size < n1 + 14) return e;  // unsigned sums as the handler's
    const uint32_t n2 = u32(n1 + 10);
    const uint32_t end = n1 + n2 + 14;
    if (size < end) return e;
    e.valid = true;
    e.version = int32_t(u32(1));
    for (uint32_t i = 0; i < std::min<uint32_t>(n2, mod::SodSpSession::kFeatureCount); ++i)
        e.features.push_back(b[n1 + 14 + i]);
    for (uint32_t i = 0; i < std::min<uint32_t>(n1, mod::SodSpSession::kOptionCount); ++i) e.locks.push_back(b[10 + i]);
    // The handler reuses its counters (param_2 = n2, uVar7 = n1 + 14): a version with quick spells sets them to 30 /
    // the end before the size test (`(param_2 = 0x1e, uVar7 = uVar8, uVar8 + 0x1e <= size)`), so FindMe is looked
    // for past the 30 slot bytes even when they did not fit.
    uint32_t quickSize = n2, quickAt = n1 + 14;
    if (uint32_t(e.version) > uint32_t(kQuickSpellsFrom)) {
        quickSize = 30;
        quickAt = end;
        if (end + 30 <= size) {
            e.hasQuickSpells = true;
            std::memcpy(e.quickSpells.data(), b.data() + end, 30);
        }
    }
    if (uint32_t(e.version) > uint32_t(kFindMeFrom) && quickAt + quickSize + 1 <= size) {
        e.hasFindMe = true;
        e.findMe = int8_t(b[quickAt + quickSize]);
    }
    return e;
}

void SodSpApplyLoadedEvent(const SodSpLoadedEvent& e, mod::SodSpSession& session, mod::Options::SodSp& options,
                           uint32_t combatManager) {
    if (!e.valid) return;
    session.saveVersion = e.version;
    for (size_t i = 0; i < e.features.size(); ++i) session.features[i] = e.features[i];
    for (uint8_t& f : session.features) f &= 1;
    for (size_t i = 0; i < e.locks.size(); ++i) session.locks[i] = e.locks[i];
    for (uint8_t& l : session.locks) l = uint8_t(l % 3);
    if (e.hasQuickSpells) {
        const uint32_t base = combatManager + kQuickTargetBase;
        for (int j = 0; j < kQuickSlots; ++j) {
            const uint8_t* q = e.quickSpells.data() + kQuickSlotBytes * j;
            int32_t* slot = session.quickSpells.data() + 3 * j;
            slot[0] = int8_t(q[0]);
            if (q[1] != 0) {
                slot[1] = -1;
                slot[2] = int32_t(int8_t(q[2]) * int32_t(kQuickTargetStride) + base);
            } else {
                slot[1] = int8_t(q[2]);
                slot[2] = 0;
            }
        }
    }
    if (e.hasFindMe) session.findMe = int8_t(e.findMe) % 3;
    for (size_t i = 0; i < e.locks.size(); ++i) {
        if (session.locks[i] == mod::SodSpSession::kNotLocked) continue;
        if (bool mod::Options::SodSp::*field = mod::SodSpOptionField(int(i))) options.*field = session.locks[i] != 0;
    }
    // NewfullMap::load's hook (0x4fe541, 0x1001ae80): once the event is recognised and its locks applied, HeroFusion's
    // traits byte takes the option.
    session.fusionTraits = options.heroFusion ? 1 : 0;
}

void SodSpAfterLoad(const SaveGameState& s) {
    mod::SodSpSession& session = mod::SodSpSessionState();
    if (s.mapInfo.Version() == kSodSpHeaderVersion) session.extended = 1;
    SodSpApplyLoadedEvent(s.sodSpEvent, session, mod::Current().sodsp, SodSpCombatManagerAddress());
}

}  // namespace h3::save
