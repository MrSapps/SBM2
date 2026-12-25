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

char g_fuzz_tag[64];   /* "seed S call C" while a forced call runs */

static int report(const Hook *h, const char *what, unsigned want, unsigned got)
{
    if (!g_hook_check_failed || getenv("SBM2_HOOKDIFF"))
        printf("hook %s (%06X): %s: interpreter %X, native %X%s%s\n", h->name, h->addr, what, want, got,
               g_fuzz_tag[0] ? "  fuzz " : "", g_fuzz_tag);
    g_hook_check_failed = 1;
    return 1;
}

int hook_is_plain_type(const char *n)
{
    static const char *const names[] = { "Enemy90", "Enemy91", "Enemy95", "Enemy96", "Enemy98", "Enemy99",
        "Enemy9A", "Enemy9C", "Enemy9D", "Enemy9E", "Enemy9F", "EnemyA2", "EnemyA3", "EnemyA9",
        "EnemyAA", "EnemyAB", "EnemyAC", "EnemyAD", "EnemyAE", "EnemyAF", "EnemyB0", "EnemyB1" };
    for (unsigned k = 0; k < sizeof names / sizeof *names; k++) if (!strcmp(n, names[k])) return 1;
    return 0;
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
        if (dead_scratch(a) && !((a & ~1u) == 0x46 && hook_is_plain_type(h->name))) continue;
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
void (*g_before_dispatch)(Snes *);


int hook_dispatch(Snes *s)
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
    if (g_before_dispatch && !s_depth && !g_fuzz_tag[0]) g_before_dispatch(s);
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
    int r = hook_dispatch(s);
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
    memset(s_at, 0, sizeof s_at);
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
