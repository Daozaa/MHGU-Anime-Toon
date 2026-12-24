// Relink Runtime Mods — public API description (Phase 1.5: trust model; Lua + native B layer).
//
// Self-contained so a mod author can copy it; sdk/runtime-mod/mod_api.h is the distributed copy
// (keep them identical; `make test-rmod-sdk` checks).
//
// TRUST MODEL (user decision, 2026-12-23): running/enabling a mod means you trust it, as with Minecraft Java
// mods. There is NO sandbox, NO permission gating, and NO default memory/instruction/time limits. Lua mods get
// the full Lua/LuaJIT standard library (io/os/debug/package/require/load, etc.), can read/write files, and
// native (B layer) mods are plain .so/.dll code. `enabled.txt` is the explicit opt-in; a mod you enable is
// trusted. Error isolation (pcall / hook error containment) still keeps a buggy Lua callback from crashing the
// host, but it is not a security boundary. Optional developer limits (`memory_max`, `instruction_limit`,
// `timeout_ms`) default to 0 = unlimited; set them only when debugging runaway loops.
//
// A mod is a folder under runtime_mods/ listed in runtime_mods/enabled.txt:
//
//   runtime_mods/<id>/mod.ini
//   runtime_mods/<id>/main.lua              kind = lua
//   runtime_mods/<id>/libfoo.so | .dll      kind = native (B layer; desktop; see runtime/mod_native.h)
//   runtime_mods/<id>/locales/<lang>.ini    optional: en es zh ko ja fr de ru
//   runtime_mods/<id>/config.ini            written by the runtime on F1 Save
//
// mod.ini:
//   [mod]
//   id, name, version (semver MAJOR.MINOR.PATCH[-pre]), kind = lua | native
//   api = 1, game = 1.4.0, lua = main.lua (lua) / native = libfoo.so (native)
//   engine = auto|luajit|lua54   (optional; Lua backend, default auto)
//   jit = on|off|auto            (LuaJIT only; default auto/on; off = interpreter)
//   memory_max / instruction_limit / timeout_ms  (optional; default 0 = unlimited)
//   permissions = ...            (legacy, accepted and ignored)
//   [dependencies]               required: id = range (missing/wrong version/failed load => mod refused)
//   [optional_dependencies]      absent => fine; present => version must match; loads before dependent
//   [conflicts]                  present + version matches => mod refused
//   same-point writes: read-modify-write composes; identical absolute writes merge; differing absolute writes without
//   reading the previous value => last write wins and RM_CONFLICT_HOOK_WRITE (5) is recorded (F1 manage/conflicts).
//   [load_order]                 after = id, ... / before = id, ... (ordering vs enabled mods; missing ignored)
//
// Version ranges: 1.2.3 (exact), 1.2.x / 1.* (wildcard), >=1.0.0, >1.0.0, <=2.0.0, <2.0.0, =1.0.0,
//   ^1.2.0, ~1.2.0, intervals [1.0.0,2.0.0) (1.0.0,2.0.0], comma/space = AND, "||" = OR, "*" = any.
// Load order: required dependencies load first; optional dependencies (when present) and [load_order]
// constraints are respected; independent mods keep enabled.txt order; cycles fail the involved mods.
//
// Lua API (`rm` is a plain table):
//   rm.api_version() -> 1
//   rm.log(level, msg) / rm.notify(title, text)
//   rm.setting_bool/int/choice/text/float/action{ ... }
//       bool/int/choice/text/float: persisted in config.ini; action has fn=function() ... end (no config, no dirty)
//       text: default='...' (max 127 bytes, single line); float: default/min/max/step (F1 stepper)
//       page: mods (default), display, graphics, controls, multiplayer/network, friends, misc, cheats, menu
//   rm.config_get_bool/int/choice/text/float(key)
//   rm.hook(point_or_addr, phase, priority, fn [, flags]) -> handle | nil, err
//       point: a named point (below) or an integer guest address of a recompiled function entry
//       (e.g. rm.game_base() + offset for this game version; validated with dispatch_lookup)
//   rm.hook_remove(handle)
//   rm.call_arg(call, index) / rm.call_set_arg(call, index, value)     r0..r3 (0..3), entry stack words (4..7)
//   rm.call_result(call) / rm.call_set_result(call, value)
//   rm.call_next(call)         AROUND only; first call runs the rest, later calls return the cached result
//   rm.call_skip(call, value)  AROUND only
//   rm.event(name, [priority,] fn) -> handle / rm.event_remove(handle)
//   rm.guest_read_u32(addr) / rm.guest_write_u32(addr, value)           mapped guest memory only
//   rm.guest_read_bytes(addr, len) -> string / rm.guest_write_bytes(addr, string)   1..4096 bytes
//   rm.guest_call(addr [, a0..a7]) -> r0 | nil, err                     call a recompiled function from a hook/event (game thread);
//                                                                    up to 8 args: r0-r3 + 4 stack words (AAPCS)
//   rm.guest_alloc(size) -> addr | nil, err; rm.guest_free(addr)       guest memory arena (zeroed; HLE heap, freed blocks reused; never
//                                                                    returned to the bump allocator; 1..16MiB/alloc)
//   rm.guest_exec(addr [, a0..a7]) -> r0 | nil, err                    run ARM code inside a guest_alloc block (interpreter/JIT;
//                                                                    same 8-arg ABI; game thread hook/event/action only)
//   rm.guest_scan(pattern [, start [, size]]) -> {addr,...}             exact byte pattern, mapped pages, max 128 hits
//   rm.point_addr(name) -> address | nil
//   rm.patch_add(addr, bytes [, label]) -> handle | nil, err            1..64 bytes; data overlay OR code patch (switches the
//       containing function to the interpreter via dispatch_interpret; code must stay within one function); conflicts/restore
//       as data patches; removed code patches restore bytes in the interpreter (the function stays interpreted)
//   rm.patch_remove(handle)                                            restore/recompute overlay
//   rm.game_base() -> main text base (0x200000 in this build)
//   rm.mod_loaded(id) -> bool / rm.mod_version(id) -> string | nil      dependency & interop queries
// Constants: rm.BEFORE, rm.AROUND, rm.AFTER, rm.REPLACE, rm.OVERRIDE (5th hook arg: allow REPLACE over an
// existing Forge/port detour; otherwise REPLACE is refused and recorded as a conflict).
// Points (Phase 2a): game.update, game.hit, game.monster.apply, game.monster.aggro, game.reaction.rank,
// game.net.action, game.equip.lookup; plus any recompiled function entry by address via rm.hook(addr, ...).
// Patch overlay: non-overlap applies; identical bytes merge; differing bytes conflict (first writer kept,
// recorded; RM_CONFLICT_PATCH_BYTES); removing a layer recomputes from original bytes + remaining layers.
// Code patches are allowed (within one recompiled function; dispatch_interpret) and validated headless; real-game
// code-patch smoke/hook-on-interpreted behavior still pending. Instruction hooks remain Phase 2.
// Host events: host.frame {name, dt}, host.settings_save {name}. Other names are refused.
// WASM (kind=wasm), text/custom UI, game.* events, management UI remain Phase 2b/later.
//
// WASM layer (Phase 2, Linux desktop + Android arm64): kind=wasm + wasm=file.wasm and optional aot/aot_x86_64/
// aot_aarch64 (wamrc 2.3.0; host arch prefers AOT else wasm; desktop .wasm uses Fast-JIT by default, Android interp/AOT);
// guest ABI in sdk/runtime-mod/wasm/rmod_wasm.h (WAMR 2.3.0, Fast-JIT by default; imports under module "rm"; exports rmod_init, hook fn(i32 call_id), event fn(i32 kind),
// action fn()); see docs/RUNTIME-MODS-PHASE2.md and sdk/runtime-mod/wasm/rmod_wasm.h. Supports bool/int/text/float/choice/
// action F1 rows, hooks/events add/remove/add_addr, config getters, guest bytes/call/scan, managed patches, game_base,
// mod_version, mod_loaded, point_addr; game.* events for the named points (game.update/hit/monster.*/rank/net/equip)
// are emitted after the point runs (kind 3..9 in WASM). AOT and mobile builds are follow-ups.
// Native B layer: include runtime/mod_native.h; export rmod_init(const RmHostApi*) (and optional
// rmod_shutdown / rmod_last_error). API v4 exposes F1 settings bool/int/choice/text/float/action + setting_locale,
// config_get_* (bool/int/choice/text/float), hooks/call/events, guest u32/bytes/call/scan, managed patches,
// mod queries/version, hook_add_addr and game_base; WASM uses the same managed surface via imports.
#ifndef MHGU_RUNTIME_MOD_API_H
#define MHGU_RUNTIME_MOD_API_H

#define RM_API_VERSION 1
#define RM_GAME_VERSION "1.4.0"

// Hook phases passed to rm.hook(point, phase, priority, fn) and native hook_add.
enum {
    RM_HOOK_BEFORE = 1,  // all run before the original; may change arguments; higher priority first
    RM_HOOK_AROUND = 2,  // middleware chain; call_next(call) to continue (once; later calls cached); higher priority outer
    RM_HOOK_AFTER = 3,   // all run after the result; lower priority first; run even after short-circuit/REPLACE/error
    RM_HOOK_REPLACE = 4, // exclusive replacement; no next; second REPLACE is a conflict
};

// 5th argument to rm.hook(..., flags) / native hook_add flags: allow REPLACE over an existing Forge/port detour.
#define RM_HOOK_OVERRIDE 1u

#endif
