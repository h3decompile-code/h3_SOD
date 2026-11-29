// Preferences diff test (h3/game/prefs.h): readPrefs 0x50b750 and its callees against the port on random registries.
// The image's registry, _getcwd and timeGetTime imports are redirected to one fake (FakeHost); the port talks to the
// same fake through PrefsHost. Compared: every call in order (name, sizes, result, written bytes), the registry
// afterwards, g_config with the ten bytes after it, the app/CD paths, the four test globals and showIntro.
#include <windows.h>

#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/prefs_stand.h"
#include "h3/game/prefs.h"
#include "test.h"

using namespace prefstand;

TEST(Diff_Prefs) {
    Hooks hooks;
    CHECK(hooks.ok);
    if (!hooks.ok) return;
    const uint32_t widthVa = AccessorGlobal(a::kDesktopWidth), heightVa = AccessorGlobal(a::kDesktopHeight);
    SavedPrefsGlobals savedGlobals;  // including the bytes a long network name writes after g_config
    std::mt19937 rng(20261024);
    const int cases = test::Cases(4000);
    int bad = 0, defaults = 0, created = 0;
    for (int n = 0; n < cases && bad < 5; ++n) {
        FakeHost theirs, ours;
        const std::string cwd = n % 7 == 0 ? std::string(250, 'x') : "C:\\Games\\Heroes" + std::to_string(rng() % 100);
        theirs.cwd = cwd;
        RandomRegistry(theirs, rng, cwd);
        theirs.time = rng() % 3 ? rng() % 100000 : 0x7fff0000u + rng() % 0x20000;  // also negative sums
        theirs.timeStep = rng() % 3 ? rng() % 50 : 0x30000000u + rng();
        ours.keyExists = theirs.keyExists;
        ours.createDenied = theirs.createDenied;
        ours.values = theirs.values;
        ours.cwd = cwd;
        ours.time = theirs.time;
        ours.timeStep = theirs.timeStep;
        defaults += theirs.values.count("Music Volume") == 0;
        created += !theirs.keyExists && !theirs.createDenied;

        h3::game::Prefs p;
        Seed(p, rng);
        p.desktopWidth = int32_t(rng() % 3000);
        p.desktopHeight = int32_t(rng() % 2000);
        std::memcpy(At(widthVa), &p.desktopWidth, 4);
        std::memcpy(At(heightVa), &p.desktopHeight, 4);
        const uint32_t seed = rng();
        ref::CallCdecl<void>(a::kSrand, seed);
        h3::Random mine;
        mine.Seed(seed);

        g_host = &theirs;
        ref::CallFast<void>(a::kReadPrefs);
        if (n % 5 == 0) ref::CallFast<void>(a::kWritePrefs);
        g_host = nullptr;
        h3::game::ReadPrefs(p, ours, mine);
        if (n % 5 == 0) h3::game::WritePrefsToRegistry(p, ours);

        Snapshot st = TheirSnapshot();
        const Snapshot so = OurSnapshot(p);
        // Only GOG has the four-byte CD path copy; the ENG/RUS readers copy the whole app path.
        if (ref::CurrentBuild() != ref::Build::Gog) st.cdPath = so.cdPath;
        const bool same = theirs.log == ours.log && st == so && theirs.values == ours.values;
        if (!same && bad++ < 5)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(n) + ": " + Describe(theirs.log, ours.log) + "; " +
                                               DescribeBytes(st.config, so.config) +
                                               (st.appPath != so.appPath ? "; app path" : "") +
                                               (st.cdPath != so.cdPath ? "; CD path" : "") +
                                               (st.showIntro != so.showIntro ? "; showIntro" : ""));
    }
    std::printf("  %d registries (%d without Music Volume, %d fresh keys)\n", cases, defaults, created);
    CHECK_EQ(bad, 0);
}
