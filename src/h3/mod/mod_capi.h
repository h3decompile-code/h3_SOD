#pragma once
// The game's side of the mod SDK's options interface (h3mod/options.h) over the options store (mod_store.h): one
// H3ModCtx per active mod, the H3OptionsApi function table and the H3HostApi a mod's h3mod_entry receives, and the
// runtime that loads and unloads mods when their switches change (docs/mod-settings.md 14.3).
//
// The DLL itself is loaded through a ModLoader the platform gives (LoadLibrary / GetProcAddress / FreeLibrary on
// Windows). Without one (this prototype's h3_game) a mod's options and events still work, its code is not loaded and
// the runtime notes why; the tests give a loader of their own functions.
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "h3/mod/h3mod/options.h"

namespace h3::mod {

class ModStore;

// A mod's context: created for an active mod; its subscriptions end with it.
struct ModContextDeleter {
    void operator()(H3ModCtx* ctx) const;
};
using ModContextPtr = std::unique_ptr<H3ModCtx, ModContextDeleter>;
ModContextPtr CreateModContext(ModStore& store, int mod);

const H3OptionsApi& OptionsApi();
const H3HostApi& HostApi();

class ModLoader {
public:
    struct Module {
        void* handle = nullptr;
        H3ModEntryFn entry = nullptr;
        H3ModShutdownFn shutdown = nullptr;  // optional
    };
    virtual ~ModLoader() = default;
    // The DLL at `path` (UTF-8) and its exports; false with *why.
    virtual bool Load(const std::string& path, Module& out, std::string* why) = 0;
    virtual void Free(Module& module) = 0;
};

// Loads every active mod at Start and follows the store's switches (ModStore::onActivation): on, a context and the
// mod's logic (h3mod_entry); off, h3mod_shutdown, every registration of the context dropped, the DLL freed.
class ModRuntime {
public:
    ModRuntime(ModStore& store, ModLoader* loader);
    ~ModRuntime();
    ModRuntime(const ModRuntime&) = delete;
    ModRuntime& operator=(const ModRuntime&) = delete;
    void Start();
    bool Loaded(int mod) const { return mods_.count(mod) != 0; }
    bool CodeLoaded(int mod) const;
    H3ModCtx* Context(int mod) const;
    std::vector<std::string> log;  // what happened (the game writes it to its log)

private:
    struct Entry {
        ModContextPtr ctx;
        ModLoader::Module module;
    };
    void Load(int mod);
    void Unload(int mod);
    ModStore& store_;
    ModLoader* loader_;
    std::map<int, Entry> mods_;
};

}  // namespace h3::mod
