/* Hook dispatcher and the API the native routines use (see hook.h). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hook.h"
#include "dead_scratch.inc"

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

/* A native hook that calls the interpreter (CallLongC) and never gets its return: a run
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

static int is_plain_type(const char *name);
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
    uint32_t trail[16] = { 0 };                /* where it was before it ran off the code */
    int lost = 0;
    do {
        if (!lost && r->pb < 0xC0) lost = 1;
        if (!lost) trail[steps & 15] = (uint32_t)r->pb << 16 | r->pc;
        snes_step(&s_shadow);
    } while (!(r->pc == n->pc && r->pb == n->pb && r->sp == n->sp) && ++steps < 10000000);
    if (steps >= 10000000) {
        report(h, "interpreter never reached native exit pc", r->pc, n->pc);
        for (int k = 0; k < 16; k++) printf("  trail %06X%s\n", trail[k], lost ? " (ran off)" : "");
        return;
    }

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
        /* almost everything is the same: pass over it a block at a time, and look up only what differs */
        if (!(a & 0xFF) && !memcmp(s->wram + a, s_shadow.wram + a, 0x100)) { a += 0xFF; continue; }
        if (s->wram[a] == s_shadow.wram[a]) continue;
        if (a >= 0x100 && a <= n->sp) continue;   /* dead stack */
        /* dead scratch (dead_scratch.h); $46 is some modules' temporary, but the enemies' LastCellTested */
        if (dead_scratch(a) && !((a & ~1u) == 0x46 && is_plain_type(h->name))) continue;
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
    int part = !strncmp(h->name, "SunSpark", 8) || !strncmp(h->name, "SunGlow", 7) || !strncmp(h->name, "SunFlare", 8) || !strncmp(h->name, "SunFlash", 8) ||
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

