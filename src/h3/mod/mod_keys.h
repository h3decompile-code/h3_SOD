#pragma once
// Key chords of mods' key bindings (docs/mod-settings.md 4.8): modifiers Ctrl, Alt, Shift and one key of the game's
// key table, written "Ctrl+Shift+F", "F7", "Alt+Num5". The game's input gives scan codes without the extended bit
// (h3/ui/input.cpp), so the arrows and the keypad's digits share codes: "Up" and "Num8" are the same key, and both
// spellings parse to the same chord (the text written back is the first name of the table: "Up").
#include <cstdint>
#include <string>
#include <vector>

namespace h3::mod {

enum ChordModifier : uint32_t { kChordCtrl = 1, kChordAlt = 2, kChordShift = 4 };

struct KeyChord {
    uint32_t modifiers = 0;  // ChordModifier bits
    int scan = 0;            // the scan code (0: unbound)
    bool operator==(const KeyChord& o) const { return modifiers == o.modifiers && scan == o.scan; }
};

struct KeyName {
    const char* name;
    int scan;
    uint32_t vk;  // the Windows virtual-key code (the C ABI's get_key)
};
const std::vector<KeyName>& KeyNames();

bool ParseChord(const std::string& text, KeyChord& out);
std::string ChordText(const KeyChord& k);
// The chord of a key press: the scan code and the UI message's qualifier (h3/ui/message.h: Shift 1/3, Ctrl 4,
// Alt 0x20). false for a key that is not bindable (a modifier alone, Esc, an unknown code).
bool ChordFromKey(int scan, int qualifier, KeyChord& out);
uint32_t ChordVirtualKey(const KeyChord& k);

// The game's own hot keys that a mod's binding may collide with (the adventure screen's), with a short name for the
// conflict message.
struct GameHotKey {
    KeyChord chord;
    const char* what;
};
const std::vector<GameHotKey>& GameHotKeys();

}  // namespace h3::mod
