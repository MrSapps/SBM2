/* Native C replacements for ROM routines ("hooks").
 *
 * When the interpreter is about to execute an instruction at a hooked
 * address, the C function runs instead. It sees the machine through the
 * globals and helpers below, and must leave registers, flags and the stack as
 * the original would (at least where callers rely on them), normally by
 * ending with Ret_RTL()/Ret_RTS(), or JumpLong() for a tail jump.
 *
 * Hooks assume native mode, D = 0 and the M/X widths given in their table
 * entry; otherwise the original code runs (counted as a fallback). */
#ifndef HOOK_H
#define HOOK_H
#include <stdint.h>
#include "snes.h"

typedef struct Hook {
    uint32_t addr;
    const char *name;
    void (*fn)(void);
    uint8_t p_clear, p_set;   /* P bits that must be 0 / 1 on entry */
    uint16_t ignore;          /* outputs the shadow check skips (IGN_*) */
    uint8_t n, stride;        /* also at addr + k * stride, k < n (n = 0: addr only);
                               * continuations after a table of jsl's */
} Hook;

enum { IGN_A = 1, IGN_X = 2, IGN_Y = 4, IGN_NZ = 8, IGN_C = 16, IGN_V = 32,
       /* frame drivers: no shadow check of the whole call (NMIs fall inside
        * it); the hooks it reaches are still checked one by one */
       NO_SHADOW = 64,
       /* the hook may start in emulation mode (e = 1): the reset code */
       EMU_OK = 128,
       /* the M flag on exit; only for rows whose every caller sets the width it needs (say so in a
        * comment on the row) */
       IGN_M = 256 };

extern Snes *g_snes;
extern Cpu *g_cpu;
extern uint8_t *g_ram;

/* WRAM by 24-bit address ($7E/$7F, or $00-$3F:0000-1FFF), no side effects. */
static inline uint8_t ram8(uint32_t a)
{
    return g_ram[(a & 0xFF0000) >= 0x7E0000 ? a & 0x1FFFF : a & 0x1FFF];
}
static inline uint32_t ram_ofs(uint32_t a)
{
    return (a & 0xFF0000) >= 0x7E0000 ? a & 0x1FFFF : a & 0x1FFF;
}
static inline uint16_t ram16(uint32_t a)
{
    uint32_t o = ram_ofs(a);
    return g_ram[o] | g_ram[(o + 1) & 0x1FFFF] << 8;
}
static inline void ram8_set(uint32_t a, uint8_t v) { g_ram[ram_ofs(a)] = v; }
static inline void ram16_set(uint32_t a, uint16_t v)
{
    uint32_t o = ram_ofs(a);
    g_ram[o] = v;
    g_ram[(o + 1) & 0x1FFFF] = v >> 8;
}

/* Any 24-bit address through the bus (registers, DMA, ROM, open bus...). */
uint8_t ReadLong8(uint32_t addr);
uint16_t ReadLong16(uint32_t addr);
/* The data bus as an instruction leaves it: what a read of an unmapped address returns. */
void SetOpenBus(uint8_t v);
void WriteLong8(uint32_t addr, uint8_t v);
void WriteLong16(uint32_t addr, uint16_t v);
/* ROM / WRAM without side effects. */
uint8_t PeekLong8(uint32_t addr);
uint16_t PeekLong16(uint32_t addr);
uint32_t PeekLong24(uint32_t addr);

/* Flags. */
void SetNZ8(uint8_t v);
void SetNZ16(uint16_t v);
void SetFlag(uint8_t flag, int on);
static inline int GetFlag(uint8_t flag) { return (g_cpu->p & flag) != 0; }
/* Register widths (as rep/sep would). */
void SetM8(int on);
void SetX8(int on);

/* Control flow. */
void Push8(uint8_t v);
uint8_t Pull8(void);
void Ret_RTL(void);
void Ret_RTS(void);
void JumpLong(uint32_t addr);
/* JSL into ROM code (interpreted, hooks still active) and wait for its RTL. */
void CallLong(uint32_t addr);

