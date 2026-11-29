#include "h3/mod/mod_capi.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include "h3/mod/mod_keys.h"
#include "h3/mod/mod_store.h"

// The opaque context of h3mod/options.h.
struct H3ModCtx {
    h3::mod::ModStore* store = nullptr;
    int mod = -1;
    std::vector<int> tokens;  // the store's listener tokens
    int depth = 0;            // inside a callback: writes wait for the batch's end
    std::vector<std::pair<H3Opt, h3::mod::OptValue>> pending;
};

namespace h3::mod {

namespace {

// A handle: (mod + 1) << 16 | (option + 1).
constexpr uint32_t kModShift = 16;
constexpr uint32_t kOptionMask = 0xFFFF;

H3Opt MakeHandle(int m, int o) { return (uint32_t(m + 1) << kModShift) | uint32_t(o + 1); }
bool Decode(H3ModCtx* ctx, H3Opt h, int& m, int& o) {
    if (!ctx || !h) return false;
    m = int(h >> kModShift) - 1;
    o = int(h & kOptionMask) - 1;
    return m >= 0 && m < ctx->store->Count() && o >= 0 && o < int(ctx->store->Mod(m).pkg.decl.options.size());
}
const OptionDecl* Decl(H3ModCtx* ctx, H3Opt h, int& m, int& o) {
    if (!Decode(ctx, h, m, o)) return nullptr;
    return &ctx->store->Mod(m).pkg.decl.options[size_t(o)];
}

uint32_t CopyText(const std::string& s, char* buf, uint32_t cap) {
    if (buf && cap) {
        const size_t n = std::min(s.size(), size_t(cap) - 1);
        std::memcpy(buf, s.data(), n);
        buf[n] = '\0';
    }
    return uint32_t(s.size());
}

H3Opt H3MOD_CALL Find(H3ModCtx* ctx, const char* id) {
    if (!ctx || !id) return 0;
    const std::string ref = id;
    const ModStore& s = *ctx->store;
    const ModDecl& own = s.Mod(ctx->mod).pkg.decl;
    const size_t dot = ref.find('.');
    if (dot == std::string::npos) {
        const int o = own.IndexOf(ref);
        return o < 0 ? 0 : MakeHandle(ctx->mod, o);
    }
    const std::string modId = ref.substr(0, dot);
    const bool dependency = std::any_of(own.dependencies.begin(), own.dependencies.end(), [&](const Dependency& d) {
        return d.id == modId && d.kind != Dependency::Kind::kIncompatible;
    });
    const int m = s.Find(modId);
    if (!dependency || m < 0 || !s.Active(m)) return 0;  // built-in ids: not in the store yet
    const int o = s.Mod(m).pkg.decl.IndexOf(ref.substr(dot + 1));
    return o < 0 ? 0 : MakeHandle(m, o);
}

int32_t H3MOD_CALL Type(H3ModCtx* ctx, H3Opt h) {
    int m = 0, o = 0;
    const OptionDecl* d = Decl(ctx, h, m, o);
    return d ? int32_t(d->type) + 1 : H3_OPT_TYPE_NONE;
}

int32_t H3MOD_CALL GetInt(H3ModCtx* ctx, H3Opt h) {
    int m = 0, o = 0;
    const OptionDecl* d = Decl(ctx, h, m, o);
    if (!d) return 0;
    const OptValue v = ctx->store->Effective(m, o);
    switch (d->type) {
    case OptType::kBool:
    case OptType::kInt:
    case OptType::kEnum:
        return v.i;
    case OptType::kColor: {
        uint32_t rgb = 0;
        return ColorRgb(v.text, rgb) ? int32_t(rgb) : 0;
    }
    default:
        return 0;
    }
}

uint32_t H3MOD_CALL GetEnumId(H3ModCtx* ctx, H3Opt h, char* buf, uint32_t cap) {
    int m = 0, o = 0;
    const OptionDecl* d = Decl(ctx, h, m, o);
    if (!d || d->type != OptType::kEnum) return CopyText("", buf, cap);
    const OptValue v = ctx->store->Effective(m, o);
    return CopyText(v.i >= 0 && v.i < int(d->values.size()) ? d->values[size_t(v.i)] : "", buf, cap);
}

int32_t H3MOD_CALL SetContains(H3ModCtx* ctx, H3Opt h, const char* valueId) {
    int m = 0, o = 0;
    const OptionDecl* d = Decl(ctx, h, m, o);
    if (!d || d->type != OptType::kSet || !valueId) return 0;
    const int k = d->IndexOf(valueId);
    return k >= 0 && (ctx->store->Effective(m, o).mask & (uint64_t(1) << k)) ? 1 : 0;
}

uint64_t H3MOD_CALL SetMask(H3ModCtx* ctx, H3Opt h) {
    int m = 0, o = 0;
    const OptionDecl* d = Decl(ctx, h, m, o);
    return d && d->type == OptType::kSet ? ctx->store->Effective(m, o).mask : 0;
}

int32_t H3MOD_CALL TableInt(H3ModCtx* ctx, H3Opt h, int32_t rowId, int32_t column) {
    int m = 0, o = 0;
    const OptionDecl* d = Decl(ctx, h, m, o);
    if (!d || d->type != OptType::kTable || column < 0 || column >= int32_t(d->columns.size())) return 0;
    const TableColumn& c = d->columns[size_t(column)];
    const OptValue v = ctx->store->Effective(m, o);
    auto it = v.cells.find(std::to_string(rowId) + "." + c.key);
    // a content default ({"content": ...}) is the game's value: the prototype has no content table and returns 0
    return it != v.cells.end() ? it->second : (c.contentDefault ? 0 : c.def);
}

uint32_t H3MOD_CALL GetText(H3ModCtx* ctx, H3Opt h, char* buf, uint32_t cap) {
    int m = 0, o = 0;
    const OptionDecl* d = Decl(ctx, h, m, o);
    if (!d) return CopyText("", buf, cap);
    return CopyText(ctx->store->Effective(m, o).text, buf, cap);
}

int32_t H3MOD_CALL GetKey(H3ModCtx* ctx, H3Opt h, uint32_t* vk, uint32_t* modifiers) {
    int m = 0, o = 0;
    const OptionDecl* d = Decl(ctx, h, m, o);
    KeyChord k;
    if (!d || d->type != OptType::kKey || !ParseChord(ctx->store->Effective(m, o).text, k) || !k.scan) {
        if (vk) *vk = 0;
        if (modifiers) *modifiers = 0;
        return 0;
    }
    if (vk) *vk = ChordVirtualKey(k);
    if (modifiers) *modifiers = k.modifiers;  // the same bits as H3_KEY_*
    return 1;
}

int32_t H3MOD_CALL IsEnabled(H3ModCtx* ctx, H3Opt h) {
    int m = 0, o = 0;
    return Decl(ctx, h, m, o) && ctx->store->Enabled(m, o) ? 1 : 0;
}

int32_t Write(H3ModCtx* ctx, H3Opt h, const OptValue& v) {
    int m = 0, o = 0;
    const OptionDecl* d = Decl(ctx, h, m, o);
    if (!d || m != ctx->mod) return H3_E_HANDLE;
    if (d->scope == Scope::kRule) return H3_E_SCOPE;
    std::string why;
    if (!ValueValid(*d, v, &why)) return H3_E_RANGE;
    if (ctx->depth > 0) {
        ctx->pending.emplace_back(h, v);
        return H3_OK;
    }
    return ctx->store->Set(m, o, v, ChangeReason::kUser, &why) ? H3_OK : H3_E_SCOPE;
}

void Flush(H3ModCtx* ctx) {
    if (ctx->depth > 0 || ctx->pending.empty()) return;
    std::vector<std::pair<H3Opt, OptValue>> pending;
    pending.swap(ctx->pending);
    for (const auto& [h, v] : pending) Write(ctx, h, v);
}

int32_t H3MOD_CALL SetInt(H3ModCtx* ctx, H3Opt h, int32_t value) {
    int m = 0, o = 0;
    const OptionDecl* d = Decl(ctx, h, m, o);
    if (!d) return H3_E_HANDLE;
    OptValue v;
    switch (d->type) {
    case OptType::kBool:
    case OptType::kInt:
    case OptType::kEnum:
        v.i = value;
        break;
    case OptType::kColor: {
        constexpr size_t kRgbText = sizeof("#rrggbb");
        char buf[kRgbText] = {};
        constexpr uint32_t kRgbMask = 0xFFFFFF;
        std::snprintf(buf, sizeof buf, "#%06x", uint32_t(value) & kRgbMask);
        v.text = buf;
        break;
    }
    default:
        return H3_E_TYPE;
    }
    return Write(ctx, h, v);
}

int32_t H3MOD_CALL SetText(H3ModCtx* ctx, H3Opt h, const char* value) {
    int m = 0, o = 0;
    const OptionDecl* d = Decl(ctx, h, m, o);
    if (!d) return H3_E_HANDLE;
    if (!value || (d->type != OptType::kKey && d->type != OptType::kColor && d->type != OptType::kFile))
        return H3_E_TYPE;
    OptValue v;
    if (d->type == OptType::kKey) {
        if (*value && !NormalizeChord(value, v.text)) return H3_E_RANGE;
    } else {
        v.text = value;
    }
    return Write(ctx, h, v);
}

uint32_t H3MOD_CALL Subscribe(H3ModCtx* ctx, H3Opt opt, H3OptChanged cb, void* user) {
    if (!ctx || !cb) return 0;
    int fm = -1, fo = -1;
    if (opt && !Decode(ctx, opt, fm, fo)) return 0;
    const int token = ctx->store->Listen(
        [ctx, opt, cb, user, fm, fo](int m, int o, ChangeReason r) {
            if (opt ? (m != fm || o != fo) : m != ctx->mod) return;
            ++ctx->depth;
            cb(ctx, MakeHandle(m, o), H3OptReason(r), user);
            --ctx->depth;
        },
        nullptr);
    ctx->tokens.push_back(token);
    return uint32_t(token);
}

uint32_t H3MOD_CALL OnBatchDone(H3ModCtx* ctx, H3OptBatchDone cb, void* user) {
    if (!ctx || !cb) return 0;
    const int token = ctx->store->Listen(nullptr, [ctx, cb, user](int m, ChangeReason r) {
        if (m != ctx->mod) return;
        ++ctx->depth;
        cb(ctx, H3OptReason(r), user);
        --ctx->depth;
        Flush(ctx);
    });
    ctx->tokens.push_back(token);
    return uint32_t(token);
}

uint32_t H3MOD_CALL OnAction(H3ModCtx* ctx, H3Opt opt, H3OptAction cb, void* user) {
    int m = 0, o = 0;
    const OptionDecl* d = Decl(ctx, opt, m, o);
    if (!d || !cb || m != ctx->mod || d->type != OptType::kAction) return 0;
    const int token = ctx->store->ListenActions([ctx, opt, cb, user, m, o](int am, int ao) {
        if (am != m || ao != o) return;
        ++ctx->depth;
        cb(ctx, opt, user);
        --ctx->depth;
        Flush(ctx);
    });
    ctx->tokens.push_back(token);
    return uint32_t(token);
}

void H3MOD_CALL Unsubscribe(H3ModCtx* ctx, uint32_t token) {
    if (!ctx) return;
    auto it = std::find(ctx->tokens.begin(), ctx->tokens.end(), int(token));
    if (it == ctx->tokens.end()) return;
    ctx->tokens.erase(it);
    ctx->store->Unlisten(int(token));
}

void H3MOD_CALL Log(H3ModCtx*, const char*) {}

}  // namespace

void ModContextDeleter::operator()(H3ModCtx* ctx) const {
    if (!ctx) return;
    for (int t : ctx->tokens) ctx->store->Unlisten(t);
    delete ctx;
}

ModContextPtr CreateModContext(ModStore& store, int mod) {
    if (mod < 0 || mod >= store.Count() || !store.Active(mod)) return nullptr;
    ModContextPtr ctx(new H3ModCtx);
    ctx->store = &store;
    ctx->mod = mod;
    return ctx;
}

const H3OptionsApi& OptionsApi() {
    static const H3OptionsApi kApi = {sizeof(H3OptionsApi),
                                      H3MOD_ABI_VERSION,
                                      Find,
                                      Type,
                                      GetInt,
                                      GetEnumId,
                                      SetContains,
                                      SetMask,
                                      TableInt,
                                      GetText,
                                      GetKey,
                                      IsEnabled,
                                      SetInt,
                                      SetText,
                                      Subscribe,
                                      OnBatchDone,
                                      OnAction,
                                      Unsubscribe};
    return kApi;
}

const H3HostApi& HostApi() {
    static const H3HostApi kHost = {sizeof(H3HostApi), H3MOD_ABI_VERSION, &OptionsApi(), Log};
    return kHost;
}

ModRuntime::ModRuntime(ModStore& store, ModLoader* loader) : store_(store), loader_(loader) {}

ModRuntime::~ModRuntime() {
    store_.onActivation = nullptr;
    while (!mods_.empty()) Unload(mods_.begin()->first);
}

void ModRuntime::Start() {
    store_.onActivation = [this](int m, bool active) {
        if (active)
            Load(m);
        else
            Unload(m);
    };
    for (int m = 0; m < store_.Count(); ++m)
        if (store_.Active(m)) Load(m);
}

bool ModRuntime::CodeLoaded(int mod) const {
    auto it = mods_.find(mod);
    return it != mods_.end() && it->second.module.entry != nullptr;
}

H3ModCtx* ModRuntime::Context(int mod) const {
    auto it = mods_.find(mod);
    return it == mods_.end() ? nullptr : it->second.ctx.get();
}

void ModRuntime::Load(int m) {
    if (mods_.count(m)) return;
    Entry l;
    l.ctx = CreateModContext(store_, m);
    if (!l.ctx) return;
    const ModDecl& d = store_.Mod(m).pkg.decl;
    if (!d.logic.empty()) {
        std::string why;
        const std::string path = store_.Mod(m).pkg.folder + "/" + d.logic;
        if (!loader_) {
            log.push_back(d.id + ": loading " + d.logic + " is not implemented yet (prototype); its options work");
        } else if (!loader_->Load(path, l.module, &why) || !l.module.entry) {
            log.push_back(d.id + ": " + d.logic + " not loaded: " + why);
            if (l.module.handle) loader_->Free(l.module);
            l.module = {};
        } else if (const int32_t r = l.module.entry(&HostApi(), l.ctx.get()); r != 0) {
            // a failed entry: what it registered goes with the context, the DLL is freed
            log.push_back(d.id + ": h3mod_entry failed (" + std::to_string(r) + ")");
            l.ctx.reset();
            loader_->Free(l.module);
            l.module = {};
            l.ctx = CreateModContext(store_, m);
        } else {
            log.push_back(d.id + ": " + d.logic + " loaded");
        }
    }
    mods_.emplace(m, std::move(l));
}

void ModRuntime::Unload(int m) {
    auto it = mods_.find(m);
    if (it == mods_.end()) return;
    Entry l = std::move(it->second);
    mods_.erase(it);
    if (l.module.shutdown) l.module.shutdown(l.ctx.get());
    l.ctx.reset();  // every subscription, action and handler registered through it
    if (l.module.handle || l.module.entry) {
        loader_->Free(l.module);
        log.push_back(store_.Mod(m).pkg.decl.id + ": unloaded");
    }
}

}  // namespace h3::mod