/* The scene tasks of the CC bank that draw their record's animation. */
static int is_scene_task(const char *name)
{
    static const char *const prefixes[] = { "StageStart", "StageRestart", "StoryMap", "SceneFade", "Password", "BattleMenu", "Continue", "Choice", "Tie", "Results", "Tally",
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
           !strncmp(n, "Final", 5) || !strncmp(n, "Bouncer", 7) || !strncmp(n, "TouchMarker", 11);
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
    /* (only the body keeps a state there: in the others these are the priority and a link) */
    v = saved[rnd() % 4]; if (s_fuzz_x == 0x1000) { r[3] = v; r[4] = v >> 8; r[5] = 0xCC; }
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

static void put16(uint8_t *p, unsigned at, unsigned v) { p[at] = v; p[at + 1] = v >> 8; }

/* A bomb of the list on `cell`: ticking (or going off, frozen), its flame lists inside the map. */
static uint16_t fuzz_put_bomb(uint8_t *w, unsigned listed, uint16_t cell)
{
    static const uint16_t states[] = { 0x8000, 0x8001, 0x8004, 0x8800, 0xC000, 0x9000 };
    static const uint16_t lists[] = { 0x10, 0x4C, 0x88, 0xC4 };
    uint16_t b = (uint16_t)(0x2000 + 0x100 * (rnd() % 8 + 8 * listed));
    uint8_t *bm = w + 0x10000 + b;
    put16(w, 0x2960 + 2 * listed, b);
    put16(w, 0x2962 + 2 * listed, 0xFFFF);
    put16(bm, 0, states[rnd() % 6]);
    put16(bm, 2, rnd() & 0x7FE);
    put16(bm, 4, rnd() % 8);
    bm[6] = rnd() % 4; bm[7] = rnd() % 4;
    put16(bm, 0xA, cell);
    for (int l = 0; l < 4; l++) {
        int n = rnd() % 4;
        for (int k = 0; k < n; k++) { put16(bm, lists[l] + 6 * k, 0); put16(bm, lists[l] + 6 * k + 2, (cell + 2 * k) & 0xFFE); }
        put16(bm, lists[l] + 6 * n, 0xFFFF);
    }
    return b;
}

/* The enemy types that report nothing (Enemy::update_plain): each in the states its frame tests. */
static int is_plain_type(const char *n)
{
    static const char *const names[] = { "Enemy90", "Enemy91", "Enemy95", "Enemy96", "Enemy98", "Enemy99",
        "Enemy9A", "Enemy9C", "Enemy9D", "Enemy9E", "Enemy9F", "EnemyA2", "EnemyA3", "EnemyA9",
        "EnemyAA", "EnemyAB", "EnemyAC", "EnemyAD", "EnemyAE", "EnemyAF", "EnemyB0", "EnemyB1" };
    for (unsigned k = 0; k < sizeof names / sizeof *names; k++) if (!strcmp(n, names[k])) return 1;
    return 0;
}
static uint16_t fuzz_cell(void) { return (uint16_t)(0x80 * (4 + rnd() % 24) + 2 * (4 + rnd() % 24)); }
/* An object at the centre of `cell`, or up to `off` pixels from it. */
static void fuzz_put_at(uint8_t *w, uint8_t *o, uint16_t cell, int off)
{
    unsigned ox = w[0x5F01] | w[0x5F02] << 8, oy = w[0x5EFB] | w[0x5EFC] << 8;
    put16(o, 0xA8, cell);
    put16(o, 0x10, (((cell & 0x7F) << 3) - ox + 8 + rnd() % (2 * off + 1) - off) & 0x1FF);
    put16(o, 0x18, (((cell & 0xF80) >> 3) - oy + 7 + rnd() % (2 * off + 1) - off) & 0x1FF);
}
/* A lane of `item` from `cell` along `step`, `n` cells long; the cells round the lane hold `other`. */
static void fuzz_lane(uint8_t *w, uint16_t cell, uint16_t step, int n, uint16_t item, uint16_t other)
{
    static const uint16_t steps[] = { 2, 0xFFFE, 0x80, 0xFF80 };
    for (int k = 0; k <= n + 1; k++) {
        uint16_t c = (uint16_t)(cell + k * step) & 0x1FFE;
        for (int d = 0; d < 4; d++) {
            uint16_t c2 = (uint16_t)(c + steps[d]) & 0x1FFE;
            put16(w, 0x1C000 + c2, other); put16(w, 0x1D000 + c2, other);
        }
    }
    for (int k = 0; k <= n; k++) {
        uint16_t c = (uint16_t)(cell + k * step) & 0x1FFE;
        put16(w, 0x1C000 + c, item); put16(w, 0x1D000 + c, item);
    }
}
/* The mounts and the rider ($90 / $98 / $99). */
static void fuzz_profile_world3(uint8_t *w, unsigned type, uint8_t *o, uint16_t cell)
{
    static const uint16_t steps[] = { 2, 0xFFFE, 0x80, 0xFF80 };
    static const uint16_t mounts[] = { 0, 0, 0, 1, 0x8000, 0x8000, 0xC000, 0xC001 };
    static const uint16_t busy[] = { 0, 0, 0, 1, 3, 7, 0x80 };
    static const uint16_t tiles[] = { 0, 0, 0, 0x80, 0x43, 1, 0xC2, 0x40 };
    uint8_t *p1 = w + 0x8000;
    put16(o, 0x04, rnd() % 4 ? 0 : 0x2020);
    put16(o, 0xBE, mounts[rnd() % 8]);
    put16(o, 0xD0, busy[rnd() % 7]);
    put16(o, 0xDE, 0x3C + rnd() % 8);
    put16(o, 0xC2, 2 << (rnd() % 4));
    if (rnd() & 1) put16(w, 0x1C000 + cell, tiles[rnd() % 8]);
    if (type == 0x98) {
        static const uint16_t walked[] = { 0, 0x1BE, 0x1BF, 0x1C0 }, away[] = { 0, 0xBE, 0xBF, 0xC0 };
        static const uint16_t phase[] = { 0, 0, 1, 3, 3, 7, 0xF, 0x80 };
        put16(o, 0xD0, phase[rnd() % 8]);
        put16(o, 0xBC, walked[rnd() % 4]); put16(o, 0xBA, away[rnd() % 4]);
        for (unsigned i = 0; i < 0x80; i++) {
            uint16_t c = fuzz_cell();
            put16(w, 0x1E100 + 2 * i, c);
            put16(w, 0x1E000 + c, (rnd() % 3) ? 0 : 0x80);
        }
        put16(w, 0x400, rnd());
        for (unsigned k = 8; k < 0x20; k += 2) put16(w, 0x2620 + k, 0x8400);
        put16(w, 0x2640, 0xFFFF);
        for (unsigned k = 8; k < 0x20; k += 2) if (rnd() % 3 == 0) put16(w, 0x26A0 + k, w[0x1E100 + k] | w[0x1E101 + k] << 8);
    }
    if (type == 0x99) {
        static const uint16_t flight[] = { 0, 0, 0x80, 0x80, 0xC0, 0xC0, 0x1C0 };
        put16(o, 0xD0, flight[rnd() % 7]);
        put16(o, 0xC2, rnd() % 5);
        put16(o, 0xC4, rnd() & 1 ? cell : cell + 2 * steps[rnd() % 4]);
        put16(o, 0x14, rnd() % 3); put16(o, 0x1C, rnd() % 3);
        for (unsigned a = 0x24; a < 0x40; a += 2) if (a != 0x2A && rnd() % 3) put16(o, a, (a & 2) ? rnd() : rnd() % 3);
        for (int d = 0; d < 4; d++) put16(w, 0x1C000 + ((cell + 2 * steps[d]) & 0xFFE), rnd() & 1 ? 0x80 : 0);
    }
    /* the player: free to ride or not, on the cell or not, in line up to 11 cells away */
    put16(p1, 0x60, rnd() % 3 ? 0 : 0x8000);
    put16(p1, 0x52, rnd() % 3 ? 0 : rnd() % 8);
    put16(p1, 0x50, rnd() % 6);
    put16(p1, 0x5E, 2 << (rnd() % 4));
    uint16_t step = steps[rnd() % 4], n = rnd() % 12;
    if (rnd() & 1) n = 0;
    else if (rnd() & 1) for (int k = 1; k <= n; k++) put16(w, 0x1C000 + ((cell + k * step) & 0xFFE), 0);
    fuzz_put_at(w, p1, (uint16_t)(cell + step * n) & 0xFFE, 9);
}
/* The machines ($9A-$9F, $A2, $A3). */
static void fuzz_profile_gadget(uint8_t *w, unsigned type, uint8_t *o, uint16_t cell)
{
    static const uint16_t steps[] = { 2, 0xFFFE, 0x80, 0xFF80 };
    uint8_t *p1 = w + 0x8000;
    unsigned way = rnd() % 4, len = 1 + rnd() % 3;
    fuzz_put_at(w, o, cell, rnd() % 6);
    put16(o, 0x14, 0); put16(o, 0x16, rnd()); put16(o, 0x1C, 0); put16(o, 0x1E, rnd());
    put16(p1, 0x60, rnd() % 3 ? 0 : rnd() % 2 ? 0x8000 : 1);
    put16(p1, 0x52, rnd() % 3 ? 0 : rnd() % 8);
    put16(p1, 0x02, rnd() % 3 ? 0 : 0x8000);
    put16(o, 0x46, rnd() % 3); put16(o, 0x48, rnd() & 0xFF00);
    put16(o, 0x6C, 1 << way); put16(o, 0x4A, steps[way]);
    fuzz_put_at(w, p1, rnd() & 1 ? cell : (uint16_t)(cell + steps[rnd() & 1 ? way : rnd() % 4]) & 0xFFE, 9);
    put16(p1, 0x6E, rnd() & 0xF0F);
    if (type == 0x9A) {
        static const uint16_t st[] = { 0, 0x8000, 0x8001, 0x8001, 0x8009, 0x8009, 0x8009, 0x8003, 0x800B };
        uint16_t kind = rnd() & 1 ? 0x9A : 0x9B, track = rnd() % 5 ? (kind == 0x9A ? 0xEC : 0xED) : 0;
        put16(o, 0x7E, kind);
        put16(o, 0xC0, st[rnd() % 9]);
        put16(o, 0xC2, rnd() % 3); put16(o, 0xC4, rnd() % 4); put16(o, 0xC6, steps[way]); put16(o, 0xCA, rnd() % 4);
        for (int d = 0; d < 4; d++) put16(w, 0x1D000 + ((cell + steps[d]) & 0xFFE), rnd() & 1 ? track : 0);
        put16(w, 0x1C000 + cell, rnd() & 1 ? 0x66 : 0);
        put16(o, 0x0A, rnd() % 16);
    }
    if (type == 0x9C || type == 0x9D) {
        static const uint16_t st[] = { 0, 0x8000, 0x8001, 0x8001, 0x8011, 0x8831, 0x8071, 0x8031, 0x0830 };
        static const uint16_t block[] = { 0, 0, 0xC000, 0xC000, 0xC001 };
        if (rnd() & 1) put16(o, 0x7E, type + 0x40);
        put16(o, 0xC0, type == 0x9C ? st[rnd() % 9] : block[rnd() % 5]);
        put16(o, 0xC2, rnd() % 3);
        put16(o, 0x4C, rnd() & 1 ? cell : (uint16_t)(cell + steps[way]));
        fuzz_lane(w, cell, steps[way], len, type == 0x9C ? 0x80 : 0x4D, 0);
        put16(w, 0x5D76, 0x4D);
        put16(p1, 0xB4, rnd() & 1 ? 0x4D : 0);
        put16(p1, 0x28, 0);
    }
    if (type == 0x9E) {
        static const uint16_t st[] = { 0, 0, 1, 1, 3 };
        put16(o, 0xC0, st[rnd() % 5]);
        put16(o, 0xC2, rnd() & 1 ? cell : cell - 0x180);
    }
    if (type == 0x9F) {
        static const uint16_t st[] = { 0, 0, 0, 1, 0x8000 };
        uint16_t below = cell + 0x80;
        put16(w, 0x5D5C, st[rnd() % 5]);
        put16(o, 0x50, rnd() % 3 * 2);
        put16(w, 0x2960, 0xFFFF);
        for (unsigned n = rnd() % 4, k = 0; k < n; k++) fuzz_put_bomb(w, k, rnd() & 1 ? below : fuzz_cell());
        put16(w, 0x1C000 + below, rnd() % 4 ? 0x43 : 0);
    }
    if (type == 0xA2) {
        static const uint16_t st[] = { 0, 0, 0x8000, 0x8000, 0x8001, 0x8001, 0x8003, 0x8003 };
        uint16_t next = cell + steps[way];
        put16(o, 0xC0, st[rnd() % 8]);
        put16(o, 0xC2, way); put16(o, 0xC4, steps[way]);
        put16(o, 0xC6, rnd() & 1 ? cell : next); put16(o, 0xC8, cell - steps[way]);
        put16(o, 0xCA, rnd() & 1 ? 0xD3 : 0);
        put16(w, 0x1C000 + next, rnd() & 1 ? 0xD3 : 0);
    }
    if (type == 0xA3) {
        uint16_t b = fuzz_put_bomb(w, 0, fuzz_cell());
        put16(o, 0xC4, b); put16(o, 0xC6, rnd() % 4); put16(o, 0xC8, rnd() % 4);
    }
}
/* The bombs on the move ($A9, $AF-$B1). */
static void fuzz_profile_carried(uint8_t *w, unsigned type, uint8_t *o, uint16_t cell)
{
    static const uint16_t steps[] = { 0xFF80, 2, 0x80, 0xFFFE };
    static const uint16_t tiles[] = { 0, 0, 0, 0, 0, 1, 0x44, 0x43, 0x80 };
    static const uint16_t modes[] = { 0, 0, 0x4000, 0x8000 };
    uint8_t *p1 = w + 0x8000;
    unsigned way = rnd() % 4;
    static const uint16_t stages[] = { 0, 6, 0x10, 0x13, 0x25 };
    uint16_t b = fuzz_put_bomb(w, 0, fuzz_cell()), mode = modes[rnd() % 4];
    uint8_t *bm = w + 0x10000 + b;
    bm[7] = 1 + rnd() % 4;
    bm[6] = (rnd() & 1) ? 1 + rnd() % 2 : 0x80;
    put16(w, 0xB9, mode);
    put16(w, 0x1A, stages[rnd() % 5]);
    put16(w, 0x32, rnd());
    put16(w, 0x2FF0, rnd() & 1 ? cell : fuzz_cell()); put16(w, 0x2FF4, 0xFFFF);
    fuzz_put_at(w, o, cell, rnd() % 4);
    put16(o, type == 0xA9 ? 0xC4 : 0xBC, b);
    put16(o, 0x4A, steps[way]);
    put16(o, 0x6C, (uint16_t[]){ 8, 1, 4, 2 }[way]);
    put16(o, 0x4C, rnd() % 4 ? cell : (uint16_t)(cell + steps[way]));
    put16(w, 0x1C000 + cell, tiles[rnd() % 9]);
    p1[0xF2] = 1 + rnd() % 8;
    if (type == 0xA9) {
        static const uint16_t magnet[] = { 0xE0, 0xE1, 0xD2, 0xD5 };
        static const uint16_t st[] = { 0, 0, 0, 1, 0x8001, 0x8001, 0xC001 };
        if (rnd() & 1) put16(o, 0x7E, 0xE9);
        put16(o, 0xC0, st[rnd() % 7]);
        put16(o, 0xD0, rnd() % 4); put16(o, 0xD2, rnd() % 7);
        for (int d = 0; d < 4; d++) {
            int n = 1 + rnd() % 5;
            for (int k = 1; k < n; k++) put16(w, 0x1C000 + ((cell + k * steps[d]) & 0xFFE), rnd() % 8 ? 0 : 0x43);
            uint16_t at = (uint16_t)(cell + n * steps[d]) & 0xFFE;
            put16(w, 0x1C000 + at, rnd() % 3 ? magnet[d] : 0x80);
            put16(w, 0x5828 + 0x40 * d, rnd() % 3 == 0);
            put16(w, 0x582A + 0x40 * d, rnd() % 5 ? at : 0);
        }
        return;
    }
    for (int d = 0; d < 4; d++) if (rnd() & 1) put16(w, 0x1C000 + ((cell + steps[d]) & 0xFFE), tiles[rnd() % 9]);
    if (type == 0xB1) {
        uint32_t table = PeekLong24(0xC5C0B6u), path = PeekLong24(table + 4 * (1u << (rnd() % 4)));
        unsigned entry = rnd() % 8;
        while (entry && PeekLong16(path) != 0xFFFF) { path += 6; entry--; }
        if (rnd() % 3 == 0) while (PeekLong16(path) != 0xFFFF) path += 6;
        put16(o, 0xAC, path); o[0xAE] = path >> 16;
        put16(o, 0xC0, rnd() % 4 == 0);
        if (rnd() % 8 == 0) put16(o, 0xBC, 0);
        o[1] |= 0x80;
        /* how it bounces off a player with a bomb up: the kind, the distance and the direction */
        o[0x42] = (uint8_t[]){ 0, 0, 2, 8 }[rnd() % 4]; put16(o, 0x48, rnd() % 6); put16(o, 0x5E, 2 << rnd() % 4);
        fuzz_put_at(w, p1, rnd() % 3 ? fuzz_cell() : cell, 5);
        /* a stage has graphics on every cell: a stunned player is pushed on until it finds some */
        for (unsigned a = 0x1A000; a < 0x1A800; a += 2) if (!((w[a] | w[a + 1] << 8) & 0x3FF)) put16(w, a, 0x1808);
    }
}
static void fuzz_profile_plain_type(uint8_t *w, const char *name, uint8_t *o, uint16_t cell)
{
    static const uint16_t steps[] = { 2, 0xFFFE, 0x80, 0xFF80 };
    static const uint16_t moves[] = { 0, 0, 0x8000, 0x8000, 0x1000, 0x1800, 0x9000, 0x9800, 0xC000 };
    static const uint16_t tiles[] = { 0, 0, 0, 0, 0x43, 0x80, 0xC2, 0x01, 0x40 };
    uint8_t *p1 = w + 0x8000, *tile = w + 0x1C000, *floor = w + 0x1D000;
    unsigned type = strtoul(name + 5, 0, 16);
    put16(o, 0x7E, type);
    put16(o, 0xC0, moves[rnd() % 9]);
    put16(o, 0x4E, rnd() % 3);
    put16(o, 0x0C, (rnd() & 1) ? 0x0FFF : rnd() & 0xFFF);
    if (rnd() & 1) put16(o, 0x68, 0);
    p1[1] = (rnd() % 5) ? p1[1] & ~0x08 : p1[1] | 0x08;
    for (int k = 0; k < 4; k++) if (rnd() % 3 == 0) put16(tile, (cell + steps[k]) & 0xFFE, tiles[rnd() % 9]);
    /* the player on its cell, up to 5 cells away in line, or anywhere */
    uint16_t away = steps[rnd() % 4];
    uint16_t pc = rnd() % 4 ? (uint16_t)(cell + away * (rnd() % 6)) & 0xFFE
                            : (uint16_t)(0x80 * (1 + rnd() % 30) + 2 * (1 + rnd() % 30));
    if (type >= 0xAA && type <= 0xAE) return;
    if (rnd() % 4) {
        /* standing at its cell's centre at a walker's speed, nothing busy: where the types decide */
        fuzz_put_at(w, o, cell, 1);
        for (unsigned a = 0x14; a < 0x20; a += 2) if (a != 0x18 && a != 0x1A) put16(o, a, 0);
        put16(o, 0x46, rnd() % 2); put16(o, 0x48, 0x8000);
        put16(o, 0xC0, rnd() & 1 ? 0 : 0x8000);
        put16(tile, cell, type == 0x95 && (rnd() & 1) ? 0x43 : 0);
    }
    if (type == 0x91 || type == 0xB0) o[0xD0] = (rnd() & 1) ? o[0xD0] | 0x80 : o[0xD0] & ~0x80;
    if (type == 0x90 || type == 0x98 || type == 0x99) { fuzz_profile_world3(w, type, o, cell); return; }
    if ((type >= 0x9A && type <= 0x9F) || type == 0xA2 || type == 0xA3) { fuzz_profile_gadget(w, type, o, cell); return; }
    if (type >= 0xA9) { fuzz_profile_carried(w, type, o, cell); return; }
    if (type == 0x96 || type == 0x91) put16(p1, 0xA8, pc);
    if (type == 0x91) {
        /* the attack running, struck or not; the struck cell and what it held */
        put16(o, 0xBE, rnd() % 4);
        o[0xBB] = rnd() % 8;
        uint16_t struck = rnd() % 3 ? (uint16_t)(0x80 * (1 + rnd() % 30) + 2 * (1 + rnd() % 30)) : 0;
        put16(o, 0xEE, struck);
        put16(o, 0xEC, tiles[4 + rnd() % 5]);
        put16(floor, struck, tiles[rnd() % 9]);
        put16(w, 0x2960, 0xFFFF);
        if (rnd() & 1) fuzz_put_bomb(w, 0, (rnd() & 1) ? struck : cell);
    }
    if (type == 0x95) {
        /* bombs around it, on its cell, or none; the way between free or not */
        unsigned n = rnd() % 4;
        put16(w, 0x2960, 0xFFFF);
        for (unsigned k = 0; k < n; k++) {
            uint16_t bc = (rnd() % 4 == 0) ? cell : (uint16_t)(cell + steps[rnd() % 4] * (1 + rnd() % 6)) & 0xFFE;
            uint16_t b = fuzz_put_bomb(w, k, bc);
            w[0x10006 + b] = (rnd() & 1) ? 0x80 : rnd() % 8;
        }
        p1[0xF5] = (uint8_t[]){ 0, 3, 6, 2 }[rnd() % 4];
        p1[0xF8] = rnd() % 3;
    }
}

/* blocks.cpp: records in all their states on a few cells, with bombs, items, hidden objects and
 * standing objects on the same cells; the regrowth's lists; the arena about to close or closing. */
static void fuzz_profile_blocks(uint8_t *w, const char *name)
{
    enum { NCELLS = 6, ITEMS = 0x1D000, TILES = 0x1C000, GFX = 0x1A000, BLAST = 0x18000 };
    static const uint16_t tiles[] = { 0, 0xC2, 0x43, 0x43, 0x44, 0x44, 0xC1, 0x4C, 0x41 };
    static const uint16_t corners[] = { 0x204, 0x21C, 0x71C, 0x704, 0x286, 0x29A, 0x69A, 0x686 };
    uint16_t cells[NCELLS], gfx[NCELLS];
    int battle = !strcmp(name, "BlocksCloseArena") ? rnd() % 8 != 0 : rnd() & 1;
    static const uint16_t open_modes[] = { 0x8000, 0x8000, 0x8000, 0xC000 };
    put16(w, 0xB9, battle ? open_modes[rnd() % 4] : rnd() & 0x4000);
    put16(w, 0x1A, battle ? rnd() % 12 : (rnd() % 5) << 4 | rnd() % 8);
    if (rnd() % 3 == 0) put16(w, 0x1A, 2);
    if (rnd() % 4) w[0x32] |= 1;
    put16(w, 0x5EFB, 0); put16(w, 0x5F01, 0);
    for (int i = 0; i < NCELLS; i++) {
        cells[i] = i < 2 ? corners[rnd() % 8] : 0x80 * (2 + rnd() % 12) + 2 * (2 + rnd() % 14);
        gfx[i] = 2 * (rnd() % 0x400);
        put16(w, TILES + cells[i], tiles[rnd() % 9]);
        put16(w, ITEMS + cells[i], rnd() % 4 == 0 ? 0xC1 : rnd() % 2 ? 0 : 0xC2);
        put16(w, GFX + gfx[i], rnd() % 3 == 0 ? 0x060A | (rnd() & 0x1C00) : rnd() & 1 ? rnd() & 0xFEFF : rnd());
    }
    int n = rnd() % 5;                                  /* bombs */
    for (int i = 0; i < n; i++) {
        uint16_t b = 0x2000 + 0x100 * (3 * i + rnd() % 3);
        uint8_t *o = w + 0x10000 + b;
        static const uint16_t states[] = { 0x8001, 0x8002, 0x8000, 0x9000, 0xC000 };
        int c = rnd() % NCELLS;
        put16(o, 0, states[rnd() % 5]); put16(o, 2, gfx[c]); o[6] = rnd() % 4; o[7] = rnd() % 3; put16(o, 0xA, cells[c]);
        for (int l = 0x10; l <= 0xC4; l += 0x3C) {
            int m = rnd() % 4;
            for (int j = 0; j < m; j++) put16(o, l + 6 * j, gfx[j]), put16(o, l + 6 * j + 2, cells[j]);
            put16(o, l + 6 * m, 0xFFFF);
        }
        put16(w, 0x2960 + 2 * i, b);
    }
    put16(w, 0x2960 + 2 * n, 0xFFFF);
    for (int i = 0; i < 4; i++) { uint8_t *o = w + 0x8000 + 0x100 * i; o[0xF8] = rnd() % 3; o[0xE1] = 1 + rnd() % 8; o[0xF5] = rnd() % 8; }
    n = rnd() % 6;                                      /* objects: standing about, or hidden under a block */
    for (int i = 0; i < n; i++) {
        uint8_t *o = w + 0x8500 + 0x100 * i;
        put16(w, 0x2620 + 2 * i, 0x8500 + 0x100 * i);
        put16(o, 0xA8, cells[rnd() % NCELLS] + (rnd() & 1 ? 0 : rnd() & 1 ? 2 : 0xFF80));
        put16(o, 0x38, cells[rnd() % NCELLS]);
        put16(o, 4, rnd());
    }
    put16(w, 0x2620 + 2 * n, 0xFFFF);
    if (rnd() % 3 == 0) for (int i = 0; i < 28; i++) w[0x8401 + 0x100 * i] |= 0x80;     /* no free slot */

    if (battle) {                                       /* what the blocks hide */
        for (int i = 0; i < 6; i++) put16(w, 0x3C48 + 2 * i, rnd() % 3 == 0 ? 0 : rnd() % 4 == 0 ? 0x8000 : 0x1C0A + rnd() % 64);
        put16(w, 0x3C48 + 12, 0xFFFF);
        if (rnd() % 6 == 0) put16(w, 0x3C48, 0xFFFF);
    } else {
        n = rnd() % 5;
        for (int i = 0; i < n; i++) put16(w, 0x3C48 + 4 * i, cells[rnd() % NCELLS]), put16(w, 0x3C4A + 4 * i, rnd() % 16 | (rnd() % 4 == 0 ? 0x4000 : 0));
        put16(w, 0x3C48 + 4 * n, 0xFFFF);
    }
    for (int i = 0; i < 32; i++) {                      /* dissolving blocks */
        uint8_t *r = w + 0x10000 + 0x10 * i;
        int c = rnd() % NCELLS;
        put16(r, 0, i < 8 && rnd() % 2 ? gfx[c] : 0xFFFF);
        put16(r, 2, cells[c]); r[4] = rnd() % 5; r[5] = 2 * (rnd() % 3); r[6] = rnd() % 5; r[7] = rnd() % 3;
        r[8] = rnd() & 0x1C; r[9] = rnd() % 4 == 0 ? rnd() : 0;
    }
    int full = rnd() % 6 == 0;
    for (int i = 0; i < 16; i++) {                      /* animated cells */
        uint8_t *r = w + 0x3D88 + 0x10 * i;
        int c = rnd() % NCELLS;
        put16(r, 0, full || (i < 8 && rnd() % 2) ? (rnd() & 1 ? 0x4000 : 0) : 0xFFFF);
        put16(r, 2, gfx[c]); put16(r, 4, cells[c]); put16(r, 6, rnd() % 3); put16(r, 8, rnd() % 5);
        put16(r, 0xA, 0xE264); r[0xC] = 0xC5;
    }
    n = rnd() % 12;                                     /* blocks that grow back */
    for (int i = 0; i < n; i++) put16(w, 0x10300 + 2 * i, cells[i % NCELLS]), put16(w, 0x10700 + 2 * i, gfx[i % NCELLS]);
    put16(w, 0x10300 + 2 * n, 0);
    if (rnd() % 3 == 0) {
        put16(w, 0x10B00, gfx[0]);
        put16(w, 0x10B02, cells[0]); put16(w, 0x10B04, 2 * (rnd() % 5)); w[0x10B06] = 4; w[0x10B07] = rnd() % 4;
    } else put16(w, 0x10B00, 0);
    put16(w, 0x5D0A, rnd() % 4); put16(w, 0x5D0C, 2 * (rnd() % (n + 1))); put16(w, 0x5D7E, rnd() & 1 ? 0x8000 : 0);

    static const uint16_t closing[] = { 0, 1, 1, 1, 5, 5, 5, 5, 3 };    /* the closing arena */
    put16(w, 0x5D0E, closing[rnd() % 9]); put16(w, 0x5D10, rnd() % 3); put16(w, 0x5D12, rnd() % 0x90);
    put16(w, 0x5D14, rnd() % 6); put16(w, 0x5D16, cells[rnd() % NCELLS]); put16(w, 0x5D18, gfx[0]);
    put16(w, 0x5C54, rnd() % 5); put16(w, 0x5E04, rnd() % 4 == 0); put16(w, 0x5E06, 2 + (rnd() % 3 != 0)); put16(w, 0x5E08, 2 + (rnd() % 3 != 0));
    put16(w, 0x5DDC, 2 * (rnd() % 0x90));
    put16(w, 0x5E3C, rnd() & 1 ? 0x8000 : 0); put16(w, 0x1C68, rnd() & 1);
}

/* The buttons for bombs, and what they lead to: a bomb on the player's cell, a special move or a
 * thrower; a few remote bombs of this and other players (serials that wrap, frozen ones, exploding
 * ones); bombs it kicked, sliding; a ride on a shuttle; the conveyor arena's levers. */
static void fuzz_profile_bomb_buttons(uint8_t *w, const char *name)
{
    static const uint16_t states[] = { 0x8001, 0x8001, 0x9001, 0xC001, 0x8000, 0x8081, 0x8801 };
    static const uint8_t serials[] = { 0xFE, 0xFF, 0, 1, 1, 7 };
    static const uint16_t stages[] = { 0, 6, 0x10, 0x13, 0x25 };
    static const uint16_t statuses[] = { 0x20, 0x20, 0x30, 0x10, 0 };
    int player = rnd() % 4, all_frozen = rnd() % 6 == 0, n = rnd() % 6;
    uint16_t pl = 0x8000 + 0x100 * player;
    if (rnd() % 5 == 0) pl = 0x8500;                    /* the loops hand it any object */
    uint8_t *o = w + pl;
    uint16_t cell = fuzz_cell();
    put16(w, 0x6A, pl); w[0x6C] = 0x7E; put16(w, 0x70, pl); w[0x72] = 0x7E;
    put16(o, 0, rnd() % 8 == 0 ? 0 : rnd() % 8 == 0 ? 0x8800 : 0x8000);
    put16(o, 2, rnd() % 4 == 0 ? 0x8000 : 0);
    put16(o, 0x52, rnd() % 8 == 0);
    put16(o, 0x0E, rnd() & 0x0E02);
    put16(o, 0x6E, (rnd() & 1 ? 0x8000 : 0) | (rnd() & 1 ? 0x40 : 0) | (rnd() % 3 == 0 ? 0x80 : 0) | (rnd() & 0x0F00));
    put16(o, 0xA8, cell); put16(o, 0xAA, rnd() & 0x7FE);
    put16(w, 0x1C, 2 * player);
    put16(w, 0xB9, rnd() & 1 ? 0x8000 : 0); put16(w, 0x1A, stages[rnd() % 5]);
    put16(w, 0x5D60, rnd() % 3 == 0 ? 0x8000 : 0); put16(w, 0x5C7E, rnd() % 3);
    put16(w, 0x2FF0, rnd() & 1 ? cell : 0x0410); put16(w, 0x2FF4, 0xFFFF);
    put16(o, 0x62, rnd() & 1 ? 0 : 0x8900);             /* the shuttle, or no mount (player one's record) */
    for (int i = 0; i < 2; i++) { uint8_t *m = w + (i ? 0x8900 : 0x8000); put16(m, 0x7E, rnd() % 4 ? 0xDC : 0x9C); put16(m, 0xC0, rnd() % 4 ? 0x0800 : 0); }
    static const uint8_t diseases[] = { 0, 0, 2, 3, 6 }, limits[] = { 0, 1, 9, 0x7F, 0x80 };
    o[0xF5] = diseases[rnd() % 5]; o[0xF8] = rnd() % 4 ? rnd() % 3 : 0x81; o[0xE1] = limits[rnd() % 5];

    put16(w, 0x2960, 0xFFFF);
    for (int i = 0; i < 40; i++) put16(w, 0x12000 + 0x100 * i, 0);
    for (int i = 0; i < n; i++) {
        uint16_t c = i ? fuzz_cell() : cell, b;
        b = fuzz_put_bomb(w, i, c);
        uint8_t *bm = w + 0x10000 + b;
        put16(bm, 0, all_frozen ? 0x9001 : states[rnd() % 7]);
        bm[4] = 1 + rnd() % 8; bm[5] = serials[rnd() % 6]; bm[6] = rnd() % 3 ? (pl >> 8) & 7 : rnd() % 4;
        put16(w, 0x1C000 + c, 0x43);
        if (!i) put16(w, 0x82, b), w[0x84] = 0x7F;
    }
    if (!n) put16(w, 0x82, 0x2000), w[0x84] = 0x7F, put16(w, 0x1200A, cell), put16(w, 0x12010, 0xFFFF), put16(w, 0x1204C, 0xFFFF), put16(w, 0x12088, 0xFFFF), put16(w, 0x120C4, 0xFFFF);

    unsigned k = 0;                                     /* the players, then what slides */
    for (; k < 4; k++) put16(w, 0x2620 + 2 * k, 0x8000 + 0x100 * k);
    for (int i = 0; i < 4; i++, k++) {
        uint16_t p = i ? 0x8A00 + 0x100 * i : 0x8500;
        uint8_t *q = w + p;
        uint16_t at = rnd() % 4 == 0 ? 0x0410 + 0x100 * (rnd() & 1) : fuzz_cell();
        if (p != pl) { put16(q, 0, 0x8000); put16(q, 0x52, statuses[rnd() % 5]); put16(q, 6, rnd() % 3 ? (pl >> 8) & 0x7F : rnd() % 4); }
        put16(q, 0xA8, at); put16(q, 0x40, 0x2000 + 0x100 * (30 + i));
        put16(q, 0x7E, rnd() % 3 ? 0x100 : 0xE9);
        put16(q, 0x10, ((at & 0x7F) << 3) + rnd() % 16); put16(q, 0x18, ((at & 0xF80) >> 3) + rnd() % 16);
        put16(w, 0x1C000 + at, rnd() % 5 == 0 ? 0x43 : 0);
        uint8_t *bm = w + 0x12000 + 0x100 * (30 + i);
        put16(bm, 0, 0x9000); bm[4] = 1 + rnd() % 0x48; bm[7] = rnd() % 5;
        put16(w, 0x2620 + 2 * k, p);
    }
    put16(w, 0x2620 + 2 * k, 0xFFFF);
    if (!strcmp(name, "BombClearMarks")) for (int i = 0; i < 0x800; i += 2) put16(w, 0x18000 + i, 0xFFFF);

    uint8_t *b;                                         /* the bomb button's own cases */
    switch (rnd() % 6) {
    case 0:
        b = w + 0x12000 + 0x100 * 38;
        memset(b, 0, 0x100);
        b[1] = 0x80; b[4] = 3 + rnd() % 8; b[6] = (pl >> 8) & 0xF; b[7] = 1 + rnd() % 4; put16(b, 0xA, cell);
        o[0x6E] |= 0x80; o[0x0F] &= ~0x04; o[0xB4] = 0x43; o[0xFE] = 1; o[0x50] = rnd() % 8;
        break;
    case 1: o[0x6E] &= ~0x80; o[0x52] |= 4; break;
    case 2: o[0x6E] &= ~0x80; o[0xF5] = 2; break;
    }
}

/* A bomb on the move (moving_bomb.cpp): it flies (somewhere on its path or at the end), rolls or rides
 * a belt, towards or onto players (some with a bomb up), enemies, other bombs, belts, arrows, pits,
 * items; and what a knocked down player has to lose. */
static void fuzz_profile_moving_bomb(uint8_t *w, const char *name)
{
    static const uint16_t steps[] = { 2, 0xFFFE, 0x80, 0xFF80 }, headings[] = { 0x100, 0x200, 0x400, 0x800 };
    static const uint16_t tiles[] = { 0, 0, 0, 0, 0x17, 0x18, 0x19, 0x1A, 0x44, 0x01, 0x3C, 0x3D, 0x3E, 0x3F,
                                      0x43, 0x50, 0xC0, 0xC2, 0x11, 0x12, 0xC8, 0xCA };
    static const uint16_t pictures[] = { 0, 0x160A, 0x1808, 0x1602 };
    static const uint16_t stages[] = { 0, 6, 7, 8, 0x10, 0x13, 0x25 };
    static const uint16_t kinds[] = { 0x90, 0x98, 0xA4, 0x83, 0x92, 0xE9, 0xD5, 0x100, 0x283, 0x9A, 0xA9 };
    static const uint8_t bomb_kinds[] = { 0, 0, 2, 8, 0x0A, 4, 1 };
    static const uint32_t tables[] = { 0xC5CAA0u, 0xC5C0B6u, 0xC5C9B0u };
    int item = !strcmp(name, "ItemFlies"), belt = rnd() % 3 == 0, way = rnd() % 4;
    uint16_t self = 0x8400 + 0x100 * (rnd() % 6), cell = fuzz_cell(), step = steps[way];
    uint8_t *o = w + self;
#define CELL_AHEAD(n) ((uint16_t)(cell + (n) * step) & 0xFFE)
    put16(w, 0x6A, self); w[0x6C] = 0x7E; put16(w, 0x1C, 2 * (rnd() % 8));
    put16(w, 0xB9, rnd() & 1 ? 0x8000 : rnd() % 6 == 0 ? 0x4000 : 0); put16(w, 0x1A, stages[rnd() % 7]);
    put16(w, 0x32, rnd()); put16(w, 0x5D60, rnd() % 3 == 0 ? 0x8000 : 0); put16(w, 0x5CBE, rnd() % 4);
    put16(w, 0x2FF0, rnd() & 1 ? cell : 0x0410); put16(w, 0x2FF4, 0xFFFF);
    for (unsigned a = 0x400; a < 0x620; a++) w[a] = rnd();
    for (unsigned a = 0x5C2A; a < 0x5C32; a += 2) put16(w, a, rnd() & 0xFF);

    /* the way: some floor everywhere but on a few cells, tiles of all sorts */
    for (unsigned a = 0x1A000; a < 0x1A800; a += 2) if (!((w[a] | w[a + 1] << 8) & 0x3FF)) put16(w, a, 0x1808);
    uint16_t here = belt ? 0x17 + way : tiles[rnd() % 22];
    if (belt && way > 1) here = way == 2 ? 0x1A : 0x19;
    for (int k = -1; k < 3; k++) { uint16_t t = rnd() % 3 ? 0 : tiles[rnd() % 22]; put16(w, 0x1C000 + CELL_AHEAD(k), t); put16(w, 0x1D000 + CELL_AHEAD(k), rnd() & 1 ? 0 : t); }
    put16(w, 0x1C000 + cell, here); put16(w, 0x1D000 + cell, rnd() & 1 ? 0 : here);

    uint16_t b = fuzz_put_bomb(w, 0, fuzz_cell());
    uint8_t *bm = w + 0x10000 + b;
    if (rnd() & 1) bm[4] = 5 + rnd() % 0x40;
    if (rnd() % 4 == 0) bm[0] |= 0x80;
    fuzz_put_at(w, o, cell, rnd() % 9);
    uint16_t gfx = rnd() % 0x400 * 2;
    put16(w, 0x1A000 + gfx, pictures[rnd() % 4]);
    put16(o, 0, 0x8000 | rnd() % 16); put16(o, 0xAA, gfx); put16(o, 0x40, b);
    put16(o, 2, rnd() % 10 == 0 ? 0x2000 : belt ? 0x200 : rnd() % 8 == 0 ? 0x400 : rnd() % 6 == 0 ? 0x1000 : 0);
    put16(o, 4, rnd() & 0x40); put16(o, 0x0C, rnd() & 1 ? 0x0FFF : 3);
    put16(o, 0x52, belt ? 0 : rnd() % 3 ? 0x10 : 0x20);
    o[0x42] = bomb_kinds[rnd() % 7]; put16(o, 0x46, step); put16(o, 0x48, rnd() % 6);
    put16(o, 0x4A, 0x1600 + 2 * (rnd() % 16)); put16(o, 0x5E, 2 << way); put16(o, 0x7E, item ? 0x200 : 0x100);
    put16(o, 0xC0, rnd() % 3 ? 0 : rnd() & 1 ? 1 : 0x8000); o[0xB4] = rnd() & 1 ? here : tiles[rnd() % 22];
    put16(o, 0x6E, rnd() % 4 ? headings[way] : 0);
    for (unsigned a = 0x14; a < 0x20; a += 2) if (a != 0x18 && a != 0x1A) put16(o, a, rnd() & 1 ? 0 : 1);
    /* (along the belt only: for two directions at once the original reads past its table of steps) */
    if (belt) { unsigned across = way > 1 ? 0x14 : 0x1C; put16(o, across, 0); put16(o, across + 2, 0); }
    put16(w, 0x5C7E, tiles[rnd() % 22]);
    uint32_t table = PeekLong24(tables[rnd() % 3] + 4 * (rnd() % 6)), path = PeekLong24(table + 2 * (2u << way));
    unsigned entry = rnd() % 8;
    while (entry && PeekLong16(path) != 0xFFFF) { path += 6; entry--; }
    if (rnd() % 3) while (PeekLong16(path) != 0xFFFF) path += 6;
    put16(o, 0x43, path); o[0x45] = path >> 16;

    /* the others */
    unsigned k = 0;
    for (; k < 4; k++) {
        uint8_t *p = w + 0x8000 + 0x100 * k;
        uint16_t at = rnd() % 3 == 0 ? cell : rnd() & 1 ? CELL_AHEAD(1) : fuzz_cell();
        fuzz_put_at(w, p, at, 7);
        put16(p, 0, rnd() % 6 ? 0x8000 : 0x8800); put16(p, 4, rnd() % 6 == 0 ? 0x8000 : rnd() & 0x100);
        put16(p, 0x52, rnd() % 3 ? 0 : rnd() & 1 ? 3 : rnd() & 1 ? 0x80 : 0x800); p[0x42] = bomb_kinds[rnd() % 7];
        put16(p, 0x40, 0x2000 + 0x100 * (30 + k)); put16(p, 0x5E, 2 << rnd() % 4); put16(p, 0x7E, 0);
        for (unsigned a = 0xE0; a < 0x100; a++) if (rnd() & 1) p[a] = rnd() % 4;
        if (rnd() & 1) for (unsigned a = 0xE0; a < 0x100; a++) if (a != 0xE9 && a != 0xF5) p[a] = rnd() % 6 == 0;
        p[0xF3] = (uint8_t[]){ 0, 1, 2, 4, 8 }[rnd() % 5];
        put16(w, 0x2620 + 2 * k, 0x8000 + 0x100 * k);
        put16(w, 0x26A0 + 2 * k, at); put16(w, 0x2720 + 2 * k, rnd() % 4 ? at : CELL_AHEAD(1));
    }
    for (int i = 0; i < 5; i++) {
        uint16_t q = i ? 0x8A00 + 0x100 * i : self, at = rnd() % 4 == 0 ? cell : rnd() & 1 ? CELL_AHEAD(1) : fuzz_cell();
        if (i) {
            uint8_t *e = w + q;
            fuzz_put_at(w, e, at, 7);
            put16(e, 0, rnd() % 5 ? 0x8000 : rnd() & 1 ? 0x8800 : 0); put16(e, 2, rnd() % 3 ? 0 : 0x200);
            put16(e, 4, rnd() % 6 == 0 ? 0x8000 : 0); put16(e, 0x52, rnd() % 4 ? 0 : 0x10);
            put16(e, 0x7E, rnd() % 5 == 0 ? 0x400 : kinds[rnd() % 11]); put16(e, 0xC0, rnd() % 4 ? 0 : 0x1000);
            put16(e, 0xBE, rnd() % 3 ? 0 : 0x8000); put16(e, 0xD0, rnd() % 3 == 0); e[0x43] = rnd() % 4;
        } else at = cell;
        put16(w, 0x2620 + 2 * k, q);
        put16(w, 0x26A0 + 2 * k, at); put16(w, 0x2720 + 2 * k, rnd() % 5 ? at : CELL_AHEAD(1));
        k++;
    }
    put16(w, 0x2620 + 2 * k, 0xFFFF);
    for (int i = 0; i < 28; i++) if (rnd() % 12) { unsigned q = 0x8400 + 0x100 * i; if (i < 6 || i > 10) if (q != self) put16(w, q, rnd() & 1 ? 0 : 0x8000); }

    if (!strncmp(name, "Player", 6)) {                  /* the player, in [$82] or [$6A] */
        uint16_t p = 0x8000 + 0x100 * (rnd() % 4);
        put16(w, 0x6A, p); put16(w, 0x82, p); w[0x84] = 0x7E;
        w[p + 0xF5] = rnd() % 3;
    }
    if (!strcmp(name, "BombSkipsHoles") && rnd() % 3) {  /* a stretch without floor along its way */
        unsigned x = o[0x10] | o[0x11] << 8, y = o[0x18] | o[0x19] << 8;
        for (int n = rnd() % 5; n >= 0; n--) {
            unsigned ox = w[0x5F01] | w[0x5F02] << 8, oy = w[0x5EFB] | w[0x5EFC] << 8;
            unsigned px = x + (way < 2 ? (way ? -16 : 16) * n : 0), py = y + (way > 1 ? (way > 2 ? -16 : 16) * n : 0);
            unsigned at = (((oy + py) & 0x1F0) << 2) + (((ox + px) & 0x1F0) >> 3);
            put16(w, 0x1A000 + (at & 0x7FE), 0x1400);
            if (!n) put16(o, 0xAA, at & 0x7FE);
        }
        o[0x42] = 0;
    }
#undef CELL_AHEAD
}

/* A dead player's things on the field (field_items.cpp): some in line, some put already, free cells or
 * none, some of them taken since. */
static void fuzz_field_line(uint8_t *w)
{
    unsigned n = rnd() % 12, put = rnd() % 4;
    for (unsigned i = 0; i < n; i++) put16(w, 0x3B48 + 2 * i, i < put ? 0xFFFE : rnd() % 14);
    put16(w, 0x3B48 + 2 * n, 0xFFFF);
}

/* A player's frame (player_update.cpp, player_walls.cpp): it stands near a cell's middle among walls,
 * soft blocks and bombs that lie or roll, on its way in one or two directions; stunned, dying, on a
 * shuttle or out of time now and then. */
static void fuzz_profile_player_update(uint8_t *w, const char *name)
{
    static const uint16_t tiles[] = { 0, 0, 0, 0x80, 0x80, 0xC2, 0xC2, 0x43, 0x44, 0x50 };
    static const uint16_t steps[] = { 2, 0xFFFE, 0x80, 0xFF80 }, stages[] = { 0, 1, 1, 2, 3, 9, 0x10, 0x25 };
    static const uint8_t pads[] = { 1, 2, 4, 8, 5, 6, 9, 0xA, 0, 3 };
    fuzz_profile_moving_bomb(w, "Player");
    uint16_t p = w[0x6A] | w[0x6B] << 8, cell = fuzz_cell();
    uint8_t *o = w + p;
    if (!strcmp(name, "PlayerUpdateBattle")) put16(w, 0xB9, rnd() % 4 ? 0x8000 : 0xA000);
    else put16(w, 0xB9, rnd() % 6 ? 0 : 0x4000);
    put16(w, 0x1A, stages[rnd() % 8]);
    put16(w, 0x5C56, rnd() % 12 != 0);
    for (int dy = -3; dy <= 3; dy++) for (int dx = -3; dx <= 3; dx++) {
        uint16_t c = (cell + 0x80 * dy + 2 * dx) & 0xFFE, t = tiles[rnd() % 10];
        put16(w, 0x1C000 + c, t); put16(w, 0x1D000 + c, t == 0xC2 || t == 0x43 || t == 0x44 ? 0 : t);
    }
    /* out of a wall it backs until there is floor, so there is some in every row and column */
    for (unsigned c = 0; c < 0x1000; c += 2) {
        unsigned dx = ((c - cell) >> 1) & 0x1F, dy = ((c >> 7) - (cell >> 7)) & 0xF;
        if (dx == 0x10 || dy == 8) { put16(w, 0x1C000 + c, 0); put16(w, 0x1D000 + c, 0); }
    }
    /* items: something to pick up everywhere (codes without a handler would jump to nowhere) */
    static const uint8_t items[] = { 0, 2, 4, 6, 8, 0xA, 0xA, 0xA, 0xC, 0xE, 0x20, 0x22, 0x24, 0x26, 0x28, 0x2A, 0x2C, 0x2E, 0x40, 0x42, 0x44, 0x46, 0x4A, 0x4C, 0x4E };
    for (unsigned a = 0x1A000; a < 0x1A800; a += 2) put16(w, a, 0x1600 | items[rnd() % sizeof items]);
    uint16_t here = rnd() & 1 ? 0 : rnd() & 1 ? 0x44 : rnd() % 4 ? 0x43 : 0xC1;
    put16(w, 0x1C000 + cell, here); put16(w, 0x1D000 + cell, here == 0xC1 ? here : 0);
    fuzz_put_at(w, o, cell, rnd() % 8);
    uint8_t pad = pads[rnd() % 10];
    put16(o, 0, 0x8000 | (rnd() % 12 ? 0 : 0x800) | rnd() % 4);
    put16(o, 2, rnd() % 5 ? 0 : (uint16_t[]){ 0x80, 0x8000, 0x200 }[rnd() % 3]);
    put16(o, 4, rnd() % 4 ? 0 : 1);
    put16(o, 0x0C, rnd() & 1 ? 0x0FFF : 3);
    put16(o, 0x52, rnd() % 3 ? 0 : (uint16_t[]){ 1, 3, 0x80, 0x800, 0x801 }[rnd() % 5]);
    put16(o, 0x56, rnd() % 4); put16(o, 0x5E, 2 << rnd() % 4); put16(o, 0x6E, pad << 8 | (rnd() & 0x80));
    put16(o, 0x7E, rnd() % 10 ? 0 : 0x400);
    put16(o, 0x60, rnd() % 8 ? 0 : rnd() & 1 ? 0x8000 : 0x800);
    put16(o, 0x62, 0x0F00); put16(w, 0x8F7E, rnd() % 3 ? 0xDC : 0x90);
    put16(o, 0x9A, rnd() & 0xF00); put16(o, 0xBE, rnd());
    for (unsigned a = 0x14; a < 0x40; a += 2) if (a != 0x18 && a != 0x1A && rnd() % 4) put16(o, a, 0);
    /* its things (they go back onto the field when it has finished dying: the last word of the free cells'
     * area says whether their list wraps round) */
    for (unsigned a = 0xE0; a < 0x100; a++) if (rnd() & 1) o[a] = a == 0xF5 ? rnd() % 7 : rnd() % 5;
    if (rnd() % 8 == 0) { put16(o, 0x52, 0x800); put16(o, 0x0C, 0x0FFF); put16(o, 0x60, 0); }
    put16(w, 0x1E7FE, rnd() & 1 ? 0xFFFF : rnd() & 0x7FFF); put16(w, 0x400, rnd());
    fuzz_field_line(w);
    o[0xF0] = rnd() % 9; o[0xFA] = rnd() % 4 == 0; o[0xFB] = rnd() % 4 == 0; o[0xFF] = rnd() % 4 != 0;

    /* bombs that lie around it, one that rolls, blocks that dissolve */
    for (unsigned i = 0; i < 4; i++) {
        uint16_t at = (cell + (1 + rnd() % 2) * steps[i]) & 0xFFE, b = fuzz_put_bomb(w, i, at);
        uint8_t *bm = w + 0x10000 + b;
        if (rnd() % 3) { put16(bm, 0, 0x8000 | (rnd() % 3) << 1); bm[4] = rnd() % 0x20; }
        if (rnd() & 1) put16(w, 0x1C000 + at, 0x43);
    }
    if (rnd() % 3 == 0) {
        uint8_t *r = w + 0x8A00;                         /* (listed by the moving bombs' profile) */
        fuzz_put_at(w, r, (cell + steps[rnd() % 4]) & 0xFFE, 7);
        put16(r, 0, 0x8000); put16(r, 0x7E, rnd() & 1 ? 0xEF : 0x100); put16(r, 0x52, rnd() & 1 ? 0x20 : 0);
        put16(w, 0x2628, 0x8A00); put16(w, 0x26A8, r[0xA8] | r[0xA9] << 8);
    }
    for (unsigned i = 0; i < 4; i++) {
        uint8_t *r = w + 0x10000 + 0x10 * i;
        put16(r, 0, i < rnd() % 4 ? rnd() & 0x7FE : 0xFFFF); put16(r, 2, (cell + steps[rnd() % 4]) & 0xFFE);
    }
    put16(w, 0x10040, 0xFFFF);
}

static void fuzz_profile_field_items(uint8_t *w)
{
    static const uint16_t stages[] = { 0, 1, 4, 5, 8, 8 }, tiles[] = { 0, 0, 0, 0x17, 0x44, 1, 0x43, 0x80 };
    put16(w, 0xB9, 0x8000); put16(w, 0x1A, stages[rnd() % 6]); put16(w, 0x400, rnd());
    fuzz_field_line(w);
    for (unsigned i = 0; i < 0x80; i++) {
        uint16_t cell = fuzz_cell();
        put16(w, 0x1E000 + 2 * i, rnd() % 10 == 0 ? 0x900 : cell); put16(w, 0x1C000 + cell, tiles[rnd() % 8]);
    }
    if (rnd() % 8 == 0) put16(w, 0x1E000, 0xFFFF);
    int all = rnd() % 6 == 0;
    for (unsigned i = 0; i < 14; i++) put16(w, 0xF200 + 0x100 * i, all || rnd() & 1 ? 0x9000 : 0);
}

/* An object by its kind (object_kinds.cpp) and a player thrown off a cell that has turned solid
 * (player_pushed_off.cpp): anywhere on the field, on its way or still standing, over tiles of all sorts. */
static void fuzz_profile_object_kind(uint8_t *w, const char *name)
{
    static const uint8_t tiles[] = { 0, 0x43, 0x80, 0xC2, 0xC1, 0xC1, 0xC6, 0xC6, 0xC8, 0xD0, 0xFB, 0x44 };
    static const uint16_t dirs[] = { 0, 2, 4, 8, 0x10 };
    int kind = strcmp(name, "ObjectKindUpdate") ? 0 : rnd() % 6;
    if (kind == 1 || kind == 2) { fuzz_profile_moving_bomb(w, kind == 1 ? "BombMoves" : "ItemFlies"); return; }
    if (kind == 3) {
        fuzz_profile_moving_bomb(w, "BombMoves");
        uint8_t *o = w + (w[0x6A] | w[0x6B] << 8);
        put16(o, 0x7E, 0x300); put16(o, 0x52, 0); put16(w, 0x4A, o[0x10] | o[0x11] << 8);
        if (rnd() & 1) put16(w, 0x1C000 + (o[0xA8] | o[0xA9] << 8), rnd() & 1 ? 0x01 : 0x44);
        unsigned n = rnd() % 5;
        for (unsigned i = 0; i < 0x20; i++) for (unsigned k = 0; k < 16; k += 2) put16(w, 0x10000 + 16 * i + k, i < n ? rnd() & 0x7FE : 0xFFFF);
        return;
    }
    fuzz_profile_player_update(w, !strcmp(name, "PlayerLeavesSolidCell") ? "PlayerUpdateStage" : "PlayerUpdateBattle");
    uint8_t *o = w + (w[0x6A] | w[0x6B] << 8);
    put16(o, 0, 0x8000 | rnd() % 16); put16(o, 0x7E, kind == 4 ? 0x90 : 0);
    put16(o, 0x52, (uint16_t[]){ 0, 0, 2, 1, 9, 0x809, 0x809 }[rnd() % 7]);
    put16(o, 2, rnd() % 6 == 0 ? 0x8000 : rnd() & 0x1000); o[0xB4] = tiles[rnd() % sizeof tiles];
    put16(o, 0x5E, dirs[rnd() % 5]); o[0xC2] = rnd() & 1 ? 0 : dirs[1 + rnd() % 4]; o[0x42] = rnd() & 8;
    if (rnd() % 3 == 0) put16(o, 0x18, rnd() & 1 ? rnd() % 0x30 : 0xD0 + rnd() % 0x20);
    if (rnd() % 3 == 0) put16(o, 0x10, rnd() & 1 ? rnd() % 0x20 : 0xE0 + rnd() % 0x20);
    if (rnd() % 3 == 0) put16(w, 0x1A000 + (o[0xAA] | (o[0xAB] & 7) << 8), 0);
    o[0xEF] = (uint8_t[]){ 0, 1, 3, 0x80, 0xFF }[rnd() % 5]; o[0xB9] = rnd() % 3;
    put16(o, 4, rnd() & 0x1E1); o[0xF5] = rnd() % 7; if (rnd() & 1) o[0xF5] &= 1;
    put16(o, 0xFC, rnd() % 4); o[0xF9] = rnd() % 44; put16(w, 0x5D3C, rnd() & 1 ? 0xFF : 0x1FF);
}

/* The player's part of a stage frame (stage_frame.cpp, stage_world.cpp, player_floor.cpp) and a spring
 * (player_spring.cpp): any world, on floor of all sorts, in all steps of a jump. */
static void fuzz_profile_stage_frame(Snes *s, const char *name)
{
    uint8_t *w = s->wram;
    static const uint16_t floors[] = { 0x25, 0x65, 0x0B, 0x63, 0x23, 0x09, 0x17, 0x18, 0x19, 0x1A, 0x0C, 0, 0x43 };
    static const uint16_t steps[] = { 2, 0xFFFE, 0x80, 0xFF80 };
    static const uint8_t pads[] = { 1, 2, 4, 8, 5, 6, 9, 0xA, 0, 3, 0xC, 0xF };
    static const uint8_t springs[] = { 0, 1, 5, 7, 2, 8, 0x0B, 0x10 };
    int frame = !strcmp(name, "StagePlayerFrame"), belts = !strcmp(name, "PlayerMindsBelts");
    fuzz_profile_player_update(w, "PlayerUpdateStage");
    uint16_t p = w[0x6A] | w[0x6B] << 8;
    if (frame && p != 0x8000) { memcpy(w + 0x8000, w + p, 0x100); p = 0x8000; put16(w, 0x6A, p); }
    if (frame) w[0x6C] = rnd() & 1 ? 0x7E : rnd();     /* (it sets the bank of [$6A] itself, for what follows) */
    uint8_t *o = w + p;
    uint16_t cell = (o[0xA8] | o[0xA9] << 8) & 0xFFE, floor = floors[rnd() % 13];
    unsigned world = rnd() % 6, number = rnd() % 8;
    put16(w, 0x1A, world << 4 | number); put16(w, 0x32, rnd());
    put16(w, 0xB9, frame || rnd() & 1 ? 0 : 0x8000);
    put16(w, 0x1C000 + cell, floor); put16(w, 0x1D000 + cell, rnd() & 1 ? floor : 0);
    fuzz_put_at(w, o, cell, rnd() % 5);
    o[0xB4] = floor;
    if (rnd() % 3) put16(o, 0x52, rnd() % 4 ? 0 : 0x0801);
    put16(o, 2, rnd() % 6 ? 0x100 * (rnd() & 1) : 0x4000 << (rnd() & 1));
    put16(o, 0x7E, belts && rnd() % 4 == 0 ? 0x90 : 0); if (rnd() % 8) put16(o, 0x60, 0);
    for (int i = 0; i < 4; i++) put16(w, 0xC3 + 2 * i, pads[rnd() % 12] << 8);

    /* the spring */
    int flies = rnd() & 1;
    o[0xC6] = springs[rnd() % 8]; put16(o, 4, (flies ? 4 | (rnd() & 8) : 0) | (rnd() % 6 == 0) | (rnd() & 0x100) | (rnd() % 6 ? 0 : 0x20));
    o[0xC7] = rnd() & 1 ? 0x11 + 4 * (rnd() & 1) : rnd(); o[0xC5] = 2 << rnd() % 4;
    put16(o, 0xC8, 0x9E00); o[0xCC] = rnd() & 1 ? rnd() : o[0x18]; o[0xCD] = rnd();
    if (rnd() & 1) { put16(o, 0x1C, 0); put16(o, 0x5E, 2 << rnd() % 4); }
    put16(w, 0x5D02, rnd() % 6 == 0);
    put16(o, 0x9A, rnd() % 5 ? 0x100 << rnd() % 4 : 0);   /* a computer player has one direction in mind */
    for (unsigned i = 0; i < 16; i++) { put16(w, 0x3D88 + 16 * i, rnd() % 3 ? 0xFFFF : 0); put16(w, 0x3D8C + 16 * i, rnd() % 8 ? fuzz_cell() : cell); }

    /* a bomb on the belt right ahead */
    if (rnd() & 1) {
        uint8_t *r = w + 0x8A00;
        int way = rnd() % 4;
        fuzz_put_at(w, r, (cell + steps[way]) & 0xFFE, 7);
        put16(r, 0, 0x8000); put16(r, 2, 0x200); put16(r, 0x7E, 0x100); put16(w, 0x2628, 0x8A00);
        put16(o, 0x6E, 0x100 << way); o[0xFF] = rnd() % 3;
        if (rnd() & 1) put16(w, 0x1C000 + ((cell + 2 * steps[way]) & 0xFFE), 0);
        if (rnd() & 1) for (unsigned a = 0x14; a < 0x20; a += 2) if (a != 0x18 && a != 0x1A) put16(o, a, 0);
    }
    if (!frame) return;
    /* an animation that exists: standing or walking either way, its script picked as C0:21B0-221B do */
    #define ROM16(a) (uint16_t)(s->rom[(a) & 0x3FFFFF] | s->rom[((a) & 0x3FFFFF) + 1] << 8)
    unsigned anim = 2 * (rnd() & 1), sprite = 2 << rnd() % 4;
    uint32_t sets = 0xC20000 | ROM16(0xC201A5 + 4 * anim), offsets = 0xC20000 | ROM16(0xC201CD + 4 * anim);
    put16(o, 0x50, anim); put16(o, 0x6A, sprite);
    put16(o, 0x76, sets); o[0x78] = 0xC2;
    put16(o, 0x70, ROM16(sets + ROM16(offsets + sprite))); o[0x72] = 0xC2;
    put16(o, 0x0C, rnd() & 1 ? 0x0FFF : rnd() % 4);
    #undef ROM16
    o[0xC2] = rnd() & 1 ? 0 : 2 << rnd() % 4;              /* the way it was sent */

    /* the entrance, the exit; the tune that belongs to it is loaded already */
    put16(w, 0x5E40, rnd() % 4 ? 0x8000 : 0); put16(w, 0x5E3E, rnd() % 0x180); put16(w, 0x5E48, rnd() % 4 == 0);
    put16(w, 0x5D70, rnd() % 5 ? 0 : 0x8000); put16(w, 0x5D94, rnd() % 5 ? 0x8000 : 1);
    put16(w, 0x0001, 0xA273); w[0x0001 + 2] = 0xC3;
    /* the worlds */
    put16(w, 0x5D58, rnd() % 6 != 0); put16(w, 0x5D54, rnd() % 4); put16(w, 0x5D56, rnd() % 2);
    put16(w, 0x5D5C, rnd() & 1); put16(w, 0x5D5E, rnd() % 4); put16(w, 0x5E30, rnd() % 4);
    static const uint16_t magnets[] = { 0xD2, 0xD5, 0xE0, 0xE1 };
    if (world == 1) for (int i = rnd() % 5; i > 0; i--) { uint16_t c = fuzz_cell(); put16(w, 0x1D000 + c, magnets[rnd() % 4]); put16(w, 0x1C000 + c, magnets[rnd() % 4]); }
    for (int i = 0; i < 4; i++) {
        uint8_t *m = w + 0x5828 + 0x40 * i;
        put16(m, 0, rnd() % 3 ? rnd() & 1 : 0xFFFF); put16(m, 2, (cell + 3 * steps[rnd() % 4]) & 0xFFE); put16(m, 4, rnd() & 0x7FE); put16(m, 8, 2 * (rnd() % 4));
    }
    put16(w, 0x5AB4, rnd() % 4 ? 0 : 0xFFFF); put16(w, 0x5AB8, rnd() & 0x7FE); put16(w, 0x5ABE, fuzz_cell()); put16(w, 0x5AC0, rnd() & 0x7FE);
    put16(w, 0x5AC4, rnd() % 4 ? 0 : 0xFFFF); put16(w, 0x5AC8, rnd() & 0x7FE); put16(w, 0x5AAC, rnd() % 3 ? rnd() & 1 : 0xFFFF);
    if (rnd() & 1) put16(w, 0x1A000 + (world == 2 ? w[0x5AB8] | w[0x5AB9] << 8 : w[0x5AC8] | w[0x5AC9] << 8), world == 2 ? 0x1CC8 : 0x0B26);
    if (world == 4 && rnd() % 3) { put16(w, 0x8D00, 0x8000); put16(w, 0x8D7E, 0xDC); }
    unsigned n = rnd() % 5;
    uint16_t bomb = fuzz_put_bomb(w, 5, rnd() & 1 ? cell : fuzz_cell());
    if (rnd() & 1) w[0x10000 + bomb + 1] |= 0x40;
    put16(w, 0x2960, bomb); put16(w, 0x2962, 0xFFFF);
    for (unsigned i = 0; i < n; i++) {
        put16(w, 0x2FF0 + 4 * i, i || rnd() & 1 ? fuzz_cell() : w[0x10000 + bomb + 0xA] | w[0x10000 + bomb + 0xB] << 8); put16(w, 0x30F0 + 4 * i, fuzz_cell()); put16(w, 0x30F2 + 4 * i, rnd() & 0x7FE);
    }
    put16(w, 0x2FF0 + 4 * n, 0xFFFF); put16(w, 0x30F0 + 4 * n, 0xFFFF);
    n = 1 + rnd() % 6;                                   /* traps and crumbling floor round the player */
    for (unsigned list = 0x5928; list <= 0x59AA; list += 0x82) {
        for (unsigned i = 0; i <= n; i++) {
            uint8_t *e = w + list + 8 * i;
            uint16_t c = i && rnd() % 3 ? (cell + steps[rnd() % 4]) & 0xFFE : i ? fuzz_cell() : cell;
            put16(e, 0, i == n ? 0xFFFF : (rnd() % 5 == 0) | (rnd() & 0xC000)); put16(e, 2, i == n ? 0xFFFF : c); put16(e, 4, rnd() & 0x7FE);
            if (i < n && c != cell && rnd() % 4) put16(w, 0x1C000 + c, list == 0x5928 ? 0x63 : rnd() & 1 ? 0x25 : 0x65);
        }
    }
}

/* The battle arenas (battle_arena.cpp, player_arena.cpp): what an arena does in a frame, and what it does to a
 * player, a bomb or an item on its floor, at every step of it. */
static void fuzz_profile_arena(Snes *s, const char *name)
{
    static const uint16_t steps[] = { 2, 0xFFFE, 0x80, 0xFF80 };
    static const uint8_t floors[] = { 0, 9, 0x0B, 0x0C, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x43, 0x50, 0x55 };
    static const uint16_t mouths[] = { 0x108, 0x808, 0x118, 0x818 }, exits[] = { 0x788, 0x188, 0x798, 0x198 };
    uint8_t *w = s->wram;
    int floor_only = !strcmp(name, "PlayerOnArenaFloor"), goes_on = !strcmp(name, "PlayerInArena"), jumps = !strcmp(name, "PlayerJumps");
    #define ROM16(a) (uint16_t)(s->rom[(a) & 0x3FFFFF] | s->rom[((a) & 0x3FFFFF) + 1] << 8)
    fuzz_profile_stage_frame(s, "PlayerMindsBelts");
    uint16_t p = w[0x6A] | w[0x6B] << 8;
    uint8_t *o = w + p;
    unsigned arena = goes_on && rnd() % 3 == 0 ? (unsigned[]){ 1, 4 }[rnd() & 1] : rnd() % 12;
    put16(w, 0xB9, rnd() % 4 ? 0x8000 : 0xA000); put16(w, 0x1A, arena);
    put16(w, 0x1C6E, rnd() % 3 == 0);
    put16(w, 0x5CBE, rnd() & 3); put16(w, 0x5D0E, rnd() % 4 == 0); put16(w, 0x5D58, rnd() & 1);
    put16(w, 0x5E28, rnd() & 1 ? 0x27F : rnd() & 0xFF); put16(w, 0x5E2A, rnd() & 1);
    /* the counters: at rest, or at one of the steps */
    for (unsigned a = 0x5CF2; a <= 0x5CF8; a += 2) { put16(w, a, rnd() % 3 ? rnd() % 11 : 0xFFFF); put16(w, a + 8, rnd() % 4); }
    for (unsigned a = 0x5CDE; a <= 0x5CE2; a += 4) { put16(w, a, rnd() % 4 ? rnd() % 11 : 0xFFFF); put16(w, a + 2, rnd() % 3); }
    put16(w, 0x5CEE, (rnd() & 7) << 10); put16(w, 0x5CF0, (rnd() & 7) << 10);
    for (unsigned a = 0x5CC4; a <= 0x5CC6; a += 2) { put16(w, a, rnd() % 3 ? rnd() % 4 : 0xFFFF); put16(w, a + 4, rnd() % 3); }
    put16(w, 0x5CB8, rnd() % 3); put16(w, 0x5CC0, rnd() % 3); put16(w, 0x5CBA, rnd() & 3); put16(w, 0x5CC2, rnd() & 3);
    if (!floor_only && !goes_on && !jumps) {             /* some skulls in the fire */
        for (int i = 0; i < 40; i++) {
            unsigned list = (unsigned[]){ 0xC5E596, 0xC5E5CC, 0xC5E628, 0xC5E602, 0xC5E64E, 0xC5E674, 0xC5E6B0, 0xC5E69A }[rnd() & 7], k = 0;
            while (!(ROM16(list + 4 * k) & 0x8000)) k++;
            if (!k) continue;
            k = rnd() % k;
            uint16_t gfx = ROM16(list + 4 * k), c = ROM16(list + 4 * k + 2);
            put16(w, 0x1C000 + c, rnd() % 4 ? 0x44 : 0); put16(w, 0x1A000 + gfx, rnd() & 1 ? 0x160A : 0x1602);
            put16(w, 0x1D000 + c, rnd() % 4 ? 0 : 0xC1);
        }
    }

    /* tunnels: free or not, the traveller in or out */
    int tunnel = arena == 2 || (floor_only && rnd() % 4 == 0);
    put16(w, 0x5D04, rnd() & 1 ? 0 : rnd() & 0xF); put16(w, 0x5D06, 0x8000 | (rnd() % 14) << 8); put16(w, 0x5D08, 0x8000 | (rnd() % 14) << 8);
    put16(w, 0x5C8C, rnd() & 1);
    for (unsigned a = 0x5C90; a <= 0x5C9A; a += 2) put16(w, a, rnd() % 4 ? 0x8000 | (rnd() & 3) << 8 : 0);
    for (unsigned a = 0x5C9C; a <= 0x5CA6; a += 2) put16(w, a, 0x8000 | (rnd() & 3) << 8);

    /* players side by side, one upon the other, askew or by themselves, that hold no two opposite ways */
    if (arena == 2 && !floor_only && !goes_on && !jumps) {
        static const uint16_t ways[] = { 0, 0x100, 0x200, 0x400, 0x800, 0x500, 0x600, 0x900, 0xA00 };
        int form = rnd() & 3, x = 0x30 + (rnd() & 0x7F), y = 0x40 + (rnd() & 0x5F);
        if (rnd() & 1) { x = (x & 0xF0) | 8 * (rnd() & 1); y = (y & 0xF0) | 8 * (rnd() & 1); }
        for (int i = 0, n = rnd() & 3; i < 4; i++, n = (n + 1) & 3) {
            uint8_t *q = w + 0x8000 + 0x100 * n;
            put16(q, 0, 0x8000 | (rnd() & 3) | (rnd() % 8 == 0 ? 0x800 : 0)); put16(q, 0x52, rnd() % 6 == 0);
            fuzz_put_at(w, q, (uint16_t)(((y >> 4) << 7 | (x >> 4) << 1) & 0xFFE), 0);
            q[0x10] = x; q[0x18] = y; put16(q, 0x6E, ways[rnd() % 9]);
            if (form != 1) x += rnd() % 8 ? 3 + rnd() % 10 : 0x20;
            if (form != 0) y += rnd() % 8 ? 3 + rnd() % 12 : 0x20;
            if (form == 3) x -= rnd() % 14;
            for (int k = 0; k < 4; k++) { uint16_t at = (q[0xA8] | q[0xA9] << 8) + steps[k]; put16(w, 0x1C000 + (at & 0xFFE), rnd() & 1 ? 0 : rnd() & 1 ? 0xC1 : 0x43); }
        }
    }

    /* a player, or a bomb or an item on the move */
    int thing = !jumps && rnd() % 4 == 0;
    if (thing) { memcpy(w + 0x8A00, o, 0x100); p = 0x8A00; put16(w, 0x6A, p); o = w + p; put16(o, 0x7E, rnd() & 1 ? 0x100 : 0x200); }
    uint16_t cell = tunnel ? mouths[rnd() & 3] : (o[0xA8] | o[0xA9] << 8) & 0xFFE, floor = floors[rnd() % sizeof floors];
    if (tunnel) {
        for (int i = 0; i < 4; i++) { put16(w, 0x1C000 + exits[i], rnd() % 4 ? 0 : 0x43); put16(w, 0x1D000 + mouths[i], rnd() % 6 ? 0x11 : 0); }
        floor = 0x11;
    }
    if (arena == 1) {                                    /* pipes: a mouth, pipe or a junction, more pipe around */
        floor = (uint8_t[]){ 9, 8, 0x0A }[rnd() % 3];
        for (int i = 0; i < 4; i++) put16(w, 0x1D000 + ((cell + steps[i]) & 0xFFE), rnd() & 1 ? 0 : 8 + rnd() % 3);
    }
    if (goes_on && rnd() & 1) floor = arena == 7 ? 0x50 : arena == 10 ? 0x55 : arena == 8 ? 0x0F : floor;
    put16(w, 0x1C000 + cell, floor >= 0x17 && floor <= 0x1E && rnd() & 1 ? 0x43 : floor);
    put16(w, 0x1D000 + cell, floor == 0x43 ? 0 : floor);
    fuzz_put_at(w, o, cell, rnd() % 5);
    o[0xB4] = rnd() % 4 ? floor : 0x43;
    put16(o, 2, rnd() % 3 ? 0 : 1 << rnd() % 12);
    if (thing) put16(o, 2, (rnd() & 1 ? 0x200 : 0) | (rnd() & 1 ? 0x400 : 0));
    put16(o, 4, (rnd() % 4 == 0) | (rnd() & 0x100) | (arena == 3 && rnd() & 1 ? 4 | (rnd() & 8) : 0) | (rnd() % 4 ? 0 : 0x10));
    put16(o, 0x0E, rnd() % 3 ? 0 : (uint16_t[]){ 4, 8, 0x0C, 0x100 }[rnd() & 3]);
    put16(o, 0x0C, (uint16_t[]){ 0, 1, 0xFF, 0xFFF, 0xFFF }[rnd() % 5]);
    put16(o, 0x52, rnd() % 3 ? thing ? 0x20 : 0 : (uint16_t[]){ 1, 3, 2, 0x80, 0x801, 0x20 }[rnd() % 6]);
    if (arena == 1 || rnd() % 6 == 0) {
        put16(o, 0x52, (uint16_t[]){ 0, 2, 0x801, 0xC01, 0xE01, 0xF01, 0x901, 0x941, 0x1F01, 0x1801, 0x3801 }[rnd() % 11]);
        put16(o, 2, rnd() % 4 ? 0x800 : 0);
    }
    if (arena == 4) put16(o, 2, (uint16_t[]){ 0, 0, 0, 0x40, 0xC0 }[rnd() % 5]);
    if (arena == 10) put16(o, 2, (uint16_t[]){ 0, 0x20, 0x20, 0x30, 8, 0x28 }[rnd() % 6]);
    if (jumps) { put16(w, 0x1A, rnd() & 1 ? 11 : arena); put16(o, 2, rnd() & 1 ? 0 : 1 | (rnd() & 6)); put16(o, 0x6E, rnd() & 0x4F00); }
    put16(o, 0xC0, rnd() & 1 ? rnd() & 0xFF : o[0x18]); put16(o, 0xCC, rnd() & 1 ? cell : fuzz_cell()); put16(o, 0xCE, rnd() % 3);
    int way = rnd() % 4;
    put16(o, 0x5E, 2 << way); put16(o, 0xC2, rnd() % 6 ? 2 << rnd() % 4 : 0); o[0xC4] = rnd() & 1 ? 3 : rnd() % 5;
    if (!jumps && rnd() & 1) put16(o, 0x6E, 0x100 << way);
    if (arena == 4 && rnd() % 4) put16(o, way < 2 ? 0x10 : 0x18, (uint16_t[]){ 0xE0, 0x20, 0xD0, 0x30 }[way]);
    if (thing && rnd() & 1) put16(o, rnd() & 1 ? 0x10 : 0x18, (uint16_t[]){ 0x3F, 0x40, 0x41, 0x50, 0x51, 0xAF, 0xB0, 0xBF, 0xC0 }[rnd() % 9]);
    if (rnd() & 1) { put16(o, 0x14, 0); put16(o, 0x1C, 0); }
    put16(o, 0xC8, 0x9E00);
    put16(w, 0x5D02, rnd() % 5 == 0);

    /* the pictures of the speed floor and of the teleports */
    uint16_t gfx = (o[0xAA] | o[0xAB] << 8) & 0x7FE;
    if (floor == 0x10 && rnd() % 4) { gfx = ROM16(0xC5E881 + 2 * (rnd() & 3)); put16(o, 0xAA, gfx); }
    uint16_t picture = ROM16(0xC5E859 + 4 * (rnd() % 6));
    if (floor == 0x10)
        for (int i = 0; i < 4; i++) { put16(w, 0x1B000 + ROM16(0xC5E881 + 2 * i), rnd() & 1 ? picture : 0x1C4A); put16(w, 0x1C000 + ROM16(0xC5E8B1 + 2 * i), rnd() % 4 ? 0 : 0x43); }
    put16(w, 0x1A000 + gfx, picture);
    if (rnd() % 3 == 0) { w[0x8B42] = 8; put16(w, 0x8B00, 0x8000); put16(w, 0x8B7E, 0x100); put16(w, 0x8BA8, ROM16(0xC5E8B1 + 2 * (rnd() & 3))); put16(w, 0x262A, 0x8B00); }
    #undef ROM16
}

/* A player the game plays (computer_player.cpp): walled in with soft blocks, items, bombs, flames, holes and the
 * reach of blasts round it, on any step of a route or without one, near others or in line with them. */
static void fuzz_profile_computer_player(uint8_t *w)
{
    static const uint16_t tiles[] = { 0, 0, 0, 0, 0, 0, 0xC1, 0xC1, 0xC2, 0x43, 0x44, 0x01, 0x0E, 0x55, 0x49, 0x50 };
    static const uint16_t ways[] = { 0x100, 0x200, 0x400, 0x800, 0 }, plans[] = { 0, 0, 0x8000, 0x8000, 0xC000, 0x4000 };
    static const uint16_t edges[] = { 0x10, 0x20, 0x40, 0x80, 0xC0, 0x3F, 0x0F, 0x1F, 0x7F, 0xBF };
    int me = rnd() & 3, danger = rnd() % 3;
    uint16_t p = 0x8000 + 0x100 * me, cell = 0x80 * (8 + rnd() % 14) + 2 * (8 + rnd() % 14);
    uint8_t *o = w + p;
    put16(w, 0x6A, p); w[0x6C] = 0x7E; put16(w, 0xB9, 0x8000); put16(w, 0x1A, rnd() % 12); put16(w, 0x32, rnd());
    for (int dy = -7; dy <= 7; dy++) for (int dx = -7; dx <= 7; dx++) {
        uint16_t c = cell + 0x80 * dy + 2 * dx;
        int edge = abs(dx) == 7 || abs(dy) == 7;
        put16(w, 0x1C000 + c, edge ? 0xC1 : tiles[rnd() % 16]);
        put16(w, 0x18000 + c, danger && rnd() % 3 < danger ? 0xFFFF : 0);
    }
    put16(w, 0x1C000 + cell, rnd() % 6 ? 0 : 0x0E);
    for (int i = 0; i < 4; i++) {
        uint8_t *q = w + 0x8000 + 0x100 * i;
        fuzz_put_at(w, q, cell + (i == me || rnd() & 1 ? 0 : 0x80 * (rnd() % 7 - 3)) + (i == me || rnd() & 1 ? 0 : 2 * (rnd() % 7 - 3)), rnd() % 8);
        put16(q, 0, 0x8000 | (rnd() & 0x43) | (rnd() % 5 == 0 ? 0x800 : 0)); put16(q, 4, rnd() & 1);
    }
    put16(o, 0, 0x8000 | (rnd() % 20 ? 0 : 0x800)); put16(o, 4, rnd() % 20 != 0);
    put16(o, 0x52, rnd() % 4 ? 0 : 1 << rnd() % 3); put16(o, 0x0E, rnd());
    put16(o, 0x6E, (rnd() & 1 ? rnd() & 0x40FF : 0) | ways[rnd() % 5]);
    put16(o, 0xD2, rnd() % 9); put16(o, 0xBE, plans[rnd() % 6] | (rnd() & 7)); o[0xF0] = rnd() % 9;
    put16(o, 0x38, rnd() % 4 ? cell : cell + 2); put16(o, 0xDE, rnd() & 1 ? cell : cell + 2);
    put16(o, 0xEC, edges[rnd() % 10]); put16(o, 0xD6, edges[rnd() % 10]); put16(o, 0xD8, rnd() & 1 ? 0x80 : edges[rnd() % 10]);
    put16(o, 0xDC, rnd() % 0x12); o[0xEE] = rnd() & 1 ? 0x3F : rnd() & 0x3F; o[0xFE] = rnd() % 3 == 0;
    uint8_t *route = w + 0x500 + 0x100 * me;
    for (int i = 0; i < 4; i++) { put16(route, 4 * i, ways[rnd() % 5]); put16(route, 4 * i + 2, rnd() % 4); }
    put16(route, 4 * (rnd() % 5), 0xFFFF); put16(route, 16, 0xFFFF);
}

/* menu.cpp and the CC bank's list widgets: the frame the pictures animate by, the winner, lists of tile
 * blocks (in unused WRAM, pointing into the ROM), the option rows' values, cursors on any row of a list, the
 * five pads with any buttons, plugged in or not */
static void fuzz_put_word(uint8_t *w, uint32_t a, unsigned v)
{
    unsigned bank = a >> 16;
    if (bank != 0 && bank != 0x7E && bank != 0x7F) return;
    unsigned o = bank == 0x7F ? 0x10000u | (a & 0xFFFF) : bank == 0x7E ? (a & 0xFFFF) : (a & 0x1FFF);
    put16(w, o, v);
}
static void fuzz_put_pointer(uint8_t *w, unsigned at, uint32_t p) { w[at] = p; w[at + 1] = p >> 8; w[at + 2] = p >> 16; }
static uint32_t fuzz_rom_address(void) { return (uint32_t)(0xC0 + rnd() % 8) << 16 | (rnd() % 8 ? rnd() & 0xFFFF : 0xFF00 + (rnd() & 0xFF)); }
static void fuzz_profile_menu(Snes *s, const Hook *h)
{
    static const uint16_t buttons[] = { 0, 0, 0x0400, 0x0800, 0x0C00, 0x0100, 0x0200, 0x1000, 0x0080, 0x1080, 0x8000, 0xFFFF };
    static const uint16_t offsets[] = { 0, 0x10, 0x400, 0x600, 0x410 };
    uint8_t *w = s->wram;
    put16(w, 0x14006, rnd() % 4 ? rnd() : rnd() % 16);                  /* the frame counter */
    put16(w, 0x5C3E, rnd() % 4 ? rnd() % 4 : rnd());                    /* the winner */
    put16(w, 0x46, offsets[rnd() % 5]);
    s->cpu.db = (rnd() & 1) ? 0x80 : 0x00;
    for (int k = 0; k < 3; k++) put16(w, 0x1CC7 + 2 * k, rnd() % 6);    /* the lists' cursors */
    if (!strcmp(h->name, "MenuListPlain") || !strcmp(h->name, "MenuListSmall")) {
        int small = !strcmp(h->name, "MenuListSmall");
        unsigned at = 0xF000;                                           /* $7F:F000 */
        if (!small) { fuzz_put_pointer(w, 0x10000 + at, rnd() & 1 ? 0xCC9575 : fuzz_rom_address()); at += 3; }
        for (int n = rnd() % 4; n >= 0; n--) {
            if (small) { fuzz_put_pointer(w, 0x10000 + at, rnd() & 1 ? 0xC7C89A : fuzz_rom_address()); at += 3; }
            fuzz_put_pointer(w, 0x10000 + at, fuzz_rom_address()); at += 3;
            put16(w, 0x10000 + at, rnd() % 4 ? 0x4000 + (rnd() & 0x3FF) : rnd()); at += 2;
        }
        for (int k = 0; k < 3; k++) w[0x10000 + at++] = 0;
        w[0x70] = 0; w[0x71] = 0xF0; w[0x72] = 0x7F;
    } else if (!strcmp(h->name, "MenuOptionFirst") || !strcmp(h->name, "MenuOptionSecond") || !strcmp(h->name, "MenuOptionThird")) {
        int third = !strcmp(h->name, "MenuOptionThird");
        uint32_t highest = third ? 0xCC684C : 0xCC682A, values = third ? 0xCC6840 : 0xCC681E;
        for (int row = 0; row < 4; row++) {
            unsigned top = PeekLong8(PeekLong24(highest + 3 * row));
            fuzz_put_word(w, PeekLong24(values + 3 * row), rnd() % 8 ? rnd() % (top + 1) : rnd() % (top + 3));
        }
    } else if (!strcmp(h->name, "MenuPads")) {
        for (int n = 0; n < 5; n++) {
            put16(w, 0xC3 + 2 * n, buttons[rnd() % 12]);
            w[0xCD + n] = rnd() % 4 ? 0x01 : (uint8_t)rnd();
        }
        for (int n = 0; n < 5; n++) put16(w, 0x14030 + 6 * n, buttons[rnd() % 12]);   /* the pads' last words */
    } else {                                                            /* MenuCursorMove, OptionsTask */
        put16(w, 0x14020, rnd() % 2);                                   /* the lowest and highest row */
        put16(w, 0x1401E, 1 + rnd() % 3);
        put16(w, 0x1402E, buttons[rnd() % 12]);
        put16(w, 0x14034, buttons[rnd() % 12]);
        put16(w, 0x1404E, rnd() % 3 ? 0 : rnd() % 4);                   /* the repeat timer */
        w[0x14004] = rnd() % 4 == 0;
        w[0x70] = 0xC7; w[0x71] = 0x1C; w[0x72] = 0;
        put16(w, 0x1CC7, rnd() % 4);
        w[0x14026] = rnd(); w[0x14027] = rnd();
        s->cpu.x = 0x40 * (1 + rnd() % 8);
        s_fuzz_x = s->cpu.x;
    }
}

/* scene_tasks.cpp: the records of the scene tasks (a list of a few, in any order of priority, or full, or
 * empty), the animation script and its pieces in RAM (a random pointer would land where the interpreter reads
 * open bus), the sprite buffer's cursor and any bits it holds */
/* (the ending's tasks insert several records: a full list would never return) */
static int s_scene_tasks_few;
static void fuzz_profile_scene_tasks(Snes *s, const Hook *h)
{
    uint8_t *w = s->wram, *r = w + 0x10000;
    static const uint16_t codes[] = { 0x1005, 0x1055, 0x1109, 0x2550, 0x7981, 0x0A1E };
    int count = (!s_scene_tasks_few && rnd() % 5 == 0) ? 63 : rnd() % 7;
    for (int n = 0; n < 0x1000; n++) r[n] = 0;
    /* the head and tail, then `count` records (a free slot is a record whose code is 0) */
    put16(r, 0x40, 0x7981); r[0x42] = 0xCC; r[0x43] = 0; put16(r, 0x44, 0); put16(r, 0x46, 0x80);
    put16(r, 0x80, 0x7981); r[0x82] = 0xCC; r[0x83] = 0xFF; put16(r, 0x84, 0x40); put16(r, 0x86, 0xFFFF);
    uint16_t last = 0x40;
    for (int n = 0; n < count && n < 61; n++) {
        uint16_t at = 0xC0 + 0x40 * n;
        put16(r, at, codes[rnd() % 6]); r[at + 2] = 0xCC; r[at + 3] = 0x10 + rnd() % 0xE0;
        /* linked in after `last` (the list's own order is not checked by the original either) */
        put16(r, at + 4, last); put16(r, at + 6, 0x80); put16(r, last + 6, at); put16(r, 0x84, at);
        last = at;
    }
    uint16_t rec = 0x40 * (1 + rnd() % 6);
    s->cpu.x = rec; s_fuzz_x = rec;
    put16(r, rec + 0x11, rnd()); put16(r, rec + 0x14, rnd());
    uint8_t *tab = r + 0x6000;
    unsigned frames = 1 + rnd() % 3;
    for (unsigned f = 0; f < frames; f++) {
        uint16_t piece = (uint16_t)(0x6100 + 0x40 * f);
        tab[4 * f] = piece; tab[4 * f + 1] = piece >> 8; tab[4 * f + 2] = 0x7F; tab[4 * f + 3] = 1 + rnd() % 3;
        r[piece] = rnd() % 4;
        for (unsigned k = 0; k < 4 * 3; k++) r[piece + 1 + k] = rnd();
    }
    r[rec + 0x08] = 0x00; r[rec + 0x09] = 0x60; r[rec + 0x0A] = 0x7F;
    r[rec + 0x0B] = frames; r[rec + 0x0C] = rnd() % frames; r[rec + 0x0D] = rnd() % 3; r[rec + 0x0E] = rnd();
    put16(r, 0x4000, 0x3000 + 4 * (rnd() % 8)); r[0x4002] = 0x7E;      /* the sprite buffer's cursor */
    if (rnd() % 8 == 0) put16(r, 0x4000, 0x23F4 + 4 * (rnd() % 2));
    for (int k = 0; k < 0x20; k++) w[0x2400 + k] = rnd();
    s->cpu.db = (rnd() & 1) ? 0x80 : 0x00;
    if (!strcmp(h->name, "AnimStart")) {
        /* a script in RAM or in the ROM: the frame count, then the frames */
        uint8_t *sc = r + 0x6400;
        sc[0] = 1 + rnd() % 3; for (int k = 1; k < 16; k++) sc[k] = rnd();
        if (rnd() & 1) { w[0x6A] = 0x00; w[0x6B] = 0x64; w[0x6C] = 0x7F; }
        else { uint32_t a = fuzz_rom_address(); w[0x6A] = a; w[0x6B] = a >> 8; w[0x6C] = a >> 16; }
    } else if (!strcmp(h->name, "AnimDrawPieces")) {
        /* the record's pointer leads to a pointer to the pieces' list: three bytes in RAM */
        uint8_t *pp = r + 0x6500;
        uint16_t piece = 0x6100; pp[0] = piece; pp[1] = piece >> 8; pp[2] = 0x7F;
        r[rec + 0x08] = 0x00; r[rec + 0x09] = 0x65; r[rec + 0x0A] = 0x7F;
        r[piece] = 1 + rnd() % 3;
    } else if (!strcmp(h->name, "FindRecord")) {
        put16(w, 0x6A, rnd() % 3 ? codes[rnd() % 6] : rnd());
    } else if (!strncmp(h->name, "RecInsert", 9)) {
        w[0x6A] = rnd(); w[0x6B] = rnd(); w[0x6C] = 0xCC;
        w[0x40] = rnd() % 4 ? 0x80 : rnd() % 0xFF;   /* (255 would walk off the list tail: the ROM never returns) */
    }
}

/* a stage or a battle of the game, one with free cells and enough soft blocks */
static void fuzz_some_stage(uint8_t *w)
{
    static const uint16_t battles[] = { 0x8001, 0xA001, 0x9000 };
    int battle = rnd() & 1;
    put16(w, 0xB9, battle ? battles[rnd() % 3] : 0x0001);
    put16(w, 0x1A, battle ? rnd() % 12 : (1 + rnd() % 5) << 4 | rnd() % 8);
    put16(w, 0xD6, rnd()); put16(w, 0x32, rnd());
}
static void fuzz_profile_stage_items(uint8_t *w)
{
    static const uint16_t tiles[] = { 0, 0, 0x43, 0xC1, 0xC2, 0xC2, 0xC2, 0x82 }, floors[] = { 0, 0, 0x41, 0xC9 };
    fuzz_some_stage(w);
    put16(w, 0x5F01, 8); put16(w, 0x5EFB, 0x17);
    for (unsigned g = 0; g < 0x1000; g += 2) {
        put16(w, 0x1C000 + g, tiles[rnd() % 8]); put16(w, 0x1D000 + g, floors[rnd() % 4]); put16(w, 0x18000 + g, rnd() & 1 ? 0xFFFF : 0);
        put16(w, 0x1A000 + g, rnd()); put16(w, 0x1B000 + g, rnd());
    }
}

/* the objects and the special cells of a stage: some of the slots taken, cells of all kinds */
static void fuzz_profile_stage_cells(uint8_t *w)
{
    static const uint16_t tiles[] = { 0x64, 0x6E, 0x68, 0x69, 0x74, 0x6B, 0xF5, 0x6A };
    put16(w, 0xB9, 1); put16(w, 0x1A, (1 + rnd() % 5) << 4 | rnd() % 8);
    put16(w, 0x5F01, rnd() & 0xFF); put16(w, 0x5EFB, rnd() & 0xFF);
    for (unsigned g = 0; g < 0x2000; g += 2) { put16(w, 0x1C000 + g, rnd() & 1 ? 0xC2 : 0); if (g < 0x1000) put16(w, 0x1D000 + g, 0); }
    for (int i = 0; i < 8; i++) for (int n = rnd() % 4; n > 0; n--) put16(w, 0x1C000 + (rnd() & 0xFFE), tiles[i]);
    put16(w, 0x1D000 + (rnd() % 32 << 7 | (rnd() % 32) << 1) % 0x1000, 0xC9);
    int taken = rnd() % 4 ? rnd() % 30 : 0;
    for (int i = 0; i < 27; i++) put16(w, 0x8500 + 0x100 * i, rnd() % 30 < (unsigned)taken ? 0x9000 : 0);
}

/* the palette fades: some of them running, to colours of the ROM */
static void fuzz_profile_fades(uint8_t *w)
{
    static const uint16_t frames[] = { 0, 1, 2, 4, 8, 0x40, 0x100 };
    put16(w, 0x1C7A, rnd() & 1 ? frames[rnd() % 7] : rnd());
    for (int n = 0; n < 16; n++) {
        uint8_t *f = w + 0x11000 + 8 * n;
        f[0] = rnd() & 0xFE; f[1] = rnd() % 9; f[2] = rnd() % 0x21; f[3] = rnd() % 3 ? 0 : 1;
        put16(f, 4, 0x20 * n); f[6] = 0xF8 + rnd() % 4; f[7] = 0xC8;
        for (int i = 0; i < 16; i++) put16(w, 0x2420 + 0x20 * n + 2 * i, rnd());
    }
    put16(w, 0x6A, 0xF806); w[0x6C] = 0xC8;
}

/* a stage's and a battle's start: any stage, options and kits, the demo now and then */
static const char *const s_stage_start[] = { "StageReset", "BattleReset", "StageWindow", "StagePlacePlayer", "BattlePlacePlayers", "StageKeepKit" };
static int is_stage_start(const char *name)
{
    for (unsigned i = 0; i < sizeof s_stage_start / sizeof *s_stage_start; i++) if (!strcmp(name, s_stage_start[i])) return 1;
    return 0;
}
static void fuzz_profile_stage_start(uint8_t *w, const char *name)
{
    static const uint16_t flags[] = { 0, 0, 0x4000, 0x0800, 0x4801 };
    int battle = !strncmp(name, "Battle", 6), demo = rnd() % 4 == 0;
    put16(w, 0xB9, (battle ? 0x8000 : 0) | (battle && rnd() & 1 ? 0x2000 : 0) | (demo ? 0x1000 : 0) | flags[rnd() % 5]);
    put16(w, 0x1A, battle ? rnd() % 12 : (1 + rnd() % 5) << 4 | rnd() % 8);
    put16(w, 0x5C6E, rnd() % 4); put16(w, 0x5C54, rnd() % 4);
    put16(w, 0x5F01, rnd() & 0x1FF); put16(w, 0x5EFB, rnd() & 0x1FF);
    put16(w, 0x5DCC, rnd() & 1 ? 0x8003 : 3); put16(w, 0x1C6A, rnd() % 10);
    for (int i = 0; i < 4; i++) put16(w, 0x5C4C + 2 * i, rnd() % 3);
    put16(w, 0x5C58, rnd() % 9); put16(w, 0x5C5C, rnd() & 1);
    put16(w, 0x5C3C, rnd() % 4 ? 0x8000 + 0x100 * (rnd() % 4) : 0xFFFF); put16(w, 0x5C42, rnd() % 6);
    for (int i = 0; i < 32; i++) { w[0x80E0 + i] = rnd(); w[0x5ECE + i] = rnd(); }
    if (rnd() & 1) w[0x8001] ^= 8;
}

static Snes s_fuzz_backup;   /* the machine before the forced call */
/* scene_graphics.cpp: a list of pointers in WRAM that lead into the ROM (palettes: any ROM address; banks: the
 * ROM's run-length banks need real data, so the lists point at the scenes' own), a source for the copies */
static void fuzz_profile_scene_graphics(Snes *s, const Hook *h)
{
    uint8_t *w = s->wram, *r = w + 0x10000;
    s->cpu.db = (rnd() & 1) ? 0x80 : 0x00;
    s->cpu.x = 0x40 * (1 + rnd() % 8);
    if (!strcmp(h->name, "SceneBanks")) {
        static const uint32_t lists[] = { 0xCC70FD, 0xCC715F, 0xCC71D1 };   /* the scenes' own bank lists */
        uint32_t p = lists[rnd() % 3];
        w[0x70] = p; w[0x71] = p >> 8; w[0x72] = p >> 16;
    } else if (!strcmp(h->name, "ScenePalettes")) {
        uint32_t p = rnd() & 1 ? 0xCC7039 : 0xCC71A1;
        w[0x70] = p; w[0x71] = p >> 8; w[0x72] = p >> 16;
    } else if (!strcmp(h->name, "SceneBankUpload")) {
        uint32_t p = fuzz_rom_address();
        w[0x6A] = p; w[0x6B] = p >> 8; w[0x6C] = p >> 16;
        put16(w, 0x40, (rnd() & 7) << 12);
    } else if (!strcmp(h->name, "SceneNibbles") || !strcmp(h->name, "SceneRows")) {
        uint32_t p = rnd() & 1 ? 0xC7D906 : fuzz_rom_address();
        w[0x6A] = p; w[0x6B] = p >> 8; w[0x6C] = p >> 16;
    }
    (void)r;
}

/* ending_*.cpp, the ending's tasks (CC:37B5-41D4): a task record with its animation (as the scene tasks' list), small
 * waits so the steps happen, the fade flag, the frame and scroll words, the wheel's zoom and angle, the credits'
 * text at its real place in the ROM, the shower's sprite on or near the screen */
static void fuzz_profile_ending(Snes *s, const Hook *h)
{
    uint8_t *w = s->wram, *r = w + 0x10000;
    s_scene_tasks_few = 1;
    fuzz_profile_scene_tasks(s, h);
    s_scene_tasks_few = 0;
    uint16_t rec = s->cpu.x;
    static const uint16_t zooms[] = { 0x2000, 0x1000, 0x0800, 0x07FF, 0x0400, 0x0200, 0x0100, 0x00FF, 0x0040, 0x003F, 0x0020, 0x0300, 0x0600 };
    static const uint16_t places[] = { 0x80, 0xFEF, 0xFF0, 0x10F, 0x110, 0x00, 0xFFF0, 0x7F, 0x200, 0x8000 };
    put16(r, rec + 0x20, rnd() % 3 == 0 ? 1 : rnd() % 4 == 0 ? 0 : 1 + rnd() % 0x100);
    put16(r, rec + 0x22, rnd() % 3 == 0 ? 1 : 1 + rnd() % 0x40);
    w[0x4004 + 0x10000] = rnd() % 3 == 0;
    put16(r, 0x4006, rnd() % 3 == 0 ? (unsigned)rnd() & ~1u : (unsigned)rnd());
    put16(r, 0x4022, rnd());
    put16(r, 0x4024, rnd() % 2 ? 7 + 8 * (rnd() & 0xFF) : rnd());
    put16(r, rec + 0x30, zooms[rnd() % 13]);
    put16(r, rec + 0x32, rnd() % 0x169);
    put16(r, rec + 0x14, rnd() % 4 ? rnd() % 0x400 : rnd());
    if (!strcmp(h->name, "EndingCreditsType")) {
        uint16_t at = 0x81E4 + rnd() % 0x320;
        put16(r, rec + 0x30, at); r[rec + 0x32] = 0xCC; r[rec + 0x33] = 0;
        put16(r, rec + 0x34, rnd() & 0x3FFF); put16(r, rec + 0x36, rnd() & 0x3FFF);
        put16(r, 0x4006, rnd() & ~1u);
        put16(r, 0x4024, rnd() % 4 ? 7 + 8 * (rnd() & 0xFF) : rnd());
    }
    if (!strcmp(h->name, "EndingCastFly")) {
        put16(r, rec + 0x22, rnd() % 4 ? rnd() % 0x300 - 0x180 : rnd());
        put16(r, rec + 0x24, rnd() % 4 ? rnd() % 0x300 - 0x180 : rnd());
        put16(r, rec + 0x30, rnd() % 3 == 0 ? 0 : 1 + rnd() % 0x20);
        put16(r, rec + 0x11, places[rnd() % 10]); put16(r, rec + 0x14, places[rnd() % 10]);
        r[rec + 0x10] = rnd(); r[rec + 0x13] = rnd();
    }
    if (!strcmp(h->name, "EndingEpilogue")) put16(r, rec + 0x24, rnd() % 3 ? rnd() % 0x200 : 0);
    s->cpu.db = (rnd() & 1) ? 0x80 : 0x00;
}

/* scroll.cpp: the camera. Player 1 near the edges of the screen (the game keeps it between $60 and $A0, so a step
 * moves it past one at a time), the origin anywhere in its limits (at one now and then), the last frame's
 * position the same or a few pixels off, a frozen camera now and then, world 5 and the others. */
static void fuzz_profile_camera(Snes *s, const Hook *h)
{
    uint8_t *w = s->wram;
    (void)h;
    static const uint16_t edges[] = { 0x5F, 0x60, 0x61, 0x9F, 0xA0, 0xA1, 0xA2, 0x30, 0xD0, 0x80 };
    for (int axis = 0; axis < 2; axis++) {
        uint16_t lo = rnd() % 0x40, hi = lo + 1 + rnd() % 0x80;
        uint16_t origin = rnd() % 5 == 0 ? lo : rnd() % 5 == 0 ? hi : lo + rnd() % (hi - lo + 1);
        uint16_t pos = rnd() % 4 ? edges[rnd() % 10] : rnd() % 0x100;
        uint16_t seen = rnd() % 4 == 0 ? pos : (uint16_t)(pos + rnd() % 17 - 8);
        put16(w, axis ? 0x5D2E : 0x5D2C, lo); put16(w, axis ? 0x5D36 : 0x5D34, hi);
        put16(w, axis ? 0x5EFB : 0x5F01, origin);
        put16(w, axis ? 0x8018 : 0x8010, pos); put16(w, axis ? 0x5D3A : 0x5D38, seen);
        put16(w, axis ? 0x5D22 : 0x5D26, rnd() % 6); put16(w, axis ? 0x5D24 : 0x5D28, rnd() % 4 ? 0 : rnd());
    }
    w[0x80CC] = rnd(); w[0x80C0] = rnd();
    put16(w, 0x5DE8, rnd() % 6 == 0);
    put16(w, 0x5D2A, rnd() % 3 ? 0 : (rnd() & 0xF00));
    put16(w, 0x5F0B, rnd()); put16(w, 0x5EFF, rnd());
    put16(w, 0x5D26, rnd() % 6); put16(w, 0x5D28, rnd() % 3 ? 0 : rnd());
    put16(w, 0x1A, (rnd() % 3 ? 4 : rnd() % 6) << 4 | (rnd() % 4 == 0 ? 7 : rnd() % 8));
}

/* hurry_up.cpp: the clock at 0:38 or anywhere near, the warning's state, the object's slide near its end. */
static void fuzz_profile_hurry_up(Snes *s, const Hook *h)
{
    uint8_t *w = s->wram;
    (void)h;
    static const uint16_t states[] = { 0, 0, 1, 0x8000, 0x8000, 0x8001 };
    put16(w, 0x5E34, states[rnd() % 6]);
    put16(w, 0x5E04, rnd() % 6 ? 0 : 1 + rnd() % 3);
    put16(w, 0x5E06, rnd() % 4 ? 3 : rnd() % 6);
    put16(w, 0x5E08, rnd() % 4 ? 8 : rnd() % 10);
    put16(w, 0x5C54, rnd() % 6 ? rnd() % 4 : 4);
    put16(w, 0xF010, rnd() % 2 ? 0x1A2 + 2 * (rnd() % 3) : 0x140 + rnd() % 0x100);
    put16(w, 0xF000, rnd() % 2 ? 0x9000 : 0);
}

/* extra_objects.cpp: slots in use or not, their animation timers over or not; the script is the warning's. */
static void fuzz_profile_extra_objects(Snes *s, const Hook *h)
{
    uint8_t *w = s->wram;
    (void)h;
    for (unsigned k = 0; k < 16; k++) {
        uint8_t *o = w + 0xF000 + 0x100 * k;
        memset(o, 0, 0x100);
        if (rnd() % 3 == 0) continue;
        put16(o, 0, 0x9000); put16(o, 4, 0x0C00); put16(o, 0x10, 0x140); put16(o, 0x18, 0x70);
        put16(o, 0x0C, rnd() % 3 ? 0 : (rnd() % 2 ? 0x0FFF : 1 + rnd() % 3));
        o[0x90] = 0x80; o[0x91] = 0x2C; o[0x92] = 0xC2;
    }
    put16(w, 0x2820, 0x1234);
}

/* lasting_throw.cpp: battle or not, a thrower with the lasting bit or not, a bomb record with any fuse. */
static void fuzz_profile_lasting_throw(Snes *s, const Hook *h)
{
    uint8_t *w = s->wram;
    (void)h;
    put16(w, 0xB9, rnd() % 4 ? 0x8000 : 0);
    put16(w, 0x6A, 0x8500); w[0x6C] = 0x7E;
    put16(w, 0x8552, rnd() % 2 ? 0x0010 | (rnd() & 0x20) : rnd() & 0x2F);
    unsigned bomb = 0x2000 + 0x100 * (rnd() % 8);
    put16(w, 0x7C, bomb); w[0x7E] = 0x7F;
    w[0x10000 + bomb + 4] = rnd() % 3 ? rnd() % 0x60 : 0x37 + rnd() % 3;
}

/* next_stage.cpp: any world and stage, and the numbers at the edges. */
static void fuzz_profile_next_stage(Snes *s, const Hook *h)
{
    uint8_t *w = s->wram;
    (void)h;
    static const uint16_t edges[] = { 0x07, 0x17, 0x47, 0x57, 0x58, 0x5F, 0x0F, 0x4E, 0x56 };
    put16(w, 0x1A, rnd() % 2 ? edges[rnd() % 9] : (rnd() % 6) << 4 | (rnd() % 16));
}

/* enemy_stun.cpp: an enemy and its partner, with random fields; the link points at the partner. */
static void fuzz_profile_enemy_stun(Snes *s, const Hook *h)
{
    uint8_t *w = s->wram;
    (void)h;
    for (unsigned i = 0; i < 0x200; i++) w[0x8500 + i] = rnd();
    put16(w, 0x6A, 0x8500); w[0x6C] = 0x7E;
    put16(w, 0x8560, rnd() & 0xFFFF);
    put16(w, 0x8562, 0x8600);
}

/* stage_intro.cpp: any stage, the screen often fully lit, the slide's progress and wait in their range, and
 * the picture's object as the setup leaves it. */
static void fuzz_profile_stage_intro(Snes *s, const Hook *h)
{
    uint8_t *w = s->wram;
    (void)h;
    w[0x1A] = (rnd() % 5) << 4 | (rnd() % 8);
    w[0x30] = rnd() % 3 ? 0x0F | (rnd() & 0xF0) : rnd();
    put16(w, 0x85C0, rnd() % 8);
    put16(w, 0x85C2, 0x70 + rnd() % 0x20);
    put16(w, 0x8510, rnd() % 4 ? 0x60 + rnd() % 0x180 : 0x1B0 + 0x10 * (rnd() % 3));
    memset(w + 0x8500, 0, 0x100);
    put16(w + 0x8500, 0, 0x9000); put16(w + 0x8500, 4, 0x0C00);
    put16(w + 0x8500, 0x10, 0x140); put16(w + 0x8500, 0x18, 0x70);
    unsigned stage = w[0x1A];
    for (unsigned i = 0; i < 3; i++) w[0x8590 + i] = PeekLong8(0xC1D056 + 3 * stage + i);   /* its sprite script */
    put16(w + 0x8500, 0x6A, PeekLong16(0xC1CF96 + 2 * stage) << 1);
}

/* switch_panels.cpp: a list of 1-4 panels on real cells, lit or not, their cells showing the lit tile or not
 * (the first entry's state may say none or all lit); the objects' list with the five players and up to three
 * enemies of kind $8F or another, standing on cells with hit points. */
static void fuzz_profile_switch_panels(Snes *s, const Hook *h)
{
    uint8_t *w = s->wram;
    (void)h;
    unsigned n = 1 + rnd() % 4;
    for (unsigned k = 0; k < n; k++) {
        uint16_t cell = 0x80 * (1 + rnd() % 28) + 2 * (1 + rnd() % 28);
        put16(w, 0x5AD4 + 8 * k, rnd() % 3 ? 0x8000 : 0);
        put16(w, 0x5AD6 + 8 * k, cell);
        put16(w, 0x1C000 + cell, rnd() % 3 ? 0x6F : 0x0A);
    }
    put16(w, 0x5AD4 + 8 * n, 0xFFFF);
    if (rnd() % 8 == 0) put16(w, 0x5AD4, 0xFFFF);
    else if (rnd() % 8 == 0) put16(w, 0x5AD4, 0x4000 | (rnd() & 0x8000));
    for (unsigned k = 0; k < 5; k++) put16(w, 0x2620 + 2 * k, 0x8000 + 0x100 * k);
    unsigned enemies = rnd() % 4;
    for (unsigned k = 0; k < enemies; k++) {
        uint16_t at = 0x8500 + 0x100 * k;
        uint8_t *o = w + at;
        uint16_t cell = 0x80 * (1 + rnd() % 28) + 2 * (1 + rnd() % 28);
        memset(o, 0, 0x100);
        put16(o, 0, 0x8000); put16(o, 0x7E, rnd() % 4 ? 0x8F : 0x8A);
        o[0x43] = 1 + rnd() % 3; put16(o, 0xA8, cell);
        put16(o, 0x10, 0x20 + rnd() % 0xB0); put16(o, 0x18, 0x20 + rnd() % 0x90);
        put16(w, 0x262A + 2 * k, at);
    }
    put16(w, 0x262A + 2 * enemies, 0xFFFF);
}

/* tile_animation.cpp: 1-4 records of the animated tiles (held, due or counting down, with their loop marker
 * near the cursor, fuse records now and then), the list ended, the fuse cells, the mode (battle or not), a
 * picture made ready to send or not */
static void fuzz_profile_tile_animation(Snes *s, const Hook *h)
{
    uint8_t *w = s->wram;
    (void)h;
    memset(w + 0x2BF0, 0xFF, 0x400);
    w[0x7F] = 0xF0; w[0x80] = 0x2B; w[0x81] = 0x7E; w[0x7E] = 0x7E;   /* (TileAnimUpdate points them at the list) */
    unsigned n = 1 + rnd() % 4;
    for (unsigned k = 0; k < n; k++) {
        uint8_t *r = w + 0x2BF0 + 0x20 * k;
        memset(r, 0, 0x20);
        r[0] = (rnd() % 4 == 0 ? 0x80 : 0) | (rnd() % 5 == 0 ? 2 : 0) | (rnd() % 3 == 0 ? 1 : 0);
        r[1] = rnd() % 0x40; r[2] = 1 + rnd() % 4; r[3] = rnd() % 4;
        unsigned frames = 1 + rnd() % 6;
        for (unsigned f = 0; f < frames; f++) r[0x10 + f] = rnd() % 0x20;
        r[0x10 + frames] = 0xFE;
        r[4] = rnd() % 3 == 0 ? 0x10 + frames - 1 : 0x10 + rnd() % (frames + 1);
    }
    w[0x2BF0 + 0x20 * n] = 0xFF;
    put16(w, 0xB9, rnd() % 3 ? 0 : 0x8000);
    unsigned fuses = rnd() % 4;
    for (unsigned k = 0; k < fuses; k++) { put16(w, 0x30F0 + 4 * k, 0x80 * (1 + rnd() % 28) + 2 * (1 + rnd() % 28)); put16(w, 0x30F2 + 4 * k, 0x50); }
    put16(w, 0x30F0 + 4 * fuses, 0xFFFF);
    w[0x5EEE] = rnd() % 3 != 0;
    for (unsigned k = 0; k < 2; k++) {
        uint8_t *p = w + 0x5EEF + 5 * k;
        put16(p, 0, 0x4000 + rnd() % 0x400); put16(p, 2, 0x4828 + 0x20 * (rnd() % 0x80)); p[4] = 0x7E;
    }
    s->cpu.db = (rnd() & 1) ? 0x80 : 0x00;
}

/* The field's border on its four sides: some looks ahead go on until they meet it. */
static void fuzz_field_border(uint8_t *w)
{
    for (int i = 0; i < 32; i++) {
        for (uint32_t map = 0x1C000; map <= 0x1D000; map += 0x1000) {   /* the tiles, and the items under them */
            put16(w, map + 2 * i, 0xC6); put16(w, map + 0xF80 + 2 * i, 0xC6);
            put16(w, map + 0x80 * i, 0xC6); put16(w, map + 0x3E + 0x80 * i, 0xC6);
        }
    }
}

static void fuzz_profile(Snes *s, const Hook *h)
{
    uint8_t *w = s->wram;
    s_fuzz_x = -1;
    if (!strcmp(h->name, "BombButtons") || !strcmp(h->name, "BombReturned") || !strcmp(h->name, "BombClearMarks")) { fuzz_profile_bomb_buttons(w, h->name); return; }
    if (!strcmp(h->name, "BombMoves") || !strcmp(h->name, "ItemFlies") || !strcmp(h->name, "BombSkipsHoles") || !strcmp(h->name, "PlayerKnockDown") || !strcmp(h->name, "PlayerThrowsOffDisease")) { fuzz_profile_moving_bomb(w, h->name); return; }
    if (!strcmp(h->name, "ObjectKindUpdate") || !strcmp(h->name, "PlayerSuffers") || !strcmp(h->name, "PlayerStopsInCell") || !strcmp(h->name, "PlayerPushedOff") || !strcmp(h->name, "PlayerLeavesSolidCell")) { fuzz_profile_object_kind(w, h->name); return; }
    if (!strcmp(h->name, "BattleArena") || !strcmp(h->name, "PlayerOnArenaFloor") || !strcmp(h->name, "PlayerInArena") || !strcmp(h->name, "PlayerJumps")) { fuzz_profile_arena(s, h->name); return; }
    if (!strcmp(h->name, "StagePlayerFrame") || !strcmp(h->name, "PlayerOnSpring") || !strcmp(h->name, "PlayerOffSpring") || !strcmp(h->name, "PlayerMindsBelts")) { fuzz_profile_stage_frame(s, h->name); return; }
    if (!strcmp(h->name, "ComputerPlayer")) { fuzz_profile_computer_player(w); return; }
    if (!strcmp(h->name, "StageThinBlocks") || !strcmp(h->name, "StageHideItems")) { fuzz_profile_stage_items(w); return; }
    if (!strncmp(h->name, "StageLoad", 9) || !strcmp(h->name, "StageBuildField")) { fuzz_some_stage(w); return; }
    if (!strcmp(h->name, "StageSpawnObjects") || !strcmp(h->name, "StageExitGate") || !strcmp(h->name, "StageFindCells")) { fuzz_profile_stage_cells(w); return; }
    if (is_stage_start(h->name)) { fuzz_profile_stage_start(w, h->name); return; }
    if (!strcmp(h->name, "BattleFrame")) {
        /* the battle as it stands: the game takes over some players, whatever they press, on a dark screen too */
        memcpy(w, s_fuzz_backup.wram, sizeof s->wram);   /* (no junk object: every one is animated and drawn) */
        for (unsigned g = 0; g < 0x1000; g += 2)         /* (before the battle has its map: floor everywhere, a wall round it) */
            if (!(w[0x1A000 + g] | w[0x1A001 + g])) put16(w, 0x1A000 + g, 0x1602);
        for (int i = 0; i < 32; i++) { put16(w, 0x1C000 + 2 * i, 0xC1); put16(w, 0x1CF80 + 2 * i, 0xC1); put16(w, 0x1C000 + 0x80 * i, 0xC1); put16(w, 0x1C03E + 0x80 * i, 0xC1); }
        for (int i = 0; i < 4; i++) {
            uint8_t *o = w + 0x8000 + 0x100 * i;
            o[4] = (o[4] & ~1) | (rnd() & 1); o[0x6F] = (o[0x6F] & 0xF0) | (rnd() & 1 ? 0 : 1 << rnd() % 4); o[0x6E] ^= rnd() & 1 ? 0x80 : 0;
            put16(o, 0xD2, rnd() % 9); put16(o, 0xD8, rnd() % 3 ? 0x80 : 0);
            put16(w, 0x500 + 0x100 * i, rnd() & 1 ? 0xFFFF : 0x100 << rnd() % 4); put16(w, 0x502 + 0x100 * i, rnd() % 4); put16(w, 0x504 + 0x100 * i, 0xFFFF);
        }
        put16(w, 0x32, rnd()); w[0x30] = rnd() % 6 ? 0x0F : rnd() & 0x8F;
        return;
    }
    if (!strncmp(h->name, "TileAnim", 8)) { fuzz_profile_tile_animation(s, h); return; }
    if (!strcmp(h->name, "StageIntroPlace") || !strcmp(h->name, "StageIntroPalette")
        || !strcmp(h->name, "StageIntroSlide") || !strcmp(h->name, "StageIntroDraw")) {
        fuzz_profile_stage_intro(s, h);
        return;
    }
    if (!strncmp(h->name, "HurryUp", 7)) { fuzz_profile_hurry_up(s, h); return; }
    if (!strncmp(h->name, "ExtraObjects", 12)) { fuzz_profile_extra_objects(s, h); return; }
    if (!strncmp(h->name, "LastingThrow", 12)) { fuzz_profile_lasting_throw(s, h); return; }
    if (!strncmp(h->name, "NextStage", 9)) { fuzz_profile_next_stage(s, h); return; }
    if (!strncmp(h->name, "EnemyStun", 9)) { fuzz_profile_enemy_stun(s, h); return; }
    if (!strncmp(h->name, "SwitchPanels", 12)) { fuzz_profile_switch_panels(s, h); return; }
    if (!strncmp(h->name, "Camera", 6)) { fuzz_profile_camera(s, h); return; }
    if (!strcmp(h->name, "FieldItemsNext")) { fuzz_profile_field_items(w); return; }
    if (!strncmp(h->name, "PlayerUpdate", 12)) { fuzz_profile_player_update(w, h->name); return; }
    if (!strncmp(h->name, "Blocks", 6)) { fuzz_profile_blocks(w, h->name); return; }
    if (!strncmp(h->name, "SceneRandom", 11)) { put16(w, 0x14008, rnd() % 0x37); g_cpu->y = rnd() & 0x7FFF; return; }
    if (!strncmp(h->name, "Fades", 5)) { fuzz_profile_fades(w); return; }
    if (!strncmp(h->name, "Sun", 3)) { fuzz_profile_boss(s, h); return; }
    if (!strncmp(h->name, "Final", 5)) { fuzz_profile_final(s, h); return; }
    if (!strncmp(h->name, "Bouncer", 7)) { fuzz_profile_bouncer(s, h); return; }
    if (is_drop_hook(h->name)) { fuzz_profile_drop(s, h); return; }
    if (is_boss_callee(h->name)) { fuzz_profile_boss_callee(s, h); return; }
    if (!strncmp(h->name, "Palette", 7)) {
        /* palette.cpp: a battle (12 stages), a team battle or a stage of the normal game (5 worlds of 8
         * levels), the characters, golden players, diseases, and the blink's state and waits */
        static const uint16_t modes[] = { 0, 0, 0x8000, 0xA000 };
        uint16_t mode = modes[rnd() % 4];
        w[0xB9] = mode; w[0xBA] = mode >> 8;
        w[0x1A] = mode ? rnd() % 12 : rnd() % 6 == 0 ? 5 : (rnd() % 6) << 4 | rnd() % 8; w[0x1B] = 0;
        w[0x1C000 + 2 * (rnd() % 0x400)] = rnd() & 1 ? 0x64 : 0;   /* a light switch */
        w[0x32] |= rnd() % 4 != 0;
        uint16_t blink = rnd(); w[0x5C60] = blink; w[0x5C61] = blink >> 8;
        for (int n = 0; n < 4; n++) {
            w[0x5C44 + 2 * n] = rnd() % 16; w[0x5C45 + 2 * n] = 0;
            w[0x5C64 + 2 * n] = rnd() % 3; w[0x5C65 + 2 * n] = 0;
            w[0x8005 + 0x100 * n] = rnd() & 1;
            w[0x80F5 + 0x100 * n] = rnd() & 1 ? rnd() : 0;
        }
        w[0x5C62] = rnd() & 1; w[0x5C63] = 0;
        s->cpu.db = (rnd() & 1) ? 0x80 : 0x00;
        return;
    }
    if (!strncmp(h->name, "Screen", 6) || !strcmp(h->name, "PadsUpdate") || !strcmp(h->name, "RandomNextFrame")) {
        /* screen.cpp, pads.cpp, random.cpp: any stage of the normal game or a battle, the machines of
         * worlds 2 and 5, the brightness, a player that cannot move, any buttons in a script */
        static const uint16_t modes[] = { 0, 0, 0, 0x8000, 0x0800 };
        static const uint16_t times[] = { 0, 0x3F, 0x40, 0x100, 0x24F, 0x250, 0x300 };
        uint16_t mode = modes[rnd() % 5], time = times[rnd() % 7];
        w[0xB9] = mode; w[0xBA] = mode >> 8;
        w[0x1A] = (1 + rnd() % 5) << 4 | rnd() % 8; w[0x1B] = 0;
        w[0x5D5C] = rnd() & 1; w[0x5D5E] = time; w[0x5D5F] = time >> 8;
        w[0x5AAC] = rnd() & 1; w[0x5E2C] = rnd() % 3; w[0x5E2D] = 0;
        w[0x30] = rnd() % 16; w[0x31] = 0; w[0x5E32] = rnd() % 4; w[0x5E33] = 0;
        w[0x38] = rnd() & 0x0F; w[0x39] = 0;
        for (int i = 0; i < 12; i++) w[0x5EF9 + i] = rnd();
        uint16_t script = rnd() & 1 ? rnd() : 0;
        w[0x1C76] = script; w[0x1C77] = script >> 8; w[0x1000] = rnd() & 1;
        for (int n = 0; n < 4; n++) {
            w[0x8001 + 0x100 * n] = rnd() % 4 ? 0x80 : 0x88;
            w[0x8004 + 0x100 * n] = rnd() % 4 == 0;
            w[0x8052 + 0x100 * n] = rnd() % 4 == 0;
        }
        w[0xD6] = rnd(); w[0xD7] = rnd(); w[0x5C3A] = 0; w[0x5C3B] = rnd() & 3;
        if (!strcmp(h->name, "ScreenMode")) s->cpu.a = rnd() % 8;
        s->cpu.db = (rnd() & 1) ? 0x80 : 0x00;
        return;
    }
    if (!strncmp(h->name, "Match", 5)) {
        /* match.cpp: battles, team battles, demos, battles that are over; players dead, locked or on one
         * cell, any disease and powers; clocks near their ends */
        static const uint16_t modes[] = { 0, 0x1000, 0x8000, 0x8000, 0xA000, 0xA000, 0x9000, 0xC000 };
        static const uint16_t clocks[] = { 0, 1, 2, 0xFFFF, 0x100 };
        uint16_t v = modes[rnd() % 8]; w[0xB9] = v; w[0xBA] = v >> 8;
        w[0x1A] = rnd() % 12; w[0x1B] = 0;
        static const uint16_t words[] = { 0x5C56, 0x5C6C, 0x5E5C, 0x00BE };
        for (int i = 0; i < 4; i++) { v = clocks[rnd() % 5]; w[words[i]] = v; w[words[i] + 1] = v >> 8; }
        w[0x5C5E] = rnd(); w[0x5C5F] = 0; w[0x5C5C] = rnd() & 1; w[0x5C5D] = 0;
        v = rnd() % 5; w[0x5C3C] = v == 4 ? 0xFF : v; w[0x5C3D] = v == 4 ? 0xFF : 0;
        if (rnd() % 3) w[0xC3] = w[0xC4] = 0;
        for (int n = 0; n < 4; n++) {
            uint8_t *p = w + 0x8000 + 0x100 * n;
            p[1] = rnd() % 3 ? 0x80 : 0x88;
            p[3] = rnd() % 4 ? 0 : 0x40;
            p[0x52] = rnd() % 5 == 0;
            v = rnd() & 1 ? 0x0FFF : 3; p[0x0C] = v; p[0x0D] = v >> 8;
            p[0xA8] = (rnd() & 1) * 2; p[0xA9] = 1;
            p[0xF5] = rnd() % 8; p[0xF8] = rnd() % 3; p[0xE0] = rnd() % 8; p[0xE1] = 1 + rnd() % 9; p[0xE2] = 1 + rnd() % 9;
        }
        return;
    }
    if (!strncmp(h->name, "Object", 6)) {
        /* object_motion.cpp, object_list.cpp: a live object with a script of its own (in unused WRAM),
         * speeds, headings and flags of every sort, on and off the screen; a list of live slots */
        static const uint16_t modes[] = { 0, 0, 0x1000, 0x8000 }, timers[] = { 0, 1, 2, 9, 0x0FFF };
        static const uint16_t xs[] = { 0, 0x80, 0xFF, 0x100, 0x10F, 0x110, 0x1E7, 0x1E8, 0x1FF, 0x200, 0xFFF0 };
        static const uint16_t ys[] = { 0, 0x80, 0xEF, 0xF0, 0x1F7, 0x1F8, 0x1FF, 0x200, 0xFFF0 };
        static const uint16_t dirs[] = { 0, 0, 0x100, 0x200, 0x400, 0x800, 0x500, 0xA00, 0x180, 0x10 };
        static const uint8_t starts[] = { 0, 2, 3, 4, 6, 7 };
        static const uint16_t kinds[] = { 0x100, 0x400, 0, 0x90, 0x98, 0x96, 0x85, 0xC1, 0xA4 };
        uint16_t v = modes[rnd() % 4]; w[0xB9] = v; w[0xBA] = v >> 8;
        w[0x1A] = v & 0x8000 ? rnd() % 12 : rnd() % 3 ? (rnd() % 5) << 4 | rnd() % 8 : 2; w[0x1B] = 0;
        w[0x1C] = rnd() % 16; w[0x1D] = 0;
        w[0x5D3C] = 0xFF; w[0x5D3D] = rnd() & 1; w[0x5D3E] = 0xFF; w[0x5D3F] = rnd() & 1;
        v = dirs[rnd() % 8]; w[0x5D2A] = v; w[0x5D2B] = v >> 8;
        for (int i = 0x5D22; i < 0x5D2A; i++) w[i] = rnd();
        /* a record of the ROM: C2:00E9 lists them */
        uint16_t rec = PeekLong16(0xC200E9 + 2 * (rnd() % 12)); w[0x70] = rec; w[0x71] = rec >> 8; w[0x72] = 0xC2;
        uint16_t cur = w[0x6A] | w[0x6B] << 8;
        int listed = 0;
        w[0x2620] = w[0x2621] = 0xFF;
        for (int n = 0; n < 32; n++) {
            uint16_t p = 0x8000 + 0x100 * n;
            uint8_t *o = w + p;
            int live = p == cur ? rnd() % 8 != 0 : rnd() % 3 != 0;
            o[0] = rnd() & 3; o[1] = (live ? 0x80 : 0) | (rnd() & 0x30);
            o[3] = rnd() % 3 ? 0 : 0x80; o[4] = rnd() & 0x20; o[5] = (rnd() & 0x2C) | (rnd() % 5 ? 0 : 0x80);
            o[6] = rnd() & 1 ? 7 : 2; o[7] = 0;
            v = timers[rnd() % 5]; o[0x0C] = v; o[0x0D] = v >> 8;
            o[0x0E] = rnd() & 1; o[0x0F] = rnd() & 0x70;
            v = xs[rnd() % 11]; o[0x10] = v; o[0x11] = v >> 8; v = ys[rnd() % 9]; o[0x18] = v; o[0x19] = v >> 8;
            for (int f = 0x14; f <= 0x1C; f += 8)
                for (int k = 0; k < 4; k++) o[f + k] = 0;
            if (rnd() & 1) { o[0x14] = rnd() % 4; o[0x17] = rnd(); }
            if (rnd() & 1) { o[0x1C] = rnd() % 4; o[0x1F] = rnd(); }
            o[0x50] = rnd() % 4; o[0x51] = 0;
            o[0x68] = 0; o[0x69] = rnd() & 0x80; o[0x6A] = 2 * (rnd() % 10); o[0x6B] = 0;
            v = dirs[rnd() % 10]; o[0x6E] = v; o[0x6F] = v >> 8;
            if (rnd() & 1) { v = dirs[rnd() % 8]; o[0x6C] = v; o[0x6D] = v >> 8; }
            else { o[0x6C] = 0; o[0x6D] = o[0x6F] & 0x0F; }
            v = kinds[rnd() % 9]; o[0x7E] = v; o[0x7F] = v >> 8;
            o[0xB9] = rnd() % 3 ? rnd() % 4 : 0xFF; o[0xBE] = 0; o[0xBF] = rnd() & 0x80;
            o[0xCA] = 0; o[0xCB] = rnd() & 3;
            o[0x70] = 2 * starts[rnd() % 6]; o[0x71] = 0x58; o[0x72] = 0x7E;
            for (int k = 0; k < 4; k++) { o[0x90 + 3 * k] = 0x40 + 0x20 * k; o[0x91 + 3 * k] = 0x58; o[0x92 + 3 * k] = 0x7E; }
            if (live && (n < 5 || rnd() & 1)) {
                w[0x2620 + 2 * listed] = p; w[0x2621 + 2 * listed] = p >> 8; listed++;
                w[0x2620 + 2 * listed] = w[0x2621 + 2 * listed] = 0xFF;
            }
        }
        /* the script: pictures, skips, a jump over the end, waits */
        static const uint16_t script[] = { 0x6000, 0x1234, 0x1005, 0x0000, 0x6000, 0x4321, 0x1FFF, 0x4000, 0x5814, 0x007E, 0x6000, 0x5555, 0x1001 };
        for (int i = 0; i < 13; i++) { w[0x5800 + 2 * i] = script[i]; w[0x5801 + 2 * i] = script[i] >> 8; }
        for (int i = 0x5840; i < 0x58E0; i += 2) { v = 0x5800 + 2 * starts[rnd() % 6]; w[i] = v; w[i + 1] = v >> 8; }
        return;
    }
    if (!strncmp(h->name, "Sprites", 7)) {
        /* sprites.cpp: every listed object gets a picture of 1-5 pieces (in unused WRAM) and a new tile
         * list; players, effects and enemies; hidden, sinking, off screen, any palette */
        static const uint16_t modes[] = { 0, 0x1000, 0x8000, 0xA000 };
        static const uint8_t stages[] = { 0, 2, 7, 0x17, 0x27, 0x40, 0x44, 0x47, 0x0B };
        uint16_t v = modes[rnd() % 4]; w[0xB9] = v; w[0xBA] = v >> 8;
        w[0x1A] = stages[rnd() % 9]; w[0x1B] = 0;
        uint16_t cur = w[0x6A] | w[0x6B] << 8;
        if (rnd() % 3 == 0) { cur = 0x8400 + 0x100 * (rnd() % 8); w[0x6B] = cur >> 8; }
        memset(w + 0x2000, 0, 0x200);
        for (int i = 0; i < 60; i++) if (rnd() % 3 == 0) w[0x2000 + 2 * (0x14 + rnd() % 80)] = 1;
        int listed = rnd() % 12;
        for (int i = 0; i <= listed; i++) {
            v = i == listed ? 0xFFFF : 0x8000 + 0x100 * (i < 4 ? i : i + rnd() % 3 * 4);
            w[0x2620 + 2 * i] = v; w[0x2621 + 2 * i] = v >> 8;
            if (v != 0xFFFF) v |= rnd() & 0xFF;
            w[0x2A70 + 2 * i] = v; w[0x2A71 + 2 * i] = v >> 8;
        }
        for (int i = -1; i < 40; i++) {
            uint16_t p = i < 0 ? cur : (uint16_t)(w[0x2620 + 2 * i] | w[0x2621 + 2 * i] << 8);
            if (p == 0xFFFF) break;
            uint8_t *o = w + p;
            uint16_t pic = 0x5800 + 0x20 * (i + 1);
            int count = 1 + rnd() % 5;
            uint8_t *q = w + pic;
            *q++ = count;
            for (int k = 0; k < count; k++, q += 5) {
                uint16_t tile = rnd() % 4 ? rnd() % 0x3C0 : 0x3C0 + rnd() % 0x40;
                q[0] = rnd(); q[1] = rnd(); q[2] = rnd(); q[3] = (rnd() & 0x80) | tile >> 8; q[4] = tile;
            }
            o[0x79] = pic; o[0x7A] = pic >> 8; o[0x7B] = 0x7E;
            o[1] = rnd() % 6 ? 0x80 : rnd() & 0xA0; o[4] = rnd() % 5 ? 0 : 0x40; o[5] = rnd() % 5 ? rnd() & 1 : 0x80;
            v = rnd() & 1 ? rnd() % 8 : 0xFFFF; o[6] = v; o[7] = v >> 8;
            o[8] = p < 0x8400 ? 0x30 + 8 * (rnd() & 3) : rnd() % 3; o[9] = 0;
            o[0x0E] |= 1; o[0x42] = rnd() % 9; o[0x52] = rnd() & 0x11; o[0x53] = rnd() & 0x11;
            v = rnd() % 0x200; o[0x10] = v; o[0x11] = v >> 8; o[0x18] = rnd(); o[0x19] = 0;
            if (p >= 0x8400) { v = rnd() & 0x3FF; o[0x88] = v; o[0x89] = v >> 8; }
            o[0x7E] = i < 0 ? o[0x7E] : p < 0x8500 ? 0 : rnd() % 3 ? 0x80 : 0;
        }
        return;
    }
    if (!strncmp(h->name, "Ending", 6)) { fuzz_profile_ending(s, h); return; }
    if (!strncmp(h->name, "Menu", 4)) { fuzz_profile_menu(s, h); return; }
    if (!strncmp(h->name, "Scene", 5) && (!strcmp(h->name, "SceneBanks") || !strcmp(h->name, "ScenePalettes") || !strcmp(h->name, "SceneBankUpload") ||
        !strcmp(h->name, "SceneNibbles") || !strcmp(h->name, "SceneRows") || !strcmp(h->name, "SceneClearScroll") || !strcmp(h->name, "SceneRegisters"))) { fuzz_profile_scene_graphics(s, h); return; }
    if (!strcmp(h->name, "AnimStart") || !strcmp(h->name, "AnimDrawPieces") || !strcmp(h->name, "FindRecord") ||
        !strcmp(h->name, "ClearRecords") || !strncmp(h->name, "RecInsert", 9)) { fuzz_profile_scene_tasks(s, h); return; }
    if (!strncmp(h->name, "Hud", 3)) {
        /* hud.cpp: a stage or a battle (team or not) that may be closing, paused, the sprite tiles
         * waiting; the clock's setting and time (a second goes now, a minute turns, the time is up),
         * scores over the whole range, digits and glyphs in the clock and score, the counters' sources,
         * the wins, slots nobody plays and players that are out */
        static const uint16_t modes[] = { 0, 0, 0x8000, 0x8000, 0xA000 };
        static const uint16_t seconds[] = { 0, 0, 1, 59 };
        static const uint16_t lives[] = { 0, 1, 2, 5, 9, 10, 11, 0x100, 0xFFFF };
        static const uint16_t states[] = { 0x8000, 0xA800, 0x0800, 0x2000, 0x2800, 0 };
        uint16_t v = modes[rnd() % 5]; put16(w, 0xB9, v);
        put16(w, 0x5E20, rnd() % 5 ? 0 : 0x8000);
        w[0xBB] = rnd() % 5 == 0;
        put16(w, 0x5E36, rnd() & 1);
        put16(w, 0x5C54, rnd() % 12);
        put16(w, 0x5C56, 0xFFFF);
        put16(w, 0x5E10, rnd() % 4 ? rnd() % 10 : 0);
        put16(w, 0x5E12, rnd() % 3 ? seconds[rnd() % 4] : rnd() % 60);
        put16(w, 0x5E14, rnd() % 2 ? 0x40 : rnd() % 0x41);
        v = rnd() % 5; put16(w, 0x5DEE, v == 0 ? 0 : v == 1 ? rnd() % 100 : v == 2 ? rnd() % 10000 : v == 3 ? rnd() & 0x7FFF : rnd());
        for (int i = 0; i < 5; i++) put16(w, 0x5DFA + 2 * i, 0x2800 | (rnd() % 3 ? 0x86 + rnd() % 9 : 0x8F));
        for (int i = 0; i < 3; i++) {
            put16(w, 0x5E04 + 2 * i, rnd() % 11);
            put16(w, 0x5E0A + 2 * i, 0x2800 | (rnd() % 3 ? 0x86 + rnd() % 9 : 0x8F));
        }
        for (int n = 0; n < 4; n++) {
            put16(w, 0x5E66 + 2 * n, rnd() % 4 ? rnd() % 10 : rnd());
            put16(w, 0x8004 + 0x100 * n, (rnd() & 3) | (rnd() & 0xF0));
            put16(w, 0x8000 + 0x100 * n, states[rnd() % 6]);
        }
        w[0x80E1] = rnd() % 4 ? rnd() % 12 : rnd();
        w[0x80F2] = rnd() % 4 ? rnd() % 12 : rnd();
        put16(w, 0x1C6C, lives[rnd() % 9]);
        s->cpu.db = (rnd() & 1) ? 0x80 : 0x00;
        return;
    }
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
        /* the password screen's own task is record 0, and its code says so in places */
        if (!strncmp(h->name, "Password", 8) && strncmp(h->name, "PasswordSign", 12)) rec = 0;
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
        if (!strncmp(h->name, "Password", 8) || !strncmp(h->name, "BattleMenu", 10)) {
            /* menus: few buttons, digits and choices in their range, the repeat timers often done */
            static const uint16_t buttons[] = { 0, 0, 0, 0x0080, 0x1000, 0x8000, 0x0100, 0x0200, 0x0400, 0x0800, 0x2000 };
            put16(w, 0x1402E, buttons[rnd() % 11]); put16(w, 0x14034, buttons[rnd() % 11]);
            for (int k = 0; k < 4; k++) {
                put16(w, 0x14032 + 6 * k, buttons[rnd() % 11]);
                if (!strncmp(h->name, "Password", 8)) { put16(w, 0x10028 + 2 * k, rnd() % 10); put16(w, 0x1C60 + 2 * k, rnd() % 10); }
                put16(w, 0x1CB7 + 2 * k, rnd() % 15);
                put16(w, 0x14050 + 2 * k, rnd() % 3); put16(w, 0x5C4C + 2 * k, rnd() % 3);
                w[0xCD + k] = rnd() & 1 ? 1 : 0x0E;
            }
            w[0xD1] = 0;
            put16(w, 0x1404E, rnd() % 3); put16(w, 0x10024, rnd() % 3);
            w[0x14004] = rnd() % 8 == 0;
            put16(w, 0x14020, 0); put16(w, 0x1401E, 3);
            put16(w, 0x1CC7, 1 + rnd() % 2); put16(w, 0x1CC9, rnd() % 4); put16(w, 0x1CCB, rnd() % 4);
            for (int k = 0; k < 4; k++) put16(w, 0x1CA5 + 2 * k, rnd() % 3);
            put16(w, 0x5C5A, rnd() % 5); put16(w, 0x5C58, rnd() % 5); put16(w, 0x5C54, rnd() % 5); put16(w, 0x5C5C, rnd() % 2);
            put16(r, 0x32, rnd() % 4); put16(r, 0x30, rnd() % 3); put16(w, 0x10030, rnd() % 3);
            put16(r, 0x20, rnd() % 3 ? 0x40 : 1 + rnd() % 3); put16(w, 0x1C6A, rnd() % 11);
        } else if (!strncmp(h->name, "StoryMap", 8)) {
            put16(w, 0x1402E, rnd() & 1 ? 0 : rnd()); w[0x14004] = rnd() % 4 == 0;
            put16(r, 0x20, rnd() & 1 ? 1 : 0x335D); r[0x22] = 0xCC;
            put16(r, 0x30, !strcmp(h->name, "StoryMapFire") ? 0x335D : rnd() % 0x82); r[0x32] = 0xCC; r[0x33] = 0;
            if (!strcmp(h->name, "StoryMapWay")) put16(r, 0x32, rnd() % 0x44);
            put16(r, 0x3A, 1 + rnd() % 0x40);
        } else if (!strncmp(h->name, "SceneFade", 9)) {
            w[0x14003] = rnd() % 0x11; w[0x14004] = rnd() & 3;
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
                    passer || lunger || charger || is_plain_type(h->name);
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
        if (is_plain_type(h->name)) fuzz_profile_plain_type(w, h->name, o, cell);
        if (!strcmp(h->name, "EnemyLiftContact") || !strcmp(h->name, "EnemyThrowTick") || !strcmp(h->name, "EnemyLifter")) {
            /* the look before a throw goes on until the field's border: without one it never ends */
            fuzz_field_border(w);
        }
        /* the table of routines has $33 entries; past it the original jumps into other data */
        if (!strcmp(h->name, "EnemyDispatch")) {
            char type[8];
            snprintf(type, sizeof type, "Enemy%02X", 0x80 | rnd() % 0x33);
            put16(o, 0x7E, strtoul(type + 5, 0, 16));
            if (is_plain_type(type)) fuzz_profile_plain_type(w, type, o, cell);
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
    }
}

/* One forced call of hook `idx` on randomised inputs (inside the shadow check), then everything
 * put back as it was. */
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
    /* the exit of a frame wait is the `dex` of its loop: the wait's counter is 1 there, as in the game */
    if (strstr(h->name, "Waited")) c->x = 1;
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
 * resumes after a hook, a wait loop or a call; its key is the first PC). */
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
