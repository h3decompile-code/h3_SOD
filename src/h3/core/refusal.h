#pragma once
// Where the port refused (a diagnostic, no game logic): every `return H3_REFUSED;` notes its file and line before it
// returns std::nullopt. A refusal propagates outwards through its callers, each of them noting its own site, so the
// first note since the last Clear is the deepest site: where the port first said "not reproduced". (A few functions
// return nullopt for "none" rather than a refusal; their note only shows when nothing else refused.)
// The diff tests clear the ring before our side runs and name the deepest site of a case that refused while the
// original ran on (parity P4: a refusal on real data is a failure, and the note says where to look).
#include <optional>
#include <string>

namespace h3::refusal {

struct Site {
    const char* file = nullptr;
    int line = 0;
};

void Note(const char* file, int line);
// A refusal named by its reason rather than its line (CombatManager::Fail's text, kept for the notes).
void NoteWhat(const std::string& what);
// Forgets the notes (and the count).
void Clear();
// Called by Clear with whether anything was noted since the last Clear, before it forgets: the diff tests' branch
// coverage counts the original's blocks reached between two Clears as compared only when ours noted no refusal there.
// Null (the default): nothing is called.
using ClearHook = void (*)(bool noted);
void SetClearHook(ClearHook hook);
// The notes since the last Clear.
int Count();
// The oldest note since the last Clear (the deepest site of the first refusal), or a site with no file.
Site First();
// Whether First() is in the user interface's code (a path part "ui"): the combat screen's drawing, not its logic.
bool FirstInUi();
// "file:line" of First() with the path shortened to its last three parts, or "" without a note.
std::string FirstText();
// Every note since the last ResetSites, by site (the leaves and the sites a refusal passed on its way out alike):
// "file:line count" lines, the most frequent first, at most `limit` of them.
std::string SitesText(int limit);
void ResetSites();

}  // namespace h3::refusal

// A refusal: notes the site, then std::nullopt (converts to any std::optional).
#define H3_REFUSED (::h3::refusal::Note(__FILE__, __LINE__), std::nullopt)