/* Continuation routines: the way to write a routine that may span frames
 * (a wait loop inside a callee) with no native state across the frame.
 * One C function is registered in the hook table at its entry and at the
 * return address of every call that may cross a frame (the address of the
 * instruction after the jsl). It switches on g_entry_pc, the address it was
 * entered at:
 *     CO_BEGIN;  ...  CO_CALL(0xCC7235, 0xCC0066);  ...  CO_END;
 * CO_CALL runs the jsl like the original (return address on the SNES stack);
 * if the callee returns, the code goes on inline; if it reaches a frame
 * boundary first, the function returns at once, the interpreter (or the
 * native frame driver) carries on, and when the callee returns to ret the
 * hook there enters the function again at that case. Values that live
 * across a CO_CALL must live where the original keeps them (registers,
 * WRAM, SNES stack), never in C locals or statics. The case labels jump
 * into blocks (allowed in C), so no initialised locals across a CO_CALL. */
extern uint32_t g_entry_pc;
int CallLongC(uint32_t addr, uint32_t ret);
#define CO_BEGIN switch (g_entry_pc) { default:
#define CO_CALL(addr, ret) do { if (!CallLongC(addr, ret)) return; } while (0); \
    __attribute__((fallthrough)); case ret:
#define CO_END }
/* Set when a plain CallLong ran through a frame boundary (a bug: that call
 * must be a CO_CALL); hybrid reports it. */
extern long g_calllong_crossed;
extern uint32_t g_calllong_crossed_at;

/* Table of all hooks (game.c). */
extern const Hook g_hooks[];
extern const int g_nhooks;

/* A native routine that stands in for a ROM routine somebody watches (the bot's exec callbacks on
 * the boss routines) calls this where the original would have been entered, so the watcher sees
 * the entry: `x` is the X register the original's callers pass. Only the bot runner sets it. */
extern void (*g_hook_observer)(uint32_t addr);
void hook_observe(uint32_t addr, uint16_t x);

/* Installs the dispatcher on s. enable: per-hook flags (NULL = all). */
void hook_install(Snes *s, const uint8_t *enable);
/* Shadow check: each hooked call is also run by the interpreter on a copy of
 * the machine and the results compared (registers, WRAM, PPU registers). */
extern int g_hook_check;
extern int g_hook_check_failed;
/* Statistics. */
extern long *g_hook_calls, *g_hook_fallbacks;
extern int g_last_hook;
int hook_find(const char *name);
/* Strict mode (hybrid -X): count interpreted instructions on s that are not part of a frame
 * wait loop, per routine entry; abort_on_first stops at the first one. */
void hook_strict(Snes *s, int abort_on_first);
void hook_strict_report(void);
void hook_strict_run_break(void);
/* Fuzzing (hybrid --fuzz): at points of a replay, hooks are called an extra time on randomised
 * inputs (the object record, scratch, registers) and the native result is compared with the
 * interpreter's by the shadow check. Each forced call is undone afterwards, so the replay itself
 * is unchanged. Call 'index' of seed S (S >= 1) draws its inputs from a generator seeded by
 * (S, index): a failure names both and `--fuzz-only S:INDEX` repeats just that call. */
typedef struct HookFuzz {
    const char *names;       /* comma separated hook names, or "ALL" (every hook of bank $C0 from $A000) */
    int seeds, calls;        /* seeds 1..seeds, `calls` forced calls each */
    long start;              /* first logic frame to force at (default 3000) */
    long every;              /* hook calls between forced calls (default 25) */
    int only_seed, only_call;/* (> 0 / >= 0) run just this one */
    int light;               /* registers and flags only: the game state stays as the replay has it */
    int nset;
    struct { uint32_t offset; uint16_t value; int word; } set[16];   /* WRAM poked before each call */
} HookFuzz;
extern HookFuzz g_fuzz;      /* armed when g_fuzz.names is set */
extern long g_fuzz_frame;    /* hybrid: the logic frame being run */
extern long g_fuzz_done_calls;
int hook_fuzz_finished(void);
int hook_fuzz_set(const char *spec);   /* "ADDR=VAL[:w]": ADDR = hex offset in bank $7E; returns 0 on success */

/* Native mode (port/native.c): CallLong / the frame driver run the hook at the current PC
 * directly instead of going through snes_step. hook_exec returns 1 if a hook ran. */
extern int g_native;
int hook_exec(Snes *s);

#endif
