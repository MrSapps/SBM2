/* Hook dispatcher and the API the native routines use (see hook.h). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hook.h"
#include "dead_scratch.h"

Snes *g_snes;
Cpu *g_cpu;
uint8_t *g_ram;

int g_hook_check, g_hook_check_failed;
long *g_hook_calls, *g_hook_fallbacks;
int g_last_hook = -1;

static uint8_t *s_enabled;
static uint8_t s_at[0x10000];   /* 1 if some hook has this low 16-bit address */
static int s_depth;

uint8_t ReadLong8(uint32_t a) { return snes_read(g_snes, a & 0xFFFFFF); }
void SetOpenBus(uint8_t v) { g_snes->mdr = v; }
uint16_t ReadLong16(uint32_t a) { uint16_t lo = ReadLong8(a); return lo | ReadLong8(a + 1) << 8; }
void WriteLong8(uint32_t a, uint8_t v) { snes_write(g_snes, a & 0xFFFFFF, v); }
void WriteLong16(uint32_t a, uint16_t v) { WriteLong8(a, v); WriteLong8(a + 1, v >> 8); }
uint8_t PeekLong8(uint32_t a) { return snes_peek(g_snes, a & 0xFFFFFF); }
uint16_t PeekLong16(uint32_t a) { return PeekLong8(a) | PeekLong8(a + 1) << 8; }
uint32_t PeekLong24(uint32_t a) { return PeekLong16(a) | (uint32_t)PeekLong8(a + 2) << 16; }

void SetFlag(uint8_t flag, int on)
{
    if (on) g_cpu->p |= flag;
    else g_cpu->p &= ~flag;
}
void SetNZ8(uint8_t v) { SetFlag(FN, v & 0x80); SetFlag(FZ, !v); }
void SetNZ16(uint16_t v) { SetFlag(FN, v & 0x8000); SetFlag(FZ, !v); }
void SetM8(int on) { SetFlag(FM, on); }
void SetX8(int on)
{
    SetFlag(FX, on);
    if (on) { g_cpu->x &= 0xFF; g_cpu->y &= 0xFF; }
}

void Push8(uint8_t v) { WriteLong8(g_cpu->sp, v); g_cpu->sp--; }
uint8_t Pull8(void) { g_cpu->sp++; return ReadLong8(g_cpu->sp); }

void Ret_RTL(void)
{
    uint16_t lo = Pull8();
    g_cpu->pc = (lo | Pull8() << 8) + 1;
    g_cpu->pb = Pull8();
}

void Ret_RTS(void)
{
    uint16_t lo = Pull8();
    g_cpu->pc = (lo | Pull8() << 8) + 1;
}

void JumpLong(uint32_t addr)
{
    g_cpu->pb = addr >> 16;
    g_cpu->pc = addr;
    if (g_snes->prof_entry) g_snes->prof_entry[addr & 0xFFFFFF]++;
}

/* A native hook that calls the interpreter (CallLong/CallLongC) and never gets its return: a run
 * into code that waits for an NMI that cannot come, say.  Name the hook and stop, so a hang is
 * never mistaken for a slow run. */
#define SPIN_LIMIT 200000000L
static void spin_abort(int owner, const char *what, uint32_t addr, uint32_t pc)
{
    const char *name = owner >= 0 && owner < g_nhooks ? g_hooks[owner].name : "?";
    uint32_t haddr = owner >= 0 && owner < g_nhooks ? g_hooks[owner].addr : 0;
    printf("hook %s (%06X): %s to %06X did not return within %ld steps (pc %06X): spin\n",
           name, haddr, what, addr, SPIN_LIMIT, pc);
    fflush(NULL);
    exit(4);
}

/* The callee returns to $7F:FFFF (never code), which ends the call. */
void CallLong(uint32_t addr)
{
    Snes *s = g_snes;
    Cpu *c = g_cpu;
    uint8_t *ram = g_ram;
    uint16_t sp0 = c->sp;
    Push8(0x7F);
    Push8(0xFF);
    Push8(0xFE);
    JumpLong(addr);
    hook_strict_run_break();
    /* (s_depth is left alone: inside a shadow-checked call it is already
     * up; under a NO_SHADOW driver the hooks reached here get checked.) */
    long spin = 0;
    int owner = g_last_hook;   /* the hook that made this call (nested hooks overwrite g_last_hook) */
    while (!(c->pb == 0x7F && c->pc == 0xFFFF && c->sp == sp0)) {
        if (++spin > SPIN_LIMIT) spin_abort(owner, "CallLong", addr, (uint32_t)c->pb << 16 | c->pc);
        if (!(g_native && hook_exec(s))) snes_step(s);
        uint32_t pc = (uint32_t)c->pb << 16 | c->pc;
        if (s->wait_at[pc & 0xFFFF] && snes_wait_point(s, pc) == WAIT_EXIT && !g_calllong_crossed++)
            g_calllong_crossed_at = addr;
    }
    g_snes = s; g_cpu = c; g_ram = ram;
}

void (*g_hook_observer)(uint32_t addr);

void hook_observe(uint32_t addr, uint16_t x)
{
    if (!g_hook_observer) return;
    uint16_t keep = g_cpu->x;
    g_cpu->x = x;
    g_hook_observer(addr);
    g_cpu->x = keep;
}

uint32_t g_entry_pc;
long g_calllong_crossed;
uint32_t g_calllong_crossed_at;

int CallLongC(uint32_t addr, uint32_t ret)
{
    Snes *s = g_snes;
    Cpu *c = g_cpu;
    uint8_t *ram = g_ram;
    uint16_t sp0 = c->sp;
    Push8(ret >> 16);
    Push8((ret - 1) >> 8);
    Push8(ret - 1);
    JumpLong(addr);
    hook_strict_run_break();
    int done = 1;
    long spin = 0;
    int owner = g_last_hook;   /* the hook that made this call (nested hooks overwrite g_last_hook) */
    while (!(c->pb == (uint8_t)(ret >> 16) && c->pc == (uint16_t)ret && c->sp == sp0)) {
        if (++spin > SPIN_LIMIT) spin_abort(owner, "CallLongC", addr, (uint32_t)c->pb << 16 | c->pc);
        snes_step(s);
        uint32_t pc = (uint32_t)c->pb << 16 | c->pc;
        if (s->wait_at[pc & 0xFFFF] && snes_wait_point(s, pc) == WAIT_EXIT) { done = 0; break; }
    }
    g_snes = s; g_cpu = c; g_ram = ram;
    return done;
}

int hook_find(const char *name)
{
    for (int i = 0; i < g_nhooks; i++) if (!strcmp(g_hooks[i].name, name)) return i;
    return -1;
}

/* --- shadow check --- */
static Snes s_shadow;

/* SBM2_SCRATCHLOG=1: collect (hook, low-RAM byte) pairs that differ, print them at exit. */
static int s_scratchlog = -2;
static struct { int hook; uint32_t addr; long n; } s_scr[4096];
static int s_nscr;
static void scratch_dump(void)
{
    for (int k = 0; k < s_nscr; k++)
        fprintf(stderr, "SCRATCH %-22s $%04X x%ld\n", g_hooks[s_scr[k].hook].name, s_scr[k].addr, s_scr[k].n);
}
static void scratch_note(int hook, uint32_t a)
{
    for (int k = 0; k < s_nscr; k++)
        if (s_scr[k].hook == hook && s_scr[k].addr == a) { s_scr[k].n++; return; }
    if (s_nscr < 4096) { s_scr[s_nscr].hook = hook; s_scr[s_nscr].addr = a; s_scr[s_nscr].n = 1; s_nscr++; }
}

static char s_fuzz_tag[64];   /* "seed S call C" while a forced call runs */

static int report(const Hook *h, const char *what, unsigned want, unsigned got)
{
    if (!g_hook_check_failed || getenv("SBM2_HOOKDIFF"))
        printf("hook %s (%06X): %s: interpreter %X, native %X%s%s\n", h->name, h->addr, what, want, got,
               s_fuzz_tag[0] ? "  fuzz " : "", s_fuzz_tag);
    g_hook_check_failed = 1;
    return 1;
}

static void check_call(Snes *s, int i)
{
    int s_ndiff = 0;
    const Hook *h = &g_hooks[i];
    if (s_scratchlog == -2) {
        s_scratchlog = getenv("SBM2_SCRATCHLOG") ? 1 : -1;
        if (s_scratchlog > 0) atexit(scratch_dump);
    }
    memcpy(&s_shadow, s, sizeof s_shadow);
    s_shadow.cpu.ctx = &s_shadow;
    s_shadow.hook = NULL;
    s_shadow.pad_record = 0;   /* the copy shares pad_rec with the live machine; its realloc freed the live buffer */
    /* Native code cannot take an NMI halfway; keep both sides NMI-free. */
    s_shadow.fs_hold = 1;
    uint8_t hold = s->fs_hold;
    s->fs_hold = 1;

    s_depth++;
    h->fn();
    s_depth--;
    s->fs_hold = hold;

    Cpu *n = &s->cpu, *r = &s_shadow.cpu;
    long steps = 0;
    do {
        snes_step(&s_shadow);
    } while (!(r->pc == n->pc && r->pb == n->pb && r->sp == n->sp) && ++steps < 10000000);
    if (steps >= 10000000) { report(h, "interpreter never reached native exit pc", r->pc, n->pc); return; }

    uint8_t pmask = 0xFF;
    if (h->ignore & IGN_NZ) pmask &= ~(FN | FZ);
    if (h->ignore & IGN_C) pmask &= ~FC;
    if (h->ignore & IGN_V) pmask &= ~FV;
    if (h->ignore & IGN_M) pmask &= ~FM;
    if (!(h->ignore & IGN_A) && r->a != n->a) report(h, "A", r->a, n->a);
    if (!(h->ignore & IGN_X) && r->x != n->x) report(h, "X", r->x, n->x);
    if (!(h->ignore & IGN_Y) && r->y != n->y) report(h, "Y", r->y, n->y);
    if ((r->p ^ n->p) & pmask) report(h, "P", r->p, n->p);
    if (r->db != n->db) report(h, "DB", r->db, n->db);
    if (r->d != n->d) report(h, "D", r->d, n->d);
    for (uint32_t a = 0; a < sizeof s->wram; a++) {
        if (a >= 0x100 && a <= n->sp) continue;   /* dead stack */
        if (dead_scratch(a)) continue;           /* dead scratch (dead_scratch.h) */
        if (s->wram[a] != s_shadow.wram[a] && s_scratchlog > 0 && a < 0x2000) {
            /* SBM2_SCRATCHLOG: list the low-RAM bytes each hook leaves different, and adopt the
             * interpreter's value so the run goes on in step (see dead_scratch.h). */
            scratch_note(i, a);
            s->wram[a] = s_shadow.wram[a];
            continue;
        }
        if (s->wram[a] != s_shadow.wram[a]) {
            char what[32];
            snprintf(what, sizeof what, "WRAM $%06X", 0x7E0000 + a);
            report(h, what, s_shadow.wram[a], s->wram[a]);
            if (getenv("SBM2_HOOKDIFF") && ++s_ndiff < 40) continue;   /* list the differing bytes */
            break;
        }
    }
    for (unsigned r = 0; r < sizeof s->ppu; r++)
        if (s->ppu[r] != s_shadow.ppu[r]) {
            char what[32];
            snprintf(what, sizeof what, "PPU register $21%02X", r);
            report(h, what, s_shadow.ppu[r], s->ppu[r]);
            break;
        }
    if (memcmp(s->dma, s_shadow.dma, sizeof s->dma)) report(h, "DMA registers", 0, 0);
    if (s->wram_addr != s_shadow.wram_addr) report(h, "$2181 address", s_shadow.wram_addr, s->wram_addr);
}

/* Hooks by 24-bit address, chained by low 16 bits in table order (the first enabled entry wins). */
static struct HookEnt { uint32_t addr; int idx; int next; } *s_ent;
static int s_nent, s_cap_ent;
static int s_head[0x10000], s_tail[0x10000];
int g_native;


/* --- fuzzing (hybrid --fuzz, see hook.h) --- */
HookFuzz g_fuzz;
long g_fuzz_frame, g_fuzz_done_calls;
static int dispatch_inner(Snes *s);

int hook_fuzz_set(const char *spec)
{
    char *eq = strchr(spec, '=');
    if (!eq || g_fuzz.nset >= 16) return 1;
    g_fuzz.set[g_fuzz.nset].offset = (uint32_t)strtoul(spec, NULL, 16) & 0x1FFFF;
    g_fuzz.set[g_fuzz.nset].value = (uint16_t)strtoul(eq + 1, NULL, 0);
    g_fuzz.set[g_fuzz.nset].word = strstr(eq, ":w") != NULL;
    g_fuzz.nset++;
    return 0;
}

static unsigned s_rng;
static unsigned rnd(void) { s_rng = s_rng * 1664525u + 1013904223u; return s_rng >> 8; }

