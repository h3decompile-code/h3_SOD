/* h3mod/options.h - the mod SDK's options interface, ABI version 1 (docs/mod-settings.md section 8).
 *
 * A mod's DLL exports h3mod_entry; the game passes a host table whose sub-tables are versioned by their size, so the
 * game can append functions without breaking built mods. Only C types cross the boundary (__cdecl, UTF-8 strings,
 * no C++ objects, no exceptions).
 *
 * Handles: find() once in h3mod_entry ("flankingBonus" for an own option, "fair_armies.ballista" for an option of a
 * mod in the manifest's dependencies); 0 is invalid and every read of 0 returns 0. Reads return the effective value in
 * the current context (inside a game the game's rules; disabledValue while enabledIf is false). Writes reach only the
 * mod's own ui / system options; rules are never written by code. Callbacks run on the game thread between actions;
 * a set_* inside a callback is applied after the batch.
 *
 * Load and unload (docs/mod-settings.md 14.3: no restart by default). The game loads the DLL at run time when the mod
 * is switched on and calls h3mod_entry, where the mod registers everything it needs (option subscriptions, actions,
 * its handlers of the other host tables); everything is registered through `ctx`. When the mod is switched off the
 * game, at a safe point between frames / actions, calls the optional h3mod_shutdown (free the mod's own resources,
 * stop its threads), then drops every registration made through `ctx` (subscriptions, actions, handlers), invalidates
 * the context and its handles, and unloads the DLL. A mod that cannot work this way declares "needsRestart": true in
 * mod.json.
 */
#ifndef H3MOD_OPTIONS_H
#define H3MOD_OPTIONS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#define H3MOD_EXPORT __declspec(dllexport)
#define H3MOD_CALL __cdecl
#else
#define H3MOD_EXPORT
#define H3MOD_CALL
#endif

#define H3MOD_ABI_VERSION 1

typedef struct H3ModCtx H3ModCtx; /* one per loaded mod, opaque */
typedef uint32_t H3Opt;           /* option handle; 0 = invalid */

typedef enum H3OptType {
  H3_OPT_TYPE_NONE = 0,
  H3_OPT_TYPE_BOOL,
  H3_OPT_TYPE_INT,
  H3_OPT_TYPE_ENUM,
  H3_OPT_TYPE_SET,
  H3_OPT_TYPE_TABLE,
  H3_OPT_TYPE_KEY,
  H3_OPT_TYPE_COLOR,
  H3_OPT_TYPE_FILE,
  H3_OPT_TYPE_STRING,
  H3_OPT_TYPE_ACTION
} H3OptType;

typedef enum H3OptReason {
  H3_OPT_USER = 1,     /* changed in the Mods window */
  H3_OPT_PRESET,       /* a preset or Defaults was applied */
  H3_OPT_GAME_START,   /* a new game copied the starting rules */
  H3_OPT_GAME_LOAD,    /* a save was loaded (its rules are now current) */
  H3_OPT_NETWORK,      /* the host's rules arrived */
  H3_OPT_MID_GAME,     /* a rule the author allows to change during a game changed */
  H3_OPT_CONTROL_API,  /* set_option over the control API */
  H3_OPT_CONDITION     /* enabledIf / visibleIf flipped (the effective value changed) */
} H3OptReason;

/* Results of the writes. */
enum {
  H3_OK = 0,
  H3_E_HANDLE = -1, /* 0 or a handle of another mod */
  H3_E_TYPE = -2,   /* the write does not fit the option's type */
  H3_E_RANGE = -3,  /* outside the declared range, off the step, an unknown value */
  H3_E_SCOPE = -4   /* a rule, or not editable now */
};

/* Modifiers of get_key. */
enum { H3_KEY_CTRL = 1, H3_KEY_ALT = 2, H3_KEY_SHIFT = 4 };

typedef void(H3MOD_CALL* H3OptChanged)(H3ModCtx* ctx, H3Opt opt, H3OptReason reason, void* user);
typedef void(H3MOD_CALL* H3OptBatchDone)(H3ModCtx* ctx, H3OptReason reason, void* user);
typedef void(H3MOD_CALL* H3OptAction)(H3ModCtx* ctx, H3Opt opt, void* user);

typedef struct H3OptionsApi {
  uint32_t size;    /* sizeof(H3OptionsApi) as the game knows it */
  uint32_t version; /* H3MOD_ABI_VERSION */

  H3Opt(H3MOD_CALL* find)(H3ModCtx*, const char* id);
  int32_t(H3MOD_CALL* type)(H3ModCtx*, H3Opt); /* H3OptType */

  int32_t(H3MOD_CALL* get_int)(H3ModCtx*, H3Opt); /* bool 0/1, int, enum index, color 0xRRGGBB */
  uint32_t(H3MOD_CALL* get_enum_id)(H3ModCtx*, H3Opt, char* buf, uint32_t cap); /* length; buf NUL-terminated */
  int32_t(H3MOD_CALL* set_contains)(H3ModCtx*, H3Opt, const char* valueId);
  uint64_t(H3MOD_CALL* set_mask)(H3ModCtx*, H3Opt); /* bit i = values[i] chosen */
  int32_t(H3MOD_CALL* table_int)(H3ModCtx*, H3Opt, int32_t rowId, int32_t column);
  uint32_t(H3MOD_CALL* get_text)(H3ModCtx*, H3Opt, char* buf, uint32_t cap); /* key chord, color, file path */
  int32_t(H3MOD_CALL* get_key)(H3ModCtx*, H3Opt, uint32_t* vk, uint32_t* modifiers); /* 1 bound, 0 unbound */
  int32_t(H3MOD_CALL* is_enabled)(H3ModCtx*, H3Opt); /* enabledIf && visibleIf */

  int32_t(H3MOD_CALL* set_int)(H3ModCtx*, H3Opt, int32_t value);
  int32_t(H3MOD_CALL* set_text)(H3ModCtx*, H3Opt, const char* value);

  uint32_t(H3MOD_CALL* subscribe)(H3ModCtx*, H3Opt opt /* 0 = all own options */, H3OptChanged cb, void* user);
  uint32_t(H3MOD_CALL* on_batch_done)(H3ModCtx*, H3OptBatchDone cb, void* user);
  uint32_t(H3MOD_CALL* on_action)(H3ModCtx*, H3Opt opt, H3OptAction cb, void* user);
  void(H3MOD_CALL* unsubscribe)(H3ModCtx*, uint32_t token);
} H3OptionsApi;

typedef struct H3HostApi {
  uint32_t size;    /* sizeof(H3HostApi) as the game knows it */
  uint32_t version; /* H3MOD_ABI_VERSION */
  const H3OptionsApi* options;
  void(H3MOD_CALL* log)(H3ModCtx*, const char* utf8Line);
} H3HostApi;

/* The mod's export: 0 on success. */
typedef int32_t(H3MOD_CALL* H3ModEntryFn)(const H3HostApi* host, H3ModCtx* ctx);
#define H3MOD_ENTRY_NAME "h3mod_entry"
/* The mod's optional export, called before the unload; the context is still valid during the call. */
typedef void(H3MOD_CALL* H3ModShutdownFn)(H3ModCtx* ctx);
#define H3MOD_SHUTDOWN_NAME "h3mod_shutdown"

#ifdef __cplusplus
}
#endif

#endif /* H3MOD_OPTIONS_H */
