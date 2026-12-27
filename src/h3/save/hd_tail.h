#pragma once
// HD+'s part of a saved game (HD_SOD.dll: game::save's HiHook 0x4be0b0 -> 0x0108c4b0, game::load's 0x4bca60 ->
// 0x0108bbc0), behind wzx_HW's chunk (HW_SOD.dll 0x4beb40 / 0x4bd880). Of both only the marks of the visited
// universities mean something in a single-player game (adv::VisitState::universities); the rest is kept as read.
// Layout: re/notes/hd-plus-handlers.md "The save tail", docs/save-extension.md. No original function.
#include <cstdint>
#include <vector>

namespace h3::save {

// `foreign`: a save's bytes after the game's data without our chunk (SaveTail::foreign). The marks as HD+ reads them:
// one byte per university, a bit per player; empty without its tail or with one cut short.
std::vector<uint8_t> ReadHdMarks(const std::vector<uint8_t>& foreign);

// The foreign bytes with these marks: HD+'s tail there gets them and the local player, everything else in it stays.
// Without its tail a new one goes behind wzx_HW's chunk - or behind an empty chunk (a zero dword: no blocks), so that
// HD reads the tail. Bytes that are no tail of HD are returned as they are.
std::vector<uint8_t> WriteHdMarks(const std::vector<uint8_t>& foreign, const std::vector<uint8_t>& marks,
                                  uint8_t localPlayer);

}  // namespace h3::save