/* The hooks a --fuzz list names (ALL: the bank $C0 routines from $A000, where the objects live). */
static int fuzz_pick(long n)
{
    static int idx[64], cnt = -1;
    if (cnt < 0) {
        cnt = 0;
        char buf[512];
        snprintf(buf, sizeof buf, "%s", g_fuzz.names);
        if (!strcmp(buf, "ALL")) {
            for (int i = 0; i < g_nhooks && cnt < 64; i++)
                if (g_hooks[i].addr >= 0xC0A000 && g_hooks[i].addr <= 0xC0FFFF) idx[cnt++] = i;
        } else {
            for (char *t = strtok(buf, ","); t && cnt < 64; t = strtok(NULL, ",")) {
                int i = hook_find(t);
                if (i < 0) { fprintf(stderr, "--fuzz: no hook %s\n", t); exit(2); }
                idx[cnt++] = i;
            }
        }
    }
    return cnt ? idx[n % cnt] : -1;
}

/* Hooks that read a pointer the game sets up (not [$6A]) get a plausible one: the bomb routines a
 * freshly made bomb in [$7C], the magnet update a slot record in [$97]. */
static int s_fuzz_x;   /* X for the forced call when the profile sets one (-1: random) */
static void fuzz_profile_boss(Snes *s, const Hook *h)
{
    /* the sun: the controller record $1000 (its position is where the sparks gather) and the
     * record the state runs on; each field from a small set that reaches every branch */
    uint8_t *w = s->wram;
    int part = !strncmp(h->name, "SunSpark", 8) || !strncmp(h->name, "SunGlow", 7) || !strncmp(h->name, "SunFlare", 8) ||
               !strncmp(h->name, "SunArm", 6) || !strncmp(h->name, "SunHand", 7);   /* a record beside the sun's */
    uint16_t rec = part ? 0x1100 : 0x1000;
    static const uint16_t states[] = { 0x9A85, 0x9ABA, 0x9B54, 0x9BDD, 0x9CA7, 0x9D44, 0x9DB4 };
    static const uint16_t small[] = { 0, 1, 2, 3, 0x20, 0x40, 0x80, 0xC0, 0x140, 0x70, 0x5A, 0x12 };
    memset(w + 0x1000, 0, 0x140);
    for (uint16_t r = 0x1000; r <= rec; r += 0x100) {
        uint16_t code = r == rec && !part ? (uint16_t)h->addr : states[rnd() % 7];
        if (r != 0x1000 && r != rec) continue;
        uint16_t v[] = { code, 0xCC, (uint16_t)(rnd() & 0x80), (uint16_t)(0x40 + rnd() % 0xE0), (uint16_t)(0x30 + rnd() % 0x40) };
        w[r] = v[0]; w[r + 1] = v[0] >> 8; w[r + 2] = v[1];
        w[r + 3] = states[rnd() % 7]; w[r + 4] = states[rnd() % 7] >> 8; w[r + 5] = 0xCC;
        w[r + 0x0F] = v[2];
        w[r + 0x11] = v[3]; w[r + 0x12] = v[3] >> 8;
        w[r + 0x14] = v[4]; w[r + 0x15] = v[4] >> 8;
        uint16_t hp = rnd() % 12; w[r + 0x20] = hp;
        w[r + 0x24] = (rnd() % 5 == 0);
        w[r + 0x26] = rnd() % 3;
        w[r + 0x32] = rnd() & 3;
        for (uint16_t o = 0x34; o <= 0x3A; o += 2) {
            uint16_t t = small[rnd() % 12]; w[r + o] = t; w[r + o + 1] = t >> 8;
        }
        uint16_t sx = 0x40 + rnd() % 0xE0; w[r + 0x1A] = sx; w[r + 0x1B] = sx >> 8;
    }
    w[0x1C8A] = 0x00; w[0x1C8B] = 0x22; w[0x1C8C] = 0x7E;   /* the sprite list the draw routine fills */
    if (part) {
        /* a part that has been started (a spark, CC:9EE4): its animation script (CA:C79F), the frame
         * counters and the attribute bits; without them the draw reads whatever lies at $0000 */
        uint8_t *r = w + rec;
        r[8] = 0x9F; r[9] = 0xC7; r[0xA] = 0xCA; r[0xB] = 0; r[0xC] = rnd() % 3; r[0xD] = 1 + rnd() % 3;
        r[0x1D] = 0x14; r[0x1E] = 0x08;
        memset(w + 0x2200, 0xFF, 0x200);
        for (unsigned i = 0; i < 0x200; i += 4) { w[0x2200 + i] = 0xFF; w[0x2201 + i] = 0xE0; }   /* all free */
    }
    s_fuzz_x = rec;
}

/* The routines every boss calls: a boss record at $1000 (as the sun's), a record list the new
 * children go into, the pointers the callers set up, a map with flames and lit bombs round the
 * boss, thrown bombs near it. */
static int is_boss_callee(const char *n)
{
    return !strncmp(n, "Boss", 4) || !strcmp(n, "CCE3A1") || !strcmp(n, "CCE36E");
}
static void fuzz_profile_boss_callee(Snes *s, const Hook *h)
{
    (void)h;
    uint8_t *w = s->wram;
    static const uint16_t timers[] = { 0, 0, 1, 2, 3, 4, 5, 0x3F, 0x40 };
    memset(w + 0x1000, 0, 0x800);
    uint16_t bx = 0x40 + rnd() % 0xE0, by = 0x30 + rnd() % 0x80;
    /* the record list: the boss and the tail node (priority $FF, linked to each other) */
    w[0x1000] = 0x85; w[0x1001] = 0x9A; w[0x1002] = 0xCC;
    w[0x1003] = 0x80; w[0x1004] = 0x40; w[0x1005] = 0x10; w[0x1006] = 0x40; w[0x1007] = 0x10;
    w[0x100F] = rnd() & 0x80;
    w[0x1011] = bx; w[0x1012] = bx >> 8; w[0x1014] = by; w[0x1015] = by >> 8;
    w[0x1010] = rnd(); w[0x1013] = rnd();
    uint16_t hp = rnd() % 0x18; w[0x1020] = hp;
    w[0x1024] = (rnd() % 4 == 0);
    w[0x1026] = timers[rnd() % 9];
    w[0x1040] = 0x85; w[0x1041] = 0x9A; w[0x1042] = 0xCC; w[0x1043] = 0xFF;
    w[0x1044] = 0x00; w[0x1045] = 0x10; w[0x1046] = 0x00; w[0x1047] = 0x10;
    /* P1: sometimes dying; the frame count */
    w[0x8000] = (rnd() & 1) ? 8 : 0; w[0x8001] = 0;
    w[0x80EF] = rnd();
    w[0x1C7A] = rnd();
    /* the caller's pointers and arguments */
    w[0x6A] = 0x3C; w[0x6B] = 0xA4; w[0x6C] = 0xCC;
    w[0x40] = 0x40 + rnd() % 0x70; w[0x41] = (rnd() % 3 == 0) ? 0xFF : 0; w[0x42] = rnd(); w[0x43] = 0;
    w[0x6D] = 0xC0; w[0x6E] = 0x97; w[0x6F] = 0xCC;
    w[0x70] = 0x1E; w[0x71] = 0xA3; w[0x72] = 0xCC;
    w[0x76] = 0x71; w[0x77] = 0xA7; w[0x78] = 0xCC;
    uint16_t again = 0xA77D;
    w[0x79] = again; w[0x7A] = again >> 8; w[0x7B] = 0xCC;
    /* the map round the boss: a flame or a lit bomb on the cell under it, the bombs and the
     * objects the thrown bomb check walks */
    for (unsigned a = 0x1C000; a < 0x1D000; a += 2) {
        unsigned r = rnd() % 6;
        uint16_t t = r < 3 ? 0 : r == 3 ? 1 : r == 4 ? 0x43 : 0x80;
        w[a] = t; w[a + 1] = 0;
    }
    uint16_t oy = w[0x5EFB] | w[0x5EFC] << 8, ox = w[0x5F01] | w[0x5F02] << 8;
    uint16_t idx = (uint16_t)((((by + oy) & 0x3F0) << 3) + (((bx + ox) & 0x3F0) >> 3));
    if ((idx & 0x7F) >= 0x40) idx &= 0xFFBF;
    uint16_t cell = idx & 0x0FFE;
    w[0x1C000 + cell] = (rnd() & 1) ? 0x43 : 0x01; w[0x1C000 + cell + 1] = 0;
    memset(w + 0x12000, 0, 0x200);
    static const uint16_t flags[] = { 0, 0x80, 0x1000, 0x5000, 0x0800 };
    for (int k = 0; k < 2; k++) {
        uint8_t *b = w + 0x12000 + 0x100 * k;
        uint16_t f = flags[rnd() % 5]; b[0] = f; b[1] = f >> 8;
        b[6] = rnd() & 7;
        b[0xA] = k == 0 ? cell : rnd(); b[0xB] = k == 0 ? cell >> 8 : (rnd() & 7);
        b[2] = rnd() & 0x7E;
        w[0x2960 + 2 * k] = 0x100 * k; w[0x2961 + 2 * k] = 0x20;
    }
    w[0x2964] = 0xFF; w[0x2965] = 0xFF;
    w[0x262A] = 0x00; w[0x262B] = 0x31; w[0x262C] = 0x00; w[0x262D] = 0x32; w[0x262E] = 0xFF; w[0x262F] = 0xFF;
    for (int k = 0; k < 2; k++) {
        uint8_t *o = w + 0x3100 + 0x100 * k;
        memset(o, 0, 0x100);
        o[0x7E] = 0; o[0x7F] = (rnd() % 5) ? 1 : 0;
        uint16_t px = bx + rnd() % 0x60 - 0x30, py = by + rnd() % 0x60 - 0x30;
        o[0x10] = px; o[0x11] = px >> 8; o[0x18] = py; o[0x19] = py >> 8;
        o[0x52] = (rnd() & 0x30) | (rnd() & 1);
        o[0x40] = 0; o[0x41] = 0x20 + k;
    }
    s_fuzz_x = 0x1000;
}

/* The scene tasks of the CC bank (scenes.cpp) that draw their record's animation. */
static int is_scene_task(const char *name)
{
    static const char *const prefixes[] = { "StageStart", "StageRestart", "Story", "Continue", "Choice", "Tie", "Results", "Tally",
                                            "CountAll", "Winner", "Trophies", "Spark", "Panel", "Accelerate",
                                            "Champion", "Banner", "Backdrop", "CopyTile", "Confetti", "Lottery",
                                            "Prize", "Preview" };
    for (unsigned k = 0; k < sizeof prefixes / sizeof *prefixes; k++)
        if (!strncmp(name, prefixes[k], strlen(prefixes[k]))) return 1;
    return 0;
}

/* The 2-8 boss and what it throws, and the death blast: the world of the boss callees (map with
 * flames and bombs, the player, the bomb list), the head at $1000 and the record the state runs on
 * at $1100 (the head itself for its own states). */
static int is_drop_hook(const char *n)
{
    return !strncmp(n, "Dropper", 7) || !strncmp(n, "DroppedBomb", 11) || !strncmp(n, "DropMarker", 10) ||
           !strncmp(n, "LaunchPuff", 10) || !strncmp(n, "Explosion", 9) || !strncmp(n, "Robot", 5) ||
           !strncmp(n, "Final", 5) || !strncmp(n, "Bouncer", 7);
}
static void fuzz_profile_drop(Snes *s, const Hook *h)
{
    fuzz_profile_boss_callee(s, h);
    uint8_t *w = s->wram;
    static const uint16_t small[] = { 0, 1, 2, 3, 6, 0x10, 0x20, 0x40, 0x7F, 0x80, 0x81, 0x100, 0x140, 0x8000 };
    static const uint16_t steps[] = { 0, 1, 2, 5, 6, 9, 13, 15 };
    static const uint16_t picks[] = { 0, 0, 0x10, 4, 8, 0xC, 0x20 };
    int body = (!strncmp(h->name, "Dropper", 7) && strncmp(h->name, "DropperF", 8)) || !strncmp(h->name, "Robot_", 6) ||
               !strncmp(h->name, "FinalBoss_", 10) || !strncmp(h->name, "Bouncer_", 8);
    uint16_t rec = body ? 0x1000 : 0x1100;
    uint8_t *r = w + rec;
    uint16_t px = 0x40 + rnd() % 0xC0, py = 0x30 + rnd() % 0x80;
    w[0x8010] = px; w[0x8011] = px >> 8; w[0x8018] = py; w[0x8019] = py >> 8;
    uint16_t rx = 0x20 + rnd() % 0xE0, ry = (rnd() % 8 == 0) ? 0xFFF0 : 0x10 + rnd() % 0xB0;
    r[0] = h->addr; r[1] = h->addr >> 8; r[2] = 0xCC;
    if (!body) { r[3] = 0x80; r[4] = 0x40; r[5] = 0x10; r[6] = 0x00; r[7] = 0x10; }   /* linked in front of the tail */
    r[0x11] = rx; r[0x12] = rx >> 8; r[0x14] = ry; r[0x15] = ry >> 8;
    r[0x13] = rnd(); r[0x10] = rnd();
    uint16_t v;
    v = (rnd() % 3 == 0) ? 0x8000 : 0; r[0x2A] = v; r[0x2B] = v >> 8; r[0x2C] = 0x7E;
    for (uint16_t o = 0x34; o <= 0x3A; o += 2) { v = small[rnd() % 14]; r[o] = v; r[o + 1] = v >> 8; }
    v = steps[rnd() % 8]; r[0x16] = v; r[0x17] = 0;
    v = (rnd() % 4 == 0) ? 6 : small[rnd() % 14]; r[0x18] = v; r[0x19] = v >> 8;
    if (body) {
        v = (rnd() % 3) ? 0 : (rnd() & 0xFFFF); r[0x28] = v; r[0x29] = v >> 8; v = (rnd() % 3) ? 0 : (rnd() & 0xFFFF); r[0x2A] = v; r[0x2B] = v >> 8;
        r[0x20] = rnd() % 12; r[0x21] = 0;
        r[0x24] = (rnd() % 5 == 0); r[0x26] = rnd() % 3;
        r[0x3A] = small[rnd() % 14] & 0xFF; r[0x3B] = 0;
    } else {
        r[0x36] = steps[rnd() % 8] << 4; r[0x37] = 0;
        v = picks[rnd() % 7]; r[0x38] = v; r[0x39] = 0;
        v = small[rnd() % 14]; r[0x22] = v; r[0x23] = v >> 8;
        r[0x30] = 0xCB; r[0x31] = 0xA8; r[0x32] = 0xCC;
    }
    uint16_t sx = 0x40 + rnd() % 0xE0; r[0x1A] = sx; r[0x1B] = sx >> 8;
    w[0x1000 + 0x1A] = sx; w[0x1000 + 0x1B] = sx >> 8;
    /* an animation that has been started */
    r[8] = 0x9F; r[9] = 0xC7; r[0xA] = 0xCA; r[0xB] = 0; r[0xC] = rnd() % 3; r[0xD] = 1 + rnd() % 3;
    r[0x1D] = 0x14; r[0x1E] = 0x08;
    memset(w + 0x2200, 0xFF, 0x200);
    for (unsigned i = 0; i < 0x200; i += 4) { w[0x2200 + i] = 0xFF; w[0x2201 + i] = 0xE0; }   /* all free */
    w[0x1C8A] = 0x00; w[0x1C8B] = 0x22; w[0x1C8C] = 0x7E;
    s_fuzz_x = rec;
}

/* The 3-8 boss: as the 2-8 boss, with its chase timer round the points it acts on, the state a hurt
 * flash goes back to, either facing on each axis and a heading; the parts see the body in the
 * states they look at, and stay on the screen (the seeker reads the map under it). */
static void fuzz_profile_bouncer(Snes *s, const Hook *h)
{
    fuzz_profile_drop(s, h);
    uint8_t *r = s->wram + s_fuzz_x;
    static const uint16_t chase[] = { 0, 0, 1, 2, 0x20, 0x21, 0x40, 0x41, 0xFF, 0x100, 0x101, 0x180 };
    static const uint16_t saved[] = { 0xB549, 0xB76D, 0xB7E9, 0xB567 };
    static const uint16_t eye[] = { 0, 1, 7, 8, 0x10, 0x40, 0x60, 0x61, 0x68, 0x180 };
    uint16_t v = chase[rnd() % 12]; r[0x3C] = v; r[0x3D] = v >> 8;
    v = saved[rnd() % 4]; r[3] = v; r[4] = v >> 8; r[5] = 0xCC;
    r[0x0F] = rnd() & 0xC0;
    r[0x2F] = rnd() & 0x1F;
    r[0x16] = rnd() % 3; r[0x17] = 0;
    r[0x18] = rnd() % 4; r[0x19] = 0;
    v = rnd() % 4; r[0x28] = v; r[0x29] = 0;
    r[0x20] = rnd() % 12; r[0x21] = 0;
    if (s_fuzz_x != 0x1000) {
        static const uint16_t body[] = { 0xB549, 0xB76D, 0xB7E9, 0xB940 };
        uint8_t *c = s->wram + 0x1000;
        v = body[rnd() % 4]; c[0] = v; c[1] = v >> 8; c[2] = 0xCC;
        v = (rnd() & 1) ? 0 : 0x10; c[0x3C] = v; c[0x3D] = v >> 8;
        c[0x26] = (rnd() % 3 == 0) ? 1 + rnd() % 8 : 0; c[0x27] = 0;
        v = eye[rnd() % 10]; r[0x32] = v; r[0x33] = v >> 8;
        v = 0x18 + rnd() % 0xB0; r[0x14] = v; r[0x15] = v >> 8;
        if (!strncmp(h->name, "BouncerShot", 11)) { v = (rnd() & 1) ? 0xFFF8 + rnd() % 0x10 : 0x10 + rnd() % 0xE0; r[0x11] = v; r[0x12] = v >> 8; }
    }
}

/* The 5-8 final boss: as the 2-8 boss, with its hit points over the whole range (form 1 has 28), the
 * picture animation inside its 6-record lists, timers round the volley window and either facing. */
static void fuzz_profile_final(Snes *s, const Hook *h)
{
    fuzz_profile_drop(s, h);
    uint8_t *r = s->wram + s_fuzz_x;
    static const uint16_t window[] = { 0, 1, 2, 0x10, 0x11, 0x12, 0x50, 0xD0, 0xD1, 0xE0 };
    r[0x20] = rnd() % 0x1E; r[0x21] = 0;
    r[0x16] = rnd() % 6; r[0x17] = 0;
    r[0x18] = rnd() % 4; r[0x19] = 0;
    uint16_t v = window[rnd() % 10]; r[0x3C] = v; r[0x3D] = v >> 8;
    r[0x0F] = (rnd() & 1) ? 0x80 : 0;
    if (strstr(h->name, "Reform") || strstr(h->name, "Fly")) r[0x16] &= 3;   /* form 2's picture list has 4 records */
    r[0x2E] = (rnd() % 4 == 0) ? 2 : 0; r[0x2F] = rnd() & 0x1F;
    r[0x3E] = (rnd() % 4 == 0) ? 1 : 4; r[0x3F] = 0;
    if (s_fuzz_x != 0x1000) {
        /* a part: the body's state is one the parts look at, its volley at times they act on */
        static const uint16_t body[] = { 0xC8D6, 0xCB56, 0xCC4B, 0xCF14, 0xCF52, 0xCF82, 0xD0B8 };
        uint8_t *c = s->wram + 0x1000;
        v = body[rnd() % 7]; c[0] = v; c[1] = v >> 8; c[2] = 0xCC;
        v = window[rnd() % 10] + ((rnd() & 1) ? 0x20 : 0); c[0x3C] = v; c[0x3D] = v >> 8;
        /* a ball's blink, or (the record that takes a ball over) the ball it copies */
        v = !strcmp(h->name, "FinalBall_TakeOver") ? 0x1000 : window[rnd() % 4];
        r[0x30] = v; r[0x31] = v >> 8;
        /* a ball looks at the map ahead of it: keep it on the screen (a point far off the map makes
         * the original's tile read run past bank $7F, into the I/O registers) */
        if (!strncmp(h->name, "FinalBall", 9)) { v = 0x18 + rnd() % 0xB0; r[0x14] = v; r[0x15] = v >> 8; }
    }
}

static void fuzz_profile(Snes *s, const Hook *h)
{
    uint8_t *w = s->wram;
    s_fuzz_x = -1;
    if (!strncmp(h->name, "Sun", 3)) { fuzz_profile_boss(s, h); return; }
    if (!strncmp(h->name, "Final", 5)) { fuzz_profile_final(s, h); return; }
    if (!strncmp(h->name, "Bouncer", 7)) { fuzz_profile_bouncer(s, h); return; }
    if (is_drop_hook(h->name)) { fuzz_profile_drop(s, h); return; }
    if (is_boss_callee(h->name)) { fuzz_profile_boss_callee(s, h); return; }
    if (!strncmp(h->name, "Vram", 4)) {
        /* core.cpp's VRAM uploads: the sprite tiles flagged or not, the game mode (normal, battle,
         * team battle; bit 11 holds the map rows), a copy request of up to 8 KiB from WRAM or ROM,
         * and the data bank the register writes go through ($00 or $80) */
        static const uint16_t modes[] = { 0, 0x0001, 0x8000, 0xA000, 0x0800, 0x8800, 0x9000, 0x4000 };
        uint16_t mode = modes[rnd() % 8];
        w[0xB9] = mode; w[0xBA] = mode >> 8;
        w[0xBB] = (rnd() & 1) ? 0 : 1 + rnd() % 0xFF;
        static const uint8_t banks[] = { 0x7E, 0x7F, 0xC5, 0xC9 };
        w[0x6A] = rnd(); w[0x6B] = rnd() & 0x7F;
        w[0x6D] = rnd(); w[0x6E] = rnd(); w[0x6F] = banks[rnd() % 4];
        w[0x40] = rnd(); w[0x41] = rnd() & 0x1F;
        s->cpu.db = (rnd() & 1) ? 0x80 : 0x00;
        return;
    }
    if (!strcmp(h->name, "AnimDrawFrame") || !strncmp(h->name, "StageSelect", 11) || !strncmp(h->name, "Arrow", 5) ||
        !strncmp(h->name, "Intro", 5) || !strncmp(h->name, "Title", 5) || is_scene_task(h->name)) {
        /* (also the stage-select tasks, which draw their record's animation) an animation record whose frame table and piece lists are in RAM (a random pointer would
         * land in unmapped space, where the interpreter reads open bus) */
        uint16_t rec = (uint16_t)(0x1000 + 0x40 * (rnd() % 8));
        uint8_t *r = w + 0x10000 + rec, *tab = w + 0x16000;
        unsigned frames = 1 + rnd() % 3;
        for (unsigned f = 0; f < frames; f++) {
            uint16_t piece = (uint16_t)(0x6100 + 0x40 * f);
            tab[4 * f] = piece; tab[4 * f + 1] = piece >> 8; tab[4 * f + 2] = 0x7F; tab[4 * f + 3] = 1 + rnd() % 3;
            uint8_t *pl = w + 0x10000 + piece;
            unsigned n = rnd() % 4;
            pl[0] = n;
            for (unsigned k = 0; k < 4 * n; k++) pl[1 + k] = rnd();
        }
        r[0x08] = 0x00; r[0x09] = 0x60; r[0x0A] = 0x7F;
        r[0x0B] = frames; r[0x0C] = rnd() % frames; r[0x0D] = rnd() % 3;
        r[0x0E] = rnd(); r[0x0F] = rnd();
        w[0x14000] = 0x00; w[0x14001] = 0x30; w[0x14002] = 0x7E;
        if (!strcmp(h->name, "TrophiesDraw")) {
            /* [$6A]: how many trophies (a player's count: 0-4; a random word would draw up to 65535) */
            w[0x16600] = rnd() % 5; w[0x16601] = 0;
            w[0x6A] = 0x00; w[0x6B] = 0x66; w[0x6C] = 0x7F;
        }
        if (!strcmp(h->name, "BackdropScriptStep") || !strcmp(h->name, "ChampionPlay")) {
            /* the champion backdrop's script (CC:556B) at [+$10] + [+$30], in RAM: 3-byte entries (a wait, back to
             * the start, or a copy whose entry, at $7F6500, gives a ROM source and a VRAM word) */
            uint8_t *sc = w + 0x16400, *e = w + 0x16500;
            for (unsigned k = 0; k < 4; k++) {
                unsigned kind = k == 0 ? 2 * (rnd() & 1) : rnd() % 3;   /* entry 0 not "back to the start" */
                uint16_t word = kind == 2 ? 0x6500 : (uint16_t)(rnd() % 4);
                sc[3 * k] = word; sc[3 * k + 1] = word >> 8; sc[3 * k + 2] = kind == 2 ? 0x7F : kind;
            }
            uint16_t src = 0x8000 | rnd(), vram = rnd() & 0x7FFF;
            e[0] = src; e[1] = src >> 8; e[2] = 0xC0 + rnd() % 8; e[3] = vram; e[4] = vram >> 8;
            r[0x10] = 0x00; r[0x11] = 0x64; r[0x12] = 0x7F;
            r[0x30] = 3 * (rnd() % 4); r[0x31] = 0;
            r[0x32] = rnd() % 3; r[0x33] = 0;
        }
        s_fuzz_x = rec;
        return;
    }
    if (!strncmp(h->name, "Blast", 5) || !strncmp(h->name, "BombCell", 8)) {
        static const uint16_t states[] = { 0x8000, 0x8004, 0x8024, 0x8080, 0x8001, 0x8800 };
        unsigned k = rnd() % 40;
        uint16_t p = 0x2000 + 0x100 * k;
        uint8_t *b = w + 0x10000 + p;
        memset(b, 0, 0x100);
        uint16_t cell = (0x300 + rnd() % 0x200) & 0x7FE;
        /* now and then a cell off the map (a poisoned $5E reads $A5A5): the tile reads then run past
         * the map, carrying into the bank */
        if (rnd() % 4 == 0) cell = (rnd() & 1) ? 0xA5A5 : (uint16_t)rnd();
        uint16_t v[] = { states[rnd() % 6], (uint16_t)((cell & 0x7E) << 1 | (cell >> 7) << 6), (uint16_t)(1 + rnd() % 0x48),
                         (uint16_t)((rnd() & 3) | 0x80 | (1 + rnd() % 9) << 8) };
        b[0] = v[0]; b[1] = v[0] >> 8; b[2] = v[1]; b[3] = v[1] >> 8; b[4] = v[2]; b[6] = v[3]; b[7] = v[3] >> 8;
        b[8] = 1; b[0xA] = cell; b[0xB] = cell >> 8; b[0xC] = 4;
        w[0x7C] = p; w[0x7D] = p >> 8; w[0x7E] = 0x7F;
        w[0x6A] = p; w[0x6B] = p >> 8; w[0x6C] = 0x7F;
    } else if (!strcmp(h->name, "MagnetUpdate")) {
        uint16_t p = 0x5828 + 0x40 * (rnd() % 4);
        w[0x97] = p; w[0x98] = p >> 8; w[0x99] = 0x7E;
    } else if (!strcmp(h->name, "BombsUpdate")) {
        /* a planted bomb: on a belt cell (battle upkeep on) it slides away; with its fuse at 1 and a
         * dissolving block beside it the block's debris flies; already exploding with its flame over
         * an ember tile (outside battle) an ember object appears */
        uint16_t p = 0x2000 + 0x100 * (rnd() % 40);
        uint8_t *b = w + 0x10000 + p;
        uint16_t cell = (0x300 + rnd() % 0x200) & 0x7FE;
        unsigned what = rnd() % 3;
        /* the bomb slots are $7F2000-$3FFF: before the stage has set them up (and the replay can be
         * anywhere) they hold the run-length unpack buffer, whose words read as live, exploding bombs
         * with flame lists that run off the map. Real bombs are placed in cleared slots. */
        memset(w + 0x10000 + 0x2000, 0, 40 * 0x100);
        memset(b, 0, 0x100);
        b[1] = 0x80; b[4] = 2 + rnd() % 0x40; b[6] = rnd() % 4; b[7] = 1 + rnd() % 4;
        b[0xA] = cell; b[0xB] = cell >> 8;
        w[0x32] &= ~1;
        if (what == 0) {
            w[0x1D000 + cell] = 0x17 + rnd() % 8; w[0x1D001 + cell] = 0;
            w[0x5D61] |= 0x80;
        } else {
            uint16_t next = cell + 2;
            w[0x5D61] &= ~0x80;
            w[0xBA] &= 0x7F;
            for (unsigned l = 0; l < 4; l++) { uint8_t *e = b + (l == 0 ? 0x10 : l == 1 ? 0x4C : l == 2 ? 0x88 : 0xC4); e[0] = e[1] = 0xFF; }
            uint8_t *e = b + 0xC4;
            e[0] = next; e[1] = next >> 8; e[2] = next; e[3] = next >> 8; e[4] = 1;
            e[6] = e[7] = 0xFF;
            if (what == 1) {
                b[4] = 1;
                w[0x1C000 + next] = 0x44; w[0x1C001 + next] = 0;
                w[0x1A000 + next] = 0x0A; w[0x1A001 + next] = 0x02;
            } else {
                b[1] = 0xC0; b[8] = 1; b[9] = 0;
                w[0x1C000 + next] = 0xCF; w[0x1C001 + next] = 0;
            }
        }
    } else if (!strncmp(h->name, "Find", 4) && !strcmp(h->name + strlen(h->name) - 5, "InMap")) {
        /* a code the map really holds, so the list is not empty */
        unsigned base = !strcmp(h->name, "FindTileInMap") ? 0x1C000 : 0x1D000;
        unsigned cell = ((rnd() % 32) * 0x80 + (rnd() % 32) * 2) & 0xFFE;
        w[0x94] = w[base + cell]; w[0x95] = w[base + cell + 1];
        w[0x97] = 0x00; w[0x98] = 0x60; w[0x99] = 0x7F;
    } else if (!strcmp(h->name, "DecodeCellRuns") || !strcmp(h->name, "DecodeRunsAt7C") ||
               !strcmp(h->name, "UnpackRuns")) {
        /* data in the ROM, not in a register or an open bus */
        uint32_t rom = 0xC40000 + (rnd() & 0x3FFE);
        if (!strcmp(h->name, "DecodeCellRuns")) {
            w[0x7F] = 0x93; w[0x80] = 0xF7; w[0x81] = 0xC5; w[0x4E] = (rnd() % 8) * 3; w[0x4F] = 0;
        } else if (!strcmp(h->name, "DecodeRunsAt7C")) {
            w[0x7C] = rom; w[0x7D] = rom >> 8; w[0x7E] = rom >> 16;
        } else {
            w[0x6D] = rom; w[0x6E] = rom >> 8; w[0x6F] = rom >> 16;
        }
    } else if (!strcmp(h->name, "ThrownDebris")) {
        uint16_t cell = (0x300 + rnd() % 0x200) & 0x7FE;
        w[0x5C0E] = cell; w[0x5C0F] = cell >> 8; w[0x5C10] = cell; w[0x5C11] = cell >> 8;
        w[0x1C] = 2 * (rnd() % 8); w[0x1D] = 0;
    } else if (!strcmp(h->name, "CarriedCopyTiles")) {
        /* the dropped object is a spawn slot ([$85]) */
        uint16_t p = (uint16_t)(0x8500 + 0x100 * (rnd() % 27));
        w[0x85] = p; w[0x86] = p >> 8; w[0x87] = 0x7E;
    } else if (!strncmp(h->name, "JumpPad", 7) || !strcmp(h->name, "PlayerGrab") || !strcmp(h->name, "sub_C19661")) {
        /* a jump pad (right or left, the Kind word's high byte now and then set) idle, holding or
         * flying; its count or landing cell; the first player on its cell or the landing cell or
         * elsewhere, within a few pixels of it or not, busy or not */
        uint16_t pl = w[0x6A] | w[0x6B] << 8;
        uint8_t *o = w + pl, *p1 = w + 0x8000;
        uint16_t cell = (uint16_t)(0x80 * (1 + rnd() % 28) + 2 * (2 + rnd() % 26));
        o[0xA8] = cell; o[0xA9] = cell >> 8;
        o[0x7E] = (rnd() & 1) ? 0xE0 : 0xA0; o[0x7F] = (rnd() % 4 == 0) ? 1 : 0;
        static const uint16_t moves[] = { 0, 1, 0x8000, 0x8001, 0x4000, 0x4001 };
        uint16_t m = moves[rnd() % 6];
        o[0xC0] = m; o[0xC1] = m >> 8;
        uint16_t c2 = (rnd() & 1) ? (uint16_t)(rnd() % 3) : (uint16_t)(cell + ((rnd() & 1) ? 0x10 : 0xFFF0));
        o[0xC2] = c2; o[0xC3] = c2 >> 8;
        uint16_t pc = (rnd() % 3 == 0) ? (uint16_t)(0x80 * (1 + rnd() % 28) + 2 * (1 + rnd() % 28)) : (rnd() & 1) ? cell : c2;
        p1[0xA8] = pc; p1[0xA9] = pc >> 8;
        uint16_t px = (uint16_t)(o[0x10] | o[0x11] << 8), py = (uint16_t)(o[0x18] | o[0x19] << 8);
        px = (uint16_t)(px + (int)(rnd() % 19) - 9); py = (uint16_t)(py + (int)(rnd() % 19) - 9);
        p1[0x10] = px; p1[0x11] = px >> 8; p1[0x18] = py; p1[0x19] = py >> 8;
        static const uint16_t status[] = { 0, 0, 0x0800, 0x0001, 0x0002, 0x0004 };
        uint16_t st = status[rnd() % 6];
        p1[0x52] = st; p1[0x53] = st >> 8;
    } else if (!strncmp(h->name, "Enemy", 5) || !strcmp(h->name, "NearCellCentre") ||
               !strncmp(h->name, "SightScan", 9) || !strncmp(h->name, "SeesP1", 6) ||
               !strncmp(h->name, "Chase", 5) || !strncmp(h->name, "Charge", 6)) {
        /* the walker types that turn into chasers (C1:8A8F, 8B35) get the chase state, and the
         * one that looks for the player the player in its band */
        int chaser_type = !strcmp(h->name, "Enemy85") || !strcmp(h->name, "Enemy82") || !strcmp(h->name, "Enemy93") ||
                          !strcmp(h->name, "Enemy8A") || !strcmp(h->name, "Enemy97");
        int blaster = !strcmp(h->name, "Enemy88") || !strcmp(h->name, "Enemy89") || !strcmp(h->name, "Enemy88Attack") ||
                      !strcmp(h->name, "Enemy89Attack") || !strcmp(h->name, "EnemyAttackStart") ||
                      !strcmp(h->name, "EnemyBlastWait") || !strcmp(h->name, "EnemySpawnBlast");
        int puller = !strcmp(h->name, "Enemy8C") || !strcmp(h->name, "ChaseTick") || !strcmp(h->name, "ChaseKeep") ||
                     !strcmp(h->name, "ChaseLook") || !strcmp(h->name, "ChaseClaim") || !strcmp(h->name, "ChaseStart") ||
                     !strcmp(h->name, "ChaseTrackWords") || !strcmp(h->name, "ChaseRelease") ||
                     !strcmp(h->name, "ChaseGiveUp");
        int switcher = !strcmp(h->name, "Enemy8A") || !strcmp(h->name, "Enemy97") ||
                       !strcmp(h->name, "Enemy8ASwitchMode") || !strcmp(h->name, "Enemy97SwitchMode");
        int dasher = !strncmp(h->name, "Enemy86", 7), lurker = !strncmp(h->name, "Enemy8B", 7);
        int passer = !strncmp(h->name, "Enemy8E", 7), lunger = !strncmp(h->name, "Enemy92", 7);
        int charger = !strncmp(h->name, "Charge", 6) || !strcmp(h->name, "EnemyType1");
        int chase = !strncmp(h->name, "Chase", 5) || chaser_type || blaster || puller || switcher || dasher || lurker ||
                    passer || lunger || charger;
        int sight = !strncmp(h->name, "SightScan", 9) || !strncmp(h->name, "SeesP1", 6) || !strcmp(h->name, "Enemy85") ||
                    !strcmp(h->name, "Enemy86") || !strcmp(h->name, "Enemy86PickDir") ||
                    !strcmp(h->name, "Enemy8E") || !strcmp(h->name, "Enemy8EPickDir") ||
                    puller || !strcmp(h->name, "Enemy8A") || !strcmp(h->name, "Enemy97") ||
                    !strcmp(h->name, "Enemy93") || charger;
        /* an enemy standing inside the map: its cell, the cell it heads for and the step to the
         * next one are real cells (rows $80 apart, columns 2 apart), its speed one of the table's */
        uint16_t pl = w[0x6A] | w[0x6B] << 8;
        uint8_t *o = w + pl;
        static const uint16_t steps[] = { 2, 0xFFFE, 0x80, 0xFF80 };
        uint16_t cell = (uint16_t)(0x80 * (1 + rnd() % 30) + 2 * (1 + rnd() % 30));
        uint16_t step = steps[rnd() % 4];
        uint16_t target = (rnd() & 1) ? cell : (uint16_t)(cell + step);
        o[0xA8] = cell; o[0xA9] = cell >> 8;
        o[0x4A] = step; o[0x4B] = step >> 8;
        o[0x4C] = target; o[0x4D] = target >> 8;
        o[0x46] = rnd() % 9; o[0x47] = 0;
        o[0x6C] = 1 << (rnd() % 4); o[0x6D] = 0;
        if (chase) {
            /* a chaser part-way through a leg or a detour: its position at (or near) the centre of
             * its cell half the time, so the steps get as far as the decisions; the state bits, the
             * aim it started with and the detour sides at random */
            unsigned ox = w[0x5F01] | w[0x5F02] << 8, oy = w[0x5EFB] | w[0x5EFC] << 8;
            uint16_t cx = (uint16_t)((((cell & 0x7F) << 3) - ox + 8) & 0x1FF);
            uint16_t cy = (uint16_t)((((cell & 0xF80) >> 3) - oy + 7) & 0x1FF);
            if (rnd() & 1) {
                cx = (uint16_t)(cx + (int)(rnd() % 7) - 3); cy = (uint16_t)(cy + (int)(rnd() % 7) - 3);
                o[0x10] = cx; o[0x11] = cx >> 8; o[0x18] = cy; o[0x19] = cy >> 8;
            }
            uint16_t d0 = (uint16_t)(rnd() & 0xF), st = (uint16_t)(rnd() % 16);
            if (st & 1) d0 |= 0x20;
            if (st & 2) d0 |= 0x40;
            if (st & 4) d0 |= 0x4000;
            if (st & 8) d0 |= 0x8000;
            if ((chaser_type || puller || switcher) && (rnd() & 1)) d0 |= 0x0080;   /* chasing already */
            if (chaser_type) {
                /* moving or not, hurt (frozen or over it) or not */
                static const uint16_t moves[] = { 0, 0x8000, 0x1000, 0x1800, 0x9000, 0x9800, 0xC000 };
                uint16_t m = moves[rnd() % 7];
                o[0xC0] = m; o[0xC1] = m >> 8;
            }
            o[0xD0] = d0; o[0xD1] = d0 >> 8;
            o[0xCE] = (rnd() & 1) ? (d0 & 0xF) : (rnd() & 0xF); o[0xCF] = 0;
            o[0xCC] = rnd() % 4; o[0xCD] = 0;
            o[0xDC] = rnd() & 1; o[0xDD] = 0; o[0xDE] = rnd() & 1; o[0xDF] = 0;
        }
        if (blaster) {
            /* a blaster at any point of its attack: the attack bits, its count near the period,
             * the animation over half the time, a short blast countdown */
            uint16_t m = (uint16_t)(rnd() & 0x000F);
            switch (rnd() % 4) {
            case 0: m |= 0x1000; break;
            case 1: m |= 0x1800; break;
            case 2: m |= 0x8000; break;
            default: break;
            }
            o[0xC0] = m; o[0xC1] = m >> 8;
            uint16_t period = (h->name[6] == '9') ? 0x1C0 : 0x140;
            uint16_t count = (rnd() & 1) ? (uint16_t)(period - 1 - rnd() % 2) : (uint16_t)(rnd() % 0x200);
            o[0xBE] = count; o[0xBF] = count >> 8;
            uint16_t timer = (rnd() & 1) ? 0x0FFF : (uint16_t)(rnd() & 0x0FFF);
            o[0x0C] = timer; o[0x0D] = timer >> 8;
            o[0xBC] = rnd() % 3; o[0xBD] = 0;
            if (rnd() & 1) o[0xD0] = (uint8_t)(o[0xD0] | 0xC0);   /* chasing already */
            else o[0xD0] = (uint8_t)(o[0xD0] & 0x3F);
            /* its callers leave the cell the frame's tile update noted in $5E (dead scratch, so
             * poisoned between frames): the blast is centred there */
            if (!strcmp(h->name, "EnemySpawnBlast")) { w[0x5E] = o[0xA8]; w[0x5F] = o[0xA9]; }
        }
        if (puller) {
            /* a puller resting or not ($EC near $40), holding the player or not (the hold bits,
             * hurt or not), held a while ($BE near $140); the hold taken by it, another or none;
             * the player dying now and then; the heading the look noted ($50) */
            static const uint16_t moves[] = { 0, 1, 9, 0x1000, 0x1001, 0x1009, 0x1800, 0x1801, 0x8000, 0x8001, 0xC000 };
            uint16_t m = moves[rnd() % 11];
            o[0xC0] = m; o[0xC1] = m >> 8;
            uint16_t ec = (rnd() & 1) ? (uint16_t)(0x3E + rnd() % 4) : (uint16_t)(rnd() % 0x80);
            o[0xEC] = ec; o[0xED] = ec >> 8;
            uint16_t be = (rnd() & 1) ? (uint16_t)(0x13E + rnd() % 4) : (uint16_t)(rnd() % 0x140);
            o[0xBE] = be; o[0xBF] = be >> 8;
            uint16_t me = (uint16_t)(w[0x6A] | w[0x6B] << 8);
            switch (rnd() % 3) {
            case 0: w[0x5D9A] = 0; w[0x5D9B] = 0; break;
            case 1: w[0x5D9A] = 0; w[0x5D9B] = 0x80; w[0x5D9C] = me; w[0x5D9D] = me >> 8; break;
            default: w[0x5D9A] = 0; w[0x5D9B] = 0x80; w[0x5D9C] = (uint8_t)(me + 0x100); w[0x5D9D] = (me + 0x100) >> 8; break;
            }
            if (rnd() % 4 == 0) w[0x8001] |= 0x08;
            else w[0x8001] &= (uint8_t)~0x08;
            w[0x50] = (uint8_t)(1 << (rnd() % 4)); w[0x51] = 0;
        }
        if (switcher) {
            /* the panel's state and the one it noted: equal or not, even, odd or none */
            static const uint16_t states[] = { 0, 1, 2, 3, 0xFFFF };
            uint16_t st = states[rnd() % 5], noted = (rnd() & 1) ? st : states[rnd() % 5];
            w[0x5AAC] = st; w[0x5AAD] = st >> 8;
            o[0xBE] = noted; o[0xBF] = noted >> 8;
            for (int i = 0x90; i <= 0x98; i++) o[i] = rnd();
        }
        if (dasher) {
            /* warming up or not (+$BC near 64), dashing or not, hurt or not; the cells dashed so
             * far (+$BE near 4); the rest (+$4E) about to run out or not */
            static const uint16_t moves[] = { 0, 0x8000, 0x1000, 0x1800, 0x9000, 0x9800, 0xC000 };
            uint16_t m = moves[rnd() % 7];
            o[0xC0] = m; o[0xC1] = m >> 8;
            o[0xBC] = (rnd() & 1) ? 0x40 : (uint8_t)(0x3E + rnd() % 4); o[0xBD] = 0;
            o[0xBE] = rnd() % 6; o[0xBF] = 0;
            static const uint16_t waits[] = { 0, 1, 2, 0x80 };
            uint16_t wt = waits[rnd() % 4];
            o[0x4E] = wt; o[0x4F] = wt >> 8;
        }
        if (!strncmp(h->name, "Enemy87", 7)) {
            /* the moves counted towards the next block (+$BE near 3), the cell empty or not */
            o[0xBE] = rnd() % 4; o[0xBF] = 0;
            if (rnd() & 1) { w[0x1C000 + cell] = 0; w[0x1C001 + cell] = 0; }
            static const uint16_t moves[] = { 0, 0x8000, 0x1000, 0x1800, 0xC000 };
            uint16_t m = moves[rnd() % 5];
            o[0xC0] = m; o[0xC1] = m >> 8;
            o[0x4E] = rnd() % 3; o[0x4F] = 0;
        }
        if (passer) {
            /* moving or not, hurt or not, the wait about to run out; the target cell, the cell on
             * and the neighbours hold what stops it ($C5, $C6, a bomb, a flame), a soft block or
             * floor */
            static const uint16_t moves[] = { 0, 0x8000, 0x1000, 0x1800, 0x9000, 0xC000 };
            uint16_t m = moves[rnd() % 6];
            o[0xC0] = m; o[0xC1] = m >> 8;
            o[0x4E] = rnd() % 3; o[0x4F] = 0;
            static const uint8_t tiles[] = { 0, 0xC2, 0xC5, 0xC6, 0x43, 0x01, 0x80 };
            uint16_t cells[3] = { target, (uint16_t)(cell + step), (uint16_t)(cell + steps[rnd() % 4]) };
            for (int i = 0; i < 3; i++)
                if (rnd() & 1) { w[0x1C000 + cells[i]] = tiles[rnd() % 7]; w[0x1C001 + cells[i]] = 0; }
        }
        if (lurker) {
            /* moving or not, hurt or not; the rest (+$4E) at the crouch ($20) or not */
            static const uint16_t moves[] = { 0, 0x8000, 0x1000, 0x1800, 0x9000, 0x9800, 0xC000 };
            uint16_t m = moves[rnd() % 7];
            o[0xC0] = m; o[0xC1] = m >> 8;
            static const uint16_t waits[] = { 0, 1, 2, 0x1F, 0x20, 0x21, 0x500 };
            uint16_t wt = waits[rnd() % 7];
            o[0x4E] = wt; o[0x4F] = wt >> 8;
        }
        if (charger) {
            /* hurt or not, walking, watching or charging (the wait about to run out, the charge's
             * speed noted); the step the look left ($40) back or on; the direction bits of State */
            static const uint16_t moves[] = { 0, 0x8000, 0x8080, 0x80C0, 0x1000, 0x1800, 0x9080, 0xC000 };
            uint16_t m = moves[rnd() % 8];
            o[0xC0] = m; o[0xC1] = m >> 8;
            o[0xCA] = rnd() % 3; o[0xCB] = 0;
            for (int i = 0xCC; i <= 0xDF; i++) o[i] = rnd();
            o[0x4E] = rnd() % 3; o[0x4F] = 0;
            o[0] = (uint8_t)((o[0] & 0xFC) | (rnd() & 3));
            uint16_t s40 = steps[rnd() % 4];
            w[0x40] = s40; w[0x41] = s40 >> 8;
        }
        if (lunger) {
            /* hurt or not, moving or not; lunging or not, struck or not; the lunge's frame count
             * near the strike's window, the animation over or not; the count near 192; the player
             * 1-3 cells ahead or elsewhere; a struck cell (its floor the kept tile or not) or none */
            static const uint16_t moves[] = { 0, 0x8000, 0x1000, 0x1800, 0x9000, 0xC000 };
            uint16_t m = moves[rnd() % 6];
            o[0xC0] = m; o[0xC1] = m >> 8;
            o[0xD0] = rnd() % 4; o[0xD1] = 0;
            static const uint8_t frames[] = { 0x3C, 0x3D, 0x3E, 0x3F, 0x50, 0x53, 0x54, 0x55, 0x56 };
            o[0xDA] = (rnd() % 4) ? frames[rnd() % 9] : (uint8_t)(rnd() % 0x80); o[0xDB] = 0;
            uint16_t timer = (rnd() & 1) ? 0x0FFF : (uint16_t)(rnd() & 0x0FFF);
            o[0x0C] = timer; o[0x0D] = timer >> 8;
            o[0xBC] = (rnd() & 1) ? (uint8_t)(0xBE + rnd() % 4) : (uint8_t)(rnd() % 0xC4); o[0xBD] = 0;
            uint16_t ls = steps[rnd() % 4];
            o[0xBE] = ls; o[0xBF] = ls >> 8;
            uint16_t pc = (rnd() % 4) ? (uint16_t)(cell + ls * (1 + rnd() % 4)) : (uint16_t)(0x80 * (1 + rnd() % 30) + 2 * (1 + rnd() % 30));
            w[0x80A8] = pc; w[0x80A9] = pc >> 8;
            uint16_t sc = (rnd() % 3) ? (uint16_t)(0x80 * (1 + rnd() % 30) + 2 * (1 + rnd() % 30)) : 0;
            o[0xDE] = sc; o[0xDF] = sc >> 8;
            static const uint8_t kept[] = { 0, 0x01, 0xC2, 0x44 };
            uint8_t k = kept[rnd() % 4];
            o[0xDC] = k; o[0xDD] = 0;
            if (sc) { w[0x1D000 + sc] = (rnd() & 1) ? k : kept[rnd() % 4]; w[0x1D001 + sc] = 0; }
        }
        if (!strncmp(h->name, "Enemy93", 7)) {
            /* the hits it got over so far (it speeds up after the first three) */
            o[0xBE] = rnd() % 5; o[0xBF] = 0;
        }
        if (!strcmp(h->name, "EnemyType0")) {
            /* the exit: blocked or not, the panels done or not, opened (its animation over or
             * not); the opening's count near its end; the first player on tile 1 pressing up below
             * the exit half the time; a flame on the exit; hidden objects in the list */
            static const uint16_t blocked[] = { 0, 0x8000, 0xFFFF, 0x0001 };
            uint16_t b = blocked[rnd() % 4], ps = (rnd() & 1) ? 0x8000 : (rnd() & 1) ? 0x7FFF : 0;
            w[0x5D70] = b; w[0x5D71] = b >> 8; w[0x5D94] = ps; w[0x5D95] = ps >> 8;
            uint16_t mv = (rnd() % 3 == 0) ? 0x8000 : 0;
            o[0xC0] = mv; o[0xC1] = mv >> 8;
            if (rnd() & 1) { o[0x0C] = 0xFF; o[0x0D] = 0x0F; }
            uint16_t cnt = (rnd() & 1) ? 0x3F : rnd() % 0x40, snd = (rnd() & 1) ? 0x8000 : 0;
            w[0x5DD8] = cnt; w[0x5DD9] = cnt >> 8; w[0x5DDA] = snd; w[0x5DDB] = snd >> 8;
            w[0x1A] = (w[0x1A] & 0xF0) | (rnd() % 8);
            if (rnd() & 1) w[0x1A] = (w[0x1A] & 0x0F) | ((rnd() & 1) ? 0x10 : 0x20);
            {
                /* the exit on the centre of its cell, a flame there half the time (TileMap) */
                uint16_t ec = o[0xA8] | o[0xA9] << 8;
                unsigned ox = w[0x5F01] | w[0x5F02] << 8, oy = w[0x5EFB] | w[0x5EFC] << 8;
                uint16_t cx = (uint16_t)((((ec & 0x7F) << 3) - ox + 8) & 0x1FF);
                uint16_t cy = (uint16_t)((((ec & 0xF80) >> 3) - oy + 7) & 0x1FF);
                o[0x10] = cx; o[0x11] = cx >> 8; o[0x18] = cy; o[0x19] = cy >> 8;
                if (rnd() & 1) { w[0x1C000 + ec] = 1; w[0x1C001 + ec] = 0; }
            }
            uint8_t *p1 = w + 0x8000;
            if (rnd() & 1) {
                p1[0xB4] = 1;
                if (rnd() & 1) p1[0x6F] |= 0x08;
                if (rnd() & 1) {
                    /* the player one cell below the exit (y + $10), at most 7 px into it */
                    uint16_t ex = o[0x10] | o[0x11] << 8, ey = o[0x18] | o[0x19] << 8;
                    uint16_t py = (uint16_t)(ey + 0x10 - rnd() % 8);
                    p1[0x10] = ex; p1[0x11] = ex >> 8; p1[0x18] = py; p1[0x19] = py >> 8;
                }
            }
            for (unsigned k = 1; k < 8; k++) if (rnd() % 3 == 0) {
                uint16_t q = w[0x2620 + 2 * k] | w[0x2621 + 2 * k] << 8;
                if (q < 0x8000 || q >= 0xFE00) break;
                w[q + 5] |= (rnd() & 1) ? 0xA0 : 0x80;
            }
        }
        if (!strcmp(h->name, "EnemyShotB2")) {
            /* a shot on the centre of its cell, the tile there a wall, tile $43 or floor; some of
             * the listed objects on the same cell, of telling kinds, hidden / hurt / away or not */
            uint16_t sc = o[0xA8] | o[0xA9] << 8;
            unsigned ox = w[0x5F01] | w[0x5F02] << 8, oy = w[0x5EFB] | w[0x5EFC] << 8;
            uint16_t cx = (uint16_t)((((sc & 0x7F) << 3) - ox + 8) & 0x1FF);
            uint16_t cy = (uint16_t)((((sc & 0xF80) >> 3) - oy + 7) & 0x1FF);
            o[0x10] = cx; o[0x11] = cx >> 8; o[0x18] = cy; o[0x19] = cy >> 8;
            static const uint16_t tiles[] = { 0, 0, 0, 0x40, 0x43, 0x80, 0xC2 };
            uint16_t t = tiles[rnd() % 7];
            w[0x1C000 + sc] = t; w[0x1C001 + sc] = t >> 8;
            static const uint16_t kinds[] = { 0x90, 0x98, 0x83, 0x92, 0xA4, 0xC0, 0xE9, 0x0100, 0x99, 0xB2, 0xA5, 0x1083 };
            for (unsigned k = 5; k < 16; k++) {
                uint16_t q = w[0x2620 + 2 * k] | w[0x2621 + 2 * k] << 8;
                if (q < 0x8000 || q >= 0xFE00) break;
                if (rnd() % 3 == 0) continue;
                uint8_t *e = w + q;
                e[0xA8] = sc; e[0xA9] = sc >> 8;
                uint16_t kd = kinds[rnd() % 12];
                e[0x7E] = kd; e[0x7F] = kd >> 8;
                e[5] = (rnd() % 4 == 0) ? 0x20 : 0;
                e[0xC1] = (rnd() % 4 == 0) ? 0x10 : 0;
                e[0xBF] = (rnd() % 4 == 0) ? 0x40 : 0;
            }
        }
        if (!strcmp(h->name, "EnemyStruck")) {
            /* the enemy in [$82]: a Shooter / Teleporter (stunned or a mount or busy, or not) or a
             * carrier (carrying or not) or another type; hit points from none to immune */
            static const uint8_t types[] = { 0x90, 0x98, 0xA4, 0xA6, 0x83, 0x92 };
            static const uint8_t hps[] = { 0, 1, 2, 3, 0x7F, 0xFF, 0x80, 0x81 };
            uint8_t *e = w + (w[0x82] | w[0x83] << 8);
            e[0x7E] = types[rnd() % 6]; e[0x7F] = (rnd() % 4) ? 0 : 1;
            e[0x43] = hps[rnd() % 8];
            static const uint16_t mounts[] = { 0, 0, 1, 0x8000, 0x4000 };
            uint16_t m = mounts[rnd() % 5];
            e[0xBE] = m; e[0xBF] = m >> 8;
            e[0xD0] = (rnd() & 1) ? 0 : rnd() & 0x1F;
            if (rnd() & 1) { e[0x50] = 0; e[0x51] = 0; }
        }
        /* the mini-bosses' frame takes the profiles of what it runs: the intro (now and then),
         * the bombs, the linger mark, the border, the hunt; then its move flags */
        int lifter = !strcmp(h->name, "EnemyLifter"), juggler = !strcmp(h->name, "EnemyJuggler");
        int boss = lifter || juggler;
        int intro = !strcmp(h->name, "EnemyIntroTick") || (boss && rnd() % 6 == 0);
        if (!strcmp(h->name, "EnemyWalkIn") || intro) {
            /* the intro's walk: started or not, each leg over or not, posed or not; the quarter
             * (0-4); the gate's cell solid or open; the enemy near the middle column, the cell
             * towards the middle open, solid or tile $C2; its own tile of code 9 or not */
            static const uint16_t legs[] = { 0, 1, 3, 7, 0x401, 0x603, 0xE07, 0x0001 | 0x0400 };
            uint16_t st = legs[rnd() % 8];
            w[0x5E4A] = st; w[0x5E4B] = st >> 8;
            w[0x5E4C] = rnd() % 5; w[0x5E4D] = 0;
            w[0x5E48] = 1; w[0x5E49] = 0;
            uint16_t gc = (uint16_t)(0x80 * (1 + rnd() % 30) + 2 * (1 + rnd() % 30));
            w[0x84A8] = gc; w[0x84A9] = gc >> 8;
            w[0x1C000 + gc] = (rnd() % 3) ? 0x00 : 0x80; w[0x1C001 + gc] = 0;
            uint16_t x = (uint16_t)(0x7E + rnd() % 8), y = (uint16_t)(0x80 + rnd() % 16);
            if (rnd() & 1) { o[0x10] = x; o[0x11] = x >> 8; o[0x18] = y; o[0x19] = y >> 8; }
            static const uint8_t side[] = { 0x00, 0x80, 0xC2, 0x81, 0x43 };
            w[0x1C000 + (uint16_t)(cell + 2)] = side[rnd() % 5]; w[0x1C001 + (uint16_t)(cell + 2)] = 0;
            w[0x1C000 + (uint16_t)(cell - 2)] = side[rnd() % 5]; w[0x1C001 + (uint16_t)(cell - 2)] = 0;
            static const uint8_t own[] = { 0x09, 0x49, 0x00, 0x0A };
            w[0x1C000 + cell] = own[rnd() % 4]; w[0x1C001 + cell] = 0;
            if (!strcmp(h->name, "EnemyIntroTick") && rnd() % 4 == 0) { w[0x5E48] = 0; w[0x5E49] = 0; }
        }
        if (boss && !intro) { w[0x5E48] = 0; w[0x5E49] = 0; }
        if (!strcmp(h->name, "EnemyThrowTick")) {
            /* throwing or not; the animation over or not; the player in the same row or column (or
             * on its cell) or elsewhere; the stage's border marked on the four lines; the object
             * slots all taken now and then; a y position near the sign change */
            static const uint16_t moves[] = { 0, 1, 0x8001, 0x0012, 0x8000, 0x1003 };
            uint16_t m = moves[rnd() % 6];
            o[0xC0] = m; o[0xC1] = m >> 8;
            uint16_t timer = (rnd() & 1) ? 0x0FFF : (uint16_t)(rnd() & 0x0FFF);
            o[0x0C] = timer; o[0x0D] = timer >> 8;
            o[0x66] = rnd() & 0x1E; o[0x67] = 0;
            o[0xBC] = rnd(); o[0xBD] = rnd();
            uint8_t *p1 = w + 0x8000;
            uint16_t pc;
            switch (rnd() % 4) {
            case 0: pc = cell; break;
            case 1: pc = (uint16_t)((cell & 0xFF80) | 2 * (1 + rnd() % 30)); break;
            case 2: pc = (uint16_t)((cell & 0x7E) | 0x80 * (1 + rnd() % 30)); break;
            default: pc = (uint16_t)(0x80 * (1 + rnd() % 30) + 2 * (1 + rnd() % 30)); break;
            }
            p1[0xA8] = pc; p1[0xA9] = pc >> 8;
            uint16_t ends[4] = { (uint16_t)(cell & 0x7E), (uint16_t)((cell & 0x7E) | 0xF80),
                                 (uint16_t)(cell & 0xFF80), (uint16_t)((cell & 0xFF80) | 0x3E) };
            for (int k = 0; k < 4; k++) { w[0x1D000 + ends[k]] = 0xC6; w[0x1D001 + ends[k]] = 0; }
            if (rnd() % 4 == 0)
                for (int k = 0; k < 27; k++) w[0x8500 + 0x100 * k + 1] |= 0x80;
            static const uint16_t ys[] = { 0x8008, 0x800F, 0x8010, 0x8011, 0x0040, 0x0090 };
            if (rnd() & 1) { uint16_t yy = ys[rnd() % 6]; o[0x18] = yy; o[0x19] = yy >> 8; }
        }
        if (!strcmp(h->name, "EnemyPickUp")) {
            /* a bomb slot in [$97] (bank $7F): its cell and graphics index somewhere in the map */
            uint16_t b = (uint16_t)(0x2000 + 0x100 * (rnd() % 40));
            w[0x97] = b; w[0x98] = b >> 8; w[0x99] = 0x7F;
            uint8_t *bm = w + 0x10000 + b;
            uint16_t bc = (rnd() & 1) ? cell : (uint16_t)(0x80 * (1 + rnd() % 30) + 2 * (1 + rnd() % 30));
            bm[0x0A] = bc; bm[0x0B] = bc >> 8;
            uint16_t gi = (uint16_t)(rnd() & 0x7FE);
            bm[0x02] = gi; bm[0x03] = gi >> 8;
            /* its four flame lists (+$10/$4C/$88/$C4, 6-byte entries, cell at +2): cells in the map */
            bm[0x07] = rnd() % 4;
            static const uint16_t lists[] = { 0x10, 0x4C, 0x88, 0xC4 };
            for (int l = 0; l < 4; l++) {
                int n = rnd() % 4;
                for (int k = 0; k < n; k++) {
                    uint8_t *en = bm + lists[l] + 6 * k;
                    uint16_t fc = (uint16_t)((bc + 2 * k) & 0x1FFE);
                    en[0] = 0; en[1] = 0; en[2] = fc; en[3] = fc >> 8;
                }
                bm[lists[l] + 6 * n] = 0xFF; bm[lists[l] + 6 * n + 1] = 0xFF;
            }
        }
        if (!strcmp(h->name, "EnemyPlayBombs") || juggler) {
            /* the worlds with a trick (and one without); the first player there or not; a few
             * bombs in the list, of the special thrower or not, held or going off now and then,
             * near the enemy and in line with the player, the first spawned object or neither;
             * fuses around 3, reaches of every length; the cell next to a bomb free or not */
            static const uint8_t worlds[] = { 0x10, 0x30, 0x40, 0x20, 0x10, 0x40 };
            w[0x1A] = (uint8_t)((w[0x1A] & 0x0F) | worlds[rnd() % 6]);
            uint8_t *p1 = w + 0x8000;
            if (rnd() % 4 == 0) p1[1] |= 0x08; else p1[1] &= (uint8_t)~0x08;
            unsigned n = rnd() % 5;
            for (unsigned k = 0; k < n; k++) {
                uint16_t b = (uint16_t)(0x2000 + 0x100 * (rnd() % 40));
                w[0x2960 + 2 * k] = b; w[0x2961 + 2 * k] = b >> 8;
                uint8_t *bm = w + 0x10000 + b;
                static const uint16_t states[] = { 0x8800, 0x8800, 0x8800, 0x8000, 0xC800, 0x9800, 0x8900 };
                uint16_t s = states[rnd() % 7];
                bm[0] = s; bm[1] = s >> 8;
                bm[4] = (uint8_t)(rnd() % 6);
                bm[7] = (uint8_t)((rnd() & 1) ? rnd() % 6 : rnd());
                uint16_t steps4[] = { 2, 0xFFFE, 0x80, 0xFF80 };
                uint16_t bc;
                switch (rnd() % 4) {
                case 0: bc = cell; break;
                case 1: bc = (uint16_t)(cell + steps4[rnd() % 4] * (1 + rnd() % 3)); break;
                default: bc = (uint16_t)(0x80 * (1 + rnd() % 30) + 2 * (1 + rnd() % 30)); break;
                }
                bm[0x0A] = bc; bm[0x0B] = bc >> 8;
                uint16_t gi = (uint16_t)(rnd() & 0x7FE);
                bm[0x02] = gi; bm[0x03] = gi >> 8;
                /* its four flame lists (+$10/$4C/$88/$C4, 6-byte entries, cell at +2): cells in the map */
                bm[0x07] = rnd() % 4;
                static const uint16_t lists[] = { 0x10, 0x4C, 0x88, 0xC4 };
                for (int l = 0; l < 4; l++) {
                    int n = rnd() % 4;
                    for (int k = 0; k < n; k++) {
                        uint8_t *en = bm + lists[l] + 6 * k;
                        uint16_t fc = (uint16_t)((bc + 2 * k) & 0x1FFE);
                        en[0] = 0; en[1] = 0; en[2] = fc; en[3] = fc >> 8;
                    }
                    bm[lists[l] + 6 * n] = 0xFF; bm[lists[l] + 6 * n + 1] = 0xFF;
                }
                uint16_t other = (uint16_t)(bc + steps4[rnd() % 4] * (1 + rnd() % 5));
                if (rnd() & 1) { p1[0xA8] = other; p1[0xA9] = other >> 8; }
                else { w[0x85A8] = other; w[0x85A9] = other >> 8; }
                uint16_t nx = (uint16_t)((bc + steps4[rnd() % 4]) & 0x1FFE);
                static const uint8_t near[] = { 0x00, 0x00, 0x80, 0x43, 0x01 };
                w[0x1C000 + nx] = near[rnd() % 5]; w[0x1C001 + nx] = 0;
            }
            w[0x2960 + 2 * n] = 0xFF; w[0x2961 + 2 * n] = 0xFF;
            if (rnd() % 4 == 0)
                for (int k = 0; k < 27; k++) w[0x8500 + 0x100 * k + 1] |= 0x80;
        }
        if (!strcmp(h->name, "EnemyLinger") || boss) {
            /* the cell it lingers on: the same as noted or not, the count near the limit, a mark
             * or none; hurt now and then */
            uint16_t lc = (rnd() % 3) ? cell : (uint16_t)((cell + 2) & 0x1FFE);
            w[0x5E24] = lc; w[0x5E25] = lc >> 8;
            static const uint16_t counts[] = { 0, 5, 0xBE, 0xBF, 0xC0, 0xC5, 0xFFFF };
            uint16_t n = counts[rnd() % 7];
            w[0x5E22] = n; w[0x5E23] = n >> 8;
            uint16_t m = (rnd() & 1) ? 0 : (uint16_t)(0x80 * (1 + rnd() % 30) + 2 * (1 + rnd() % 30));
            w[0x5E26] = m; w[0x5E27] = m >> 8;
            if (rnd() % 4 == 0) o[0xC1] |= 0x10; else o[0xC1] &= ~0x10;
        }
        if (!strcmp(h->name, "EnemyLookForBorder") || boss) {
            /* border tiles around it, its position off the cell's centre by up to 7 px; [$97] a
             * bomb slot */
            unsigned ox = w[0x5F01] | w[0x5F02] << 8, oy = w[0x5EFB] | w[0x5EFC] << 8;
            uint16_t cx = (uint16_t)((((cell & 0x7F) << 3) - ox + 8 + (int)(rnd() % 15) - 7) & 0x1FF);
            uint16_t cy = (uint16_t)((((cell & 0xF80) >> 3) - oy + 7 + (int)(rnd() % 15) - 7) & 0x1FF);
            o[0x10] = cx; o[0x11] = cx >> 8; o[0x18] = cy; o[0x19] = cy >> 8;
            static const int16_t around[] = { 0, 2, -2, 0x80, -0x80 };
            for (int k = 0; k < 5; k++) {
                uint16_t c2 = (uint16_t)((cell + around[k]) & 0x1FFE);
                if (rnd() % 3 == 0) { w[0x1C000 + c2] = 0xC6; w[0x1C001 + c2] = 0; }
            }
            uint16_t b = (uint16_t)(0x2000 + 0x100 * (rnd() % 40));
            w[0x97] = b; w[0x98] = b >> 8; w[0x99] = 0x7F;
        }
        if (!strcmp(h->name, "EnemyLiftContact") || lifter) {
            /* carrying (+$50 1) or busy now and then; a bomb tile on its cell; bombs of the list on
             * its cell or not, with low fuses, exploding / frozen or not liftable */
            static const uint8_t actions[] = { 0, 0, 0, 0, 1, 2 };
            o[0x50] = actions[rnd() % 6]; o[0x51] = 0;
            if (rnd() % 4 == 0) o[0xC1] |= 0x10; else o[0xC1] &= ~0x10;
            if (rnd() % 4) { w[0x1C000 + cell] = 0x43; w[0x1C001 + cell] = 0; }
            unsigned n = rnd() % 4;
            for (unsigned k = 0; k < n; k++) {
                uint16_t b = (uint16_t)(0x2000 + 0x100 * (rnd() % 40));
                w[0x2960 + 2 * k] = b; w[0x2961 + 2 * k] = b >> 8;
                uint8_t *bm = w + 0x10000 + b;
                uint16_t bc = (rnd() % 3) ? cell : (uint16_t)((cell + 2) & 0x1FFE);
                bm[0x0A] = bc; bm[0x0B] = bc >> 8;
                static const uint16_t states[] = { 0x8800, 0x8800, 0x8000, 0x9800, 0xC800, 0x8900 };
                uint16_t st = states[rnd() % 6];
                bm[0x00] = st; bm[0x01] = st >> 8;
                bm[0x04] = rnd() % 5;
                uint16_t gi = (uint16_t)(rnd() & 0x7FE);
                bm[0x02] = gi; bm[0x03] = gi >> 8;
                bm[0x07] = rnd() % 4;
                static const uint16_t lists[] = { 0x10, 0x4C, 0x88, 0xC4 };
                for (int l = 0; l < 4; l++) {
                    int m = rnd() % 4;
                    for (int j = 0; j < m; j++) {
                        uint8_t *en = bm + lists[l] + 6 * j;
                        uint16_t fc = (uint16_t)((bc + 2 * j) & 0x1FFE);
                        en[0] = 0; en[1] = 0; en[2] = fc; en[3] = fc >> 8;
                    }
                    bm[lists[l] + 6 * m] = 0xFF; bm[lists[l] + 6 * m + 1] = 0xFF;
                }
            }
            w[0x2960 + 2 * n] = 0xFF; w[0x2961 + 2 * n] = 0xFF;
        }
        if (!strcmp(h->name, "EnemyHuntStep") || boss) {
            /* the hunt: on its target cell or not, near the centre or not; the hunt's state
             * (cornered, fleeing, in a corridor) and the corridor's flags; the bomb countdown near 0
             * or to reload; bombs left or not, carrying or not; walls, bombs, flames and blast
             * marks around it; an item on its cell now and then */
            unsigned ox = w[0x5F01] | w[0x5F02] << 8, oy = w[0x5EFB] | w[0x5EFC] << 8;
            uint16_t cx = (uint16_t)((((cell & 0x7F) << 3) - ox + 8) & 0x1FF);
            uint16_t cy = (uint16_t)((((cell & 0xF80) >> 3) - oy + 7) & 0x1FF);
            if (rnd() % 3) { cx = (uint16_t)(cx + (int)(rnd() % 5) - 2); cy = (uint16_t)(cy + (int)(rnd() % 5) - 2); }
            o[0x10] = cx; o[0x11] = cx >> 8; o[0x18] = cy; o[0x19] = cy >> 8;
            static const uint16_t states[] = { 0, 0, 0x4000, 0x8000, 0xA000, 0x2000, 0x0123 };
            uint16_t st = states[rnd() % 7];
            w[0x5DAC] = st; w[0x5DAD] = st >> 8;
            w[0x5DCA] = rnd() % 4; w[0x5DCB] = (rnd() & 1) ? 0x80 : 0;
            w[0x5DC8] = 1 << (rnd() % 4); w[0x5DC9] = 0;
            static const uint16_t counts[] = { 0, 1, 2, 5, 0xFFFF, 0x8000 };
            uint16_t ec = counts[rnd() % 6];
            o[0xEC] = ec; o[0xED] = ec >> 8;
            o[0xEA] = (rnd() & 1) ? 1 : (uint8_t)(rnd() % 0x40); o[0xEB] = 0;
            o[0xF1] = rnd() % 3; o[0xF2] = rnd() % 6; o[0xF8] = rnd() % 3;
            if (rnd() % 4 == 0) { o[0x50] = 1; o[0x51] = 0; } else { o[0x50] = 0; o[0x51] = 0; }
            o[0x6C] = 1 << (rnd() % 4); o[0x6D] = 0;
            static const uint16_t around[] = { 0, 0, 0, 0x80, 0x43, 0x01, 0x0E, 0x40 };
            for (int dy = -3; dy <= 3; dy++)
                for (int dx = -3; dx <= 3; dx++) {
                    uint16_t c2 = (uint16_t)(cell + dy * 0x80 + dx * 2);
                    if (c2 >= 0x2000) continue;
                    if (rnd() % 3 == 0) { uint16_t t = around[rnd() % 8]; w[0x1C000 + c2] = t; w[0x1C001 + c2] = 0; }
                    if (rnd() % 3 == 0) { uint16_t b = (rnd() & 1) ? 0xFFFF : 0; w[0x18000 + c2] = b; w[0x18001 + c2] = b >> 8; }
                }
            for (unsigned k = 5; k < 16; k++) {
                uint16_t q = w[0x2620 + 2 * k] | w[0x2621 + 2 * k] << 8;
                if (q < 0x8000 || q >= 0xFE00) break;
                if (rnd() % 4) continue;
                uint8_t *e = w + q;
                e[0xA8] = cell; e[0xA9] = cell >> 8;
                e[0x7E] = (rnd() & 1) ? 0x29 : 0x00; e[0x7F] = (rnd() & 1) ? 1 : 0;
            }
            if (rnd() % 4 == 0)
                for (int k = 0; k < 40; k++) w[0x12001 + 0x100 * k] |= 0x80;
        }
        if (boss) {
            /* hurt (and over) or not, hunting or not */
            static const uint8_t moves[] = { 0x00, 0x80, 0x80, 0x10, 0x18, 0x90, 0x98 };
            o[0xC1] = moves[rnd() % 7];
            if (rnd() % 3) { o[0x50] = 0; o[0x51] = 0; }
        }
        if (sight) {
            /* the first player somewhere in the map: in the enemy's row or column band half the time */
            uint8_t *p1 = w + 0x8000;
            uint16_t pc;
            switch (rnd() % 3) {
            case 0: pc = (uint16_t)((cell & 0xFF80) | 2 * (1 + rnd() % 30)); p1[0x18] = o[0x18]; p1[0x19] = o[0x19]; break;
            case 1: pc = (uint16_t)((cell & 0x7E) | 0x80 * (1 + rnd() % 30)); p1[0x10] = o[0x10]; p1[0x11] = o[0x11]; break;
            default:
                /* a cell in another row and column whose pixel band still matches: the scan runs on
                 * past the player's cell, up to `range` cells (never more than 10 in the game: its
                 * callers use 4, 6, 8) - off the top or bottom of the map, where it reads the ROM
                 * mirror / the memory after the map, as the original does */
                pc = (uint16_t)(0x80 * (1 + rnd() % 30) + 2 * (1 + rnd() % 30));
                if (rnd() & 1) { p1[0x18] = o[0x18]; p1[0x19] = o[0x19]; }
                else { p1[0x10] = o[0x10]; p1[0x11] = o[0x11]; }
                break;
            }
            p1[0xA8] = pc; p1[0xA9] = pc >> 8;
            w[0x5D96] = 1 + rnd() % 10; w[0x5D97] = 0;
            w[0x5D98] = 0; w[0x5D99] = (rnd() & 1) ? 0x80 : 0;
        }
    } else if (!strcmp(h->name, "BombButton")) {
        /* the paths that reach a thrown bomb or a lifted one: a bomb on the player's cell, a
         * special move, a thrower */
        uint16_t pl = w[0x6A] | w[0x6B] << 8;
        uint8_t *o = w + pl;
        uint16_t cell = o[0xA8] | o[0xA9] << 8;
        switch (rnd() % 4) {
        case 1: {
            uint16_t p = 0x2000 + 0x100 * (rnd() % 40);
            uint8_t *b = w + 0x10000 + p;
            memset(b, 0, 0x100);
            b[1] = 0x80; b[4] = 3 + rnd() % 8; b[6] = (pl >> 8) & 0xF; b[7] = 1 + rnd() % 4;
            b[0xA] = cell; b[0xB] = cell >> 8;
            o[0x6E] |= 0x80; o[0x0E] &= ~0x04; o[0xB4] = 0x43; o[0xFE] = 1; o[0x50] = rnd() % 8;
            o[0x52] &= ~0x07; o[0x53] &= ~0x08;
            break; }
        case 2: o[0x6E] &= ~0x80; o[0x52] |= 4; break;
        case 3: o[0x6E] &= ~0x80; o[0x52] &= ~4; o[0xF5] = 2; break;
        default: break;
        }
    }
}

/* One forced call of hook `idx` on randomised inputs (inside the shadow check), then everything
 * put back as it was. */
static Snes s_fuzz_backup;
static void fuzz_call(Snes *s, int idx, int seed, int call)
{
    static const uint16_t pool[] = { 0, 1, 2, 4, 8, 0x10, 0x80, 0x100, 0x200, 0x400, 0x800, 0x1000,
                                     0x4000, 0x8000, 0xC000, 0xFFFF, 0x0FFF, 0x0043, 0x00C2, 0x0044 };
    const Hook *h = &g_hooks[idx];
    Cpu *c = &s->cpu;
    memcpy(&s_fuzz_backup, s, sizeof s_fuzz_backup);
    s_fuzz_backup.cpu.ctx = s;
    Snes *ps = g_snes; Cpu *pc_ = g_cpu; uint8_t *pr = g_ram;
    g_snes = s; g_cpu = c; g_ram = s->wram;
    s_rng = (unsigned)seed * 1000003u + (unsigned)call * 7919u + 12345u;
    snprintf(s_fuzz_tag, sizeof s_fuzz_tag, "seed %d call %d", seed, call);

    if (!g_fuzz.light) {
        /* [$6A]: one of the players, or an object of the list */
        uint16_t obj = 0x8000 + 0x100 * (rnd() % 4);
        if (rnd() % 4) {
            unsigned k = rnd() % 8;
            uint16_t cand = s->wram[0x2620 + 2 * k] | s->wram[0x2621 + 2 * k] << 8;
            if (cand >= 0x2000 && cand < 0xFE00) obj = cand;
        }
        s->wram[0x6A] = obj; s->wram[0x6B] = obj >> 8; s->wram[0x6C] = 0x7E;
        /* the object record: most words from a pool of telling values, cell fields in map range */
        for (unsigned off = 0; off < 0x100; off += 2) {
            if (rnd() % 3 == 0 && off != 0xA8 && off != 0xAA) continue;
            uint16_t v = (rnd() % 4 == 0) ? (rnd() & 0x1FFE) : pool[rnd() % (sizeof pool / sizeof *pool)];
            if (off == 0x6C || off == 0x6E) v &= 0x0F00 | (rnd() & 1 ? 0 : 0x80);
            if (off == 0xA8 || off == 0xAA || off == 0xDA || off == 0xDE || off == 0xA || off == 0x2) v = (0x300 + rnd() % 0x200) & 0x7FE;
            uint32_t a = 0x7E0000u + obj + off;
            s->wram[a & 0x1FFFF] = v; s->wram[(a + 1) & 0x1FFFF] = v >> 8;
        }
        /* scratch words and the usual pointers */
        for (unsigned a = 0x40; a < 0x60; a += 2) if (rnd() & 1) {
            uint16_t v = rnd() & 0x1FFE; s->wram[a] = v; s->wram[a + 1] = v >> 8;
        }
        s->wram[0x97] = 0x20; s->wram[0x98] = 0x26; s->wram[0x99] = 0x7E;
        s->wram[0x94] = 0; s->wram[0x95] = 0x30; s->wram[0x96] = 0x7E;
        s->wram[0x70] = 0; s->wram[0x71] = 0x30; s->wram[0x72] = 0x7E;
        s->wram[0x82] = obj; s->wram[0x83] = obj >> 8; s->wram[0x84] = 0x7E;
        s->wram[0x6D] = 0x20; s->wram[0x6E] = 0x26; s->wram[0x6F] = 0x7E;
    }
    fuzz_profile(s, h);
    for (int k = 0; k < g_fuzz.nset; k++) {
        uint32_t a = g_fuzz.set[k].offset;
        s->wram[a] = (uint8_t)g_fuzz.set[k].value;
        if (g_fuzz.set[k].word) s->wram[(a + 1) & 0x1FFFF] = g_fuzz.set[k].value >> 8;
    }
    /* call it as a JSL from the current pc, registers and flags random within the row's widths */
    uint16_t ret = c->pc - 1;
    uint8_t pbk = c->pb;
    c->e = 0; c->d = 0;
    c->p &= ~(FM | FX | FC | FV | FZ | FN);
    c->p |= (h->p_set & (FM | FX)) | ((rnd() & 1) ? FC : 0) | ((rnd() & 1) ? FV : 0)
          | ((rnd() & 1) ? FZ : 0) | ((rnd() & 1) ? FN : 0);
    c->a = rnd(); c->x = rnd() & 0x1FFE; c->y = rnd() & 0x1FFE;
    if (s_fuzz_x >= 0) c->x = (uint16_t)s_fuzz_x;
    Push8(pbk); Push8(ret >> 8); Push8(ret);
    c->pb = h->addr >> 16; c->pc = h->addr & 0xFFFF;
    dispatch_inner(s);
    s_fuzz_tag[0] = 0;
    g_snes = ps; g_cpu = pc_; g_ram = pr;
    memcpy(s, &s_fuzz_backup, sizeof *s);
    s->cpu.ctx = s;
}

int hook_fuzz_finished(void)
{
    return g_fuzz.names && g_fuzz_done_calls >= (long)g_fuzz.seeds * g_fuzz.calls;
}

/* Called before each hook dispatch of the replay (not of a forced call or a nested one). */
static void fuzz_maybe(Snes *s)
{
    static long cnt;
    long start = g_fuzz.start ? g_fuzz.start : 3000, every = g_fuzz.every ? g_fuzz.every : 25;
    if (!g_hook_check || g_fuzz_frame < start || hook_fuzz_finished()) return;
    if (++cnt % every) return;
    long n = g_fuzz_done_calls++;
    int seed = (int)(n / g_fuzz.calls) + 1, call = (int)(n % g_fuzz.calls);
    if (g_fuzz.only_seed > 0 && (seed != g_fuzz.only_seed || call != g_fuzz.only_call)) return;
    int idx = fuzz_pick(call);
    if (idx >= 0) fuzz_call(s, idx, seed, call);
}

static int dispatch_inner(Snes *s)
{
    Cpu *c = &s->cpu;
    uint32_t pc = (uint32_t)c->pb << 16 | c->pc;
    if (!s_at[pc & 0xFFFF]) return 0;
    int i = -1;
    for (int e = s_head[pc & 0xFFFF]; e >= 0; e = s_ent[e].next)
        if (s_ent[e].addr == pc) { i = s_ent[e].idx; break; }
    if (i < 0) return 0;
    const Hook *h = &g_hooks[i];
    if ((c->e && !(h->ignore & EMU_OK)) || c->d || (c->p & h->p_clear) || (~c->p & h->p_set)) {
        g_hook_fallbacks[i]++;
        return 0;
    }
    if (g_fuzz.names && !s_depth && !s_fuzz_tag[0]) fuzz_maybe(s);
    Snes *ps = g_snes; Cpu *pc_ = g_cpu; uint8_t *pr = g_ram;
    g_snes = s; g_cpu = c; g_ram = s->wram;
    g_hook_calls[i]++;
    g_last_hook = i;
    g_entry_pc = pc;
    if (h->ignore & NO_SHADOW) h->fn();
    else if (g_hook_check && !s_depth) check_call(s, i);
    else { s_depth++; h->fn(); s_depth--; }
    g_snes = ps; g_cpu = pc_; g_ram = pr;
    return 1;
}

/* Strict mode (hybrid -X): every instruction the interpreter runs on the strict machine that
 * is not part of an NMI wait loop is counted, grouped into runs (a run starts when interpreting
 * resumes after a hook, a wait loop or a CallLong; its key is the first PC). */
static Snes *s_strict;
static int s_strict_abort;
static int s_in_run;
static uint32_t s_run_start;
#define STRICT_MAX 8192
static struct { uint32_t pc; long runs, insns; } s_st[STRICT_MAX];
static int s_nst;
static long s_st_total, s_st_lost;
/* Interpreted code that is not a frame wait but is allowed (explicit list, [lo, hi]). */
static const struct { uint32_t lo, hi; } s_st_allow[] = { { 0, 0 } };

void hook_strict_run_break(void) { s_in_run = 0; }

static void strict_note(Snes *s)
{
    uint32_t pc = (uint32_t)s->cpu.pb << 16 | s->cpu.pc;
    if (s->wait_at[pc & 0xFFFF] && snes_wait_point(s, pc)) { s_in_run = 0; return; }
    for (unsigned i = 0; i < sizeof s_st_allow / sizeof *s_st_allow; i++)
        if (s_st_allow[i].hi && pc >= s_st_allow[i].lo && pc <= s_st_allow[i].hi) { s_in_run = 0; return; }
    if (s_strict_abort) {
        printf("strict: interpreted instruction at %06X (run started at %06X)\n", pc, s_in_run ? s_run_start : pc);
        fflush(stdout);
        exit(3);
    }
    if (!s_in_run) { s_in_run = 1; s_run_start = pc; }
    int i;
    for (i = 0; i < s_nst; i++) if (s_st[i].pc == s_run_start) break;
    if (i == s_nst) {
        if (s_nst == STRICT_MAX) { s_st_lost++; return; }
        s_st[s_nst].pc = s_run_start; s_st[s_nst].runs = s_st[s_nst].insns = 0;
        s_nst++;
    }
    if (s_in_run == 1) s_st[i].runs++;
    s_in_run = 2;
    s_st[i].insns++;
    s_st_total++;
}

static int dispatch(Snes *s)
{
    int r = dispatch_inner(s);
    if (s == s_strict) {
        if (r) s_in_run = 0;
        else strict_note(s);
    }
    return r;
}

int hook_exec(Snes *s)
{
    if (s->cpu.nmi || s->cpu.wai || s->cpu.stp) return 0;
    /* wait-loop points go through snes_step (frame-step NMI bookkeeping) */
    if (s->wait_at[s->cpu.pc]) return 0;
    return dispatch(s);
}

void hook_strict(Snes *s, int abort_on_first)
{
    s_strict = s;
    s_strict_abort = abort_on_first;
}

static int st_cmp(const void *a, const void *b)
{
    long x = ((const __typeof__(s_st[0]) *)a)->insns, y = ((const __typeof__(s_st[0]) *)b)->insns;
    return x < y ? 1 : x > y ? -1 : 0;
}

void hook_strict_report(void)
{
    if (!s_strict) return;
    qsort(s_st, s_nst, sizeof s_st[0], st_cmp);
    printf("strict: %ld interpreted instructions outside wait loops, %d routine entries%s\n", s_st_total, s_nst,
           s_st_lost ? " (table full, some lost)" : "");
    printf("  entry       runs    instructions\n");
    for (int i = 0; i < s_nst; i++) {
        const char *name = "";
        for (int k = 0; k < g_nhooks; k++)
            if (g_hooks[k].addr == s_st[i].pc) { name = g_hooks[k].name; break; }
        printf("  %06X %9ld %15ld  %s\n", s_st[i].pc, s_st[i].runs, s_st[i].insns, name);
    }
}

void hook_install(Snes *s, const uint8_t *enable)
{
    if (!s_enabled) {
        s_enabled = calloc(g_nhooks, 1);
        g_hook_calls = calloc(g_nhooks, sizeof *g_hook_calls);
        g_hook_fallbacks = calloc(g_nhooks, sizeof *g_hook_fallbacks);
    }
    if (!s_ent) for (int i = 0; i < 0x10000; i++) s_head[i] = s_tail[i] = -1;
    s_nent = 0;
    for (int i = 0; i < 0x10000; i++) s_head[i] = s_tail[i] = -1;
    for (int i = 0; i < g_nhooks; i++) {
        s_enabled[i] = enable ? enable[i] : 1;
        if (!s_enabled[i]) continue;
        int n = g_hooks[i].n ? g_hooks[i].n : 1;
        for (int k = 0; k < n; k++) {
            uint32_t a = g_hooks[i].addr + (uint32_t)k * g_hooks[i].stride;
            s_at[a & 0xFFFF] = 1;
            if (s_nent == s_cap_ent) {
                s_cap_ent = s_cap_ent ? 2 * s_cap_ent : 1024;
                s_ent = realloc(s_ent, (size_t)s_cap_ent * sizeof *s_ent);
            }
            s_ent[s_nent].addr = a; s_ent[s_nent].idx = i; s_ent[s_nent].next = -1;
            int t = s_tail[a & 0xFFFF];
            if (t < 0) s_head[a & 0xFFFF] = s_nent; else s_ent[t].next = s_nent;
            s_tail[a & 0xFFFF] = s_nent;
            s_nent++;
        }
    }
    s->hook = dispatch;
}
