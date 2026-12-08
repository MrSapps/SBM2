/* Asset extractor: replays a pad log on the port's machine (frame-step, pure
 * interpreter) and writes what the game shows and plays, read from the ROM at
 * run time (nothing ROM-derived is kept in the repository).
 *
 * Usage: extract <rom> <run.inputs> <outdir> [-t start.inputs] [-n frames]
 *                [-s seconds] [-G (no graphics)] [-S (no sound)]
 * e.g. extract baserom.sfc build/scen_agent_game_o3w9617t/run.inputs
 *      build/assets -t build/lib/stage_10.inputs   (the whole game)
 *
 * <outdir>/gfx/NNN_<scene>/   one folder per settled screen (VRAM changed a
 *                             lot, then held still with the display on):
 *     screen.png      the frame as drawn
 *     bgN.png         whole BG layer N (all its screens, colour 0 clear)
 *     bgN_tiles.png   BG N's character set, 16 tiles a row, each tile in the
 *                     palette its tilemap uses for it (else palette 0)
 *     obj_tiles.png   sprite characters (both tables), palette from OAM
 *     palette.png     CGRAM, 16 colours a row
 *     (mode 7: bg1.png is the 1024x1024 plane, bg1_tiles.png the 256 tiles)
 * <outdir>/sound/
 *     song_NN_<pack>.spc/.wav  each song pack the game started (in order of
 *                     first use; <pack> = its ROM address): the sound chip
 *                     just after the start (a standard .spc for any SPC
 *                     player) and a render of the first <seconds> (default
 *                     90) at 32 kHz stereo
 *     sfx_XX.wav      each sound effect id (port 0) the game played, from the
 *                     chip state before the last song start, until silence
 *     sample_NN_<hash>.wav  each BRR instrument a voice played in those
 *                     renders (NN = sample number in the pack; 32 kHz mono
 *                     at its stored pitch; a looped one plays its loop once
 *                     more)
 *
 * The sound chip is the port's SPC700 + S-DSP (spc.c), fed the CPU's port
 * writes like build/port/play's shadow. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <zlib.h>
#include "snes.h"
#include "ppu.h"
#include "spc.h"

static Snes m;
static Ppu ppu;
static Spc spc;
static const char *outdir;
static double song_secs = 90;

/* ---------- files ---------- */

static void mkdirs(const char *path)
{
    char b[1024];
    snprintf(b, sizeof b, "%s", path);
    for (char *p = b + 1; *p; p++)
        if (*p == '/') { *p = 0; mkdir(b, 0755); *p = '/'; }
    mkdir(b, 0755);
}

static void put32be(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }

static void png_chunk(FILE *f, const char *type, const uint8_t *d, uint32_t n)
{
    uint8_t h[8];
    put32be(h, n);
    memcpy(h + 4, type, 4);
    fwrite(h, 1, 8, f);
    if (n) fwrite(d, 1, n, f);
    uint32_t c = crc32(0, (const uint8_t *)type, 4);
    c = crc32(c, d, n);
    put32be(h, c);
    fwrite(h, 1, 4, f);
}

/* RGBA8888 pixels, a = 0 clear. */
static void write_png(const char *path, const uint32_t *px, int w, int h)
{
    FILE *f = fopen(path, "wb");
    if (!f) { fprintf(stderr, "can't write %s\n", path); return; }
    size_t rl = (size_t)w * 4 + 1, n = rl * h;
    uint8_t *raw = malloc(n);
    for (int y = 0; y < h; y++) {
        uint8_t *r = raw + rl * y;
        r[0] = 0;
        for (int x = 0; x < w; x++) {
            uint32_t c = px[(size_t)y * w + x];
            r[1 + 4 * x] = c >> 16, r[2 + 4 * x] = c >> 8, r[3 + 4 * x] = c, r[4 + 4 * x] = c >> 24;
        }
    }
    uLongf zn = compressBound(n);
    uint8_t *z = malloc(zn);
    compress2(z, &zn, raw, n, 6);
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    fwrite(sig, 1, 8, f);
    uint8_t ih[13];
    put32be(ih, w); put32be(ih + 4, h);
    ih[8] = 8, ih[9] = 6, ih[10] = ih[11] = ih[12] = 0;
    png_chunk(f, "IHDR", ih, 13);
    png_chunk(f, "IDAT", z, zn);
    png_chunk(f, "IEND", NULL, 0);
    fclose(f);
    free(raw);
    free(z);
}

static void write_wav(const char *path, const int16_t *s, size_t frames, int channels, int rate)
{
    FILE *f = fopen(path, "wb");
    if (!f) { fprintf(stderr, "can't write %s\n", path); return; }
    uint32_t data = frames * channels * 2;
    uint8_t h[44];
    memcpy(h, "RIFF", 4);
#define LE32(p, v) ((p)[0] = (v), (p)[1] = (v) >> 8, (p)[2] = (v) >> 16, (p)[3] = (v) >> 24)
#define LE16(p, v) ((p)[0] = (v), (p)[1] = (v) >> 8)
    LE32(h + 4, 36 + data);
    memcpy(h + 8, "WAVEfmt ", 8);
    LE32(h + 16, 16); LE16(h + 20, 1); LE16(h + 22, channels);
    LE32(h + 24, rate); LE32(h + 28, rate * channels * 2);
    LE16(h + 32, channels * 2); LE16(h + 34, 16);
    memcpy(h + 36, "data", 4);
    LE32(h + 40, data);
    fwrite(h, 1, 44, f);
    for (size_t i = 0; i < frames * channels; i++) { uint8_t b[2]; LE16(b, (uint16_t)s[i]); fwrite(b, 1, 2, f); }
    fclose(f);
}

/* ---------- graphics ---------- */

static uint32_t rgb(uint16_t c)
{
    uint32_t r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31;
    return 0xFF000000u | (r << 3 | r >> 2) << 16 | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2);
}

/* Colour index of pixel (x, y) of the bpp-deep tile at VRAM word address w. */
static int tile_px(uint32_t w, int bpp, int x, int y)
{
    int v = 0;
    for (int p = 0; p < bpp / 2; p++) {
        uint16_t d = ppu.vram[(w + y + p * 8) & 0x7FFF];
        v |= (d >> (7 - x) & 1) << (2 * p) | (d >> (15 - x) & 1) << (2 * p + 1);
    }
    return v;
}

static int bg_bpp(int mode, int bg)
{
    if (mode == 0) return 2;
    if (mode == 1) return bg < 2 ? 4 : 2;
    return 0;
}

/* palette base (CGRAM index) of palette pal on BG bg */
static int bg_pal(int mode, int bg, int bpp, int pal)
{
    return (mode == 0 ? bg * 32 : 0) + pal * (1 << bpp);
}

static void dump_mode7(const char *dir)
{
    char p[1100];
    uint32_t *img = malloc(1024 * 1024 * 4);
    for (int ty = 0; ty < 128; ty++)
        for (int tx = 0; tx < 128; tx++) {
            int t = ppu.vram[ty * 128 + tx] & 0xFF;
            for (int y = 0; y < 8; y++)
                for (int x = 0; x < 8; x++) {
                    int c = ppu.vram[t * 64 + y * 8 + x] >> 8;
                    img[(ty * 8 + y) * 1024 + tx * 8 + x] = c ? rgb(ppu.cgram[c]) : 0;
                }
        }
    snprintf(p, sizeof p, "%s/bg1.png", dir);
    write_png(p, img, 1024, 1024);
    for (int t = 0; t < 256; t++)
        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 8; x++) {
                int c = ppu.vram[t * 64 + y * 8 + x] >> 8;
                img[((t / 16) * 8 + y) * 128 + (t % 16) * 8 + x] = c ? rgb(ppu.cgram[c]) : 0;
            }
    snprintf(p, sizeof p, "%s/bg1_tiles.png", dir);
    write_png(p, img, 128, 128);
    free(img);
}

static void dump_bg(const char *dir, int mode, int bg)
{
    int bpp = bg_bpp(mode, bg);
    if (!bpp) return;
    uint8_t sc = m.ppu[0x07 + bg];
    uint32_t map = (sc & 0xFC) << 8;
    int sw = sc & 1 ? 2 : 1, sh = sc & 2 ? 2 : 1;
    int big = m.ppu[0x05] >> (4 + bg) & 1, ts = big ? 16 : 8;
    uint32_t chr = ((bg < 2 ? m.ppu[0x0B] : m.ppu[0x0C]) >> (bg & 1 ? 4 : 0) & 15) << 12;
    int tw = bpp * 4;                     /* words per tile */
    int ntiles = 1024;
    static int16_t tilepal[1024];
    for (int i = 0; i < ntiles; i++) tilepal[i] = -1;
    int W = sw * 32 * ts, H = sh * 32 * ts;
    uint32_t *img = calloc((size_t)W * H, 4);
    for (int s = 0; s < sw * sh; s++)
        for (int ty = 0; ty < 32; ty++)
            for (int tx = 0; tx < 32; tx++) {
                uint16_t e = ppu.vram[(map + s * 0x400 + ty * 32 + tx) & 0x7FFF];
                int t = e & 0x3FF, pal = e >> 10 & 7, hf = e >> 14 & 1, vf = e >> 15 & 1;
                int ox = ((s & (sw - 1)) * 32 + tx) * ts, oy = ((sw == 2 ? s >> 1 : s) * 32 + ty) * ts;
                for (int sub = 0; sub < (big ? 4 : 1); sub++) {
                    int sx = sub & 1, sy = sub >> 1;
                    int tt = (t + (hf ? !sx : sx) + (vf ? !sy : sy) * 16) & 0x3FF;
                    if (tilepal[tt] < 0) tilepal[tt] = pal;
                    for (int y = 0; y < 8; y++)
                        for (int x = 0; x < 8; x++) {
                            int c = tile_px(chr + tt * tw, bpp, hf ? 7 - x : x, vf ? 7 - y : y);
                            img[(size_t)(oy + sy * 8 + y) * W + ox + sx * 8 + x] =
                                c ? rgb(ppu.cgram[bg_pal(mode, bg, bpp, pal) + c]) : 0;
                        }
                }
            }
    char p[1100];
    snprintf(p, sizeof p, "%s/bg%d.png", dir, bg + 1);
    write_png(p, img, W, H);
    free(img);
    /* character set: as many tiles as fit below the end of VRAM */
    int n = (0x8000 - chr) / tw;
    if (n > ntiles) n = ntiles;
    int rows = (n + 15) / 16;
    img = calloc((size_t)128 * rows * 8, 4);
    for (int t = 0; t < n; t++) {
        int pal = tilepal[t] < 0 ? 0 : tilepal[t];
        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 8; x++) {
                int c = tile_px(chr + t * tw, bpp, x, y);
                img[(size_t)((t / 16) * 8 + y) * 128 + (t % 16) * 8 + x] =
                    c ? rgb(ppu.cgram[bg_pal(mode, bg, bpp, pal) + c]) : 0;
            }
    }
    snprintf(p, sizeof p, "%s/bg%d_tiles.png", dir, bg + 1);
    write_png(p, img, 128, rows * 8);
    free(img);
}

static void dump_obj(const char *dir)
{
    uint8_t os = m.ppu[0x01];
    uint32_t base = (os & 7) << 13, gap = ((os >> 3 & 3) + 1) << 12;
    static const int sizes[8][2] = {{8,16},{8,32},{8,64},{16,32},{16,64},{32,64},{16,32},{16,32}};
    int8_t tilepal[512];
    memset(tilepal, -1, sizeof tilepal);
    for (int i = 0; i < 128; i++) {
        const uint8_t *o = ppu.oam + i * 4;
        int name = o[2] | (o[3] & 1) << 8, pal = o[3] >> 1 & 7;
        int big = ppu.oam[512 + i / 4] >> ((i & 3) * 2 + 1) & 1;
        int sz = sizes[os >> 5][big] / 8;
        for (int y = 0; y < sz; y++)
            for (int x = 0; x < sz; x++) {
                int t = (name & 0x100) | (((name >> 4) + y) & 15) << 4 | ((name + x) & 15);
                if (tilepal[t] < 0) tilepal[t] = pal;
            }
    }
    uint32_t *img = calloc(128 * 256, 4);
    for (int t = 0; t < 512; t++) {
        uint32_t w = (t < 256 ? base : base + gap) + (t & 255) * 16;
        int pal = tilepal[t] < 0 ? 0 : tilepal[t];
        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 8; x++) {
                int c = tile_px(w, 4, x, y);
                img[((t / 16) * 8 + y) * 128 + (t % 16) * 8 + x] = c ? rgb(ppu.cgram[128 + pal * 16 + c]) : 0;
            }
    }
    char p[1100];
    snprintf(p, sizeof p, "%s/obj_tiles.png", dir);
    write_png(p, img, 128, 256);
    free(img);
}

static void dump_screen(int n)
{
    char dir[1024], p[1100];
    int stage = m.wram[0xBC] ? m.wram[0x1A] : -1;
    if (stage >= 0) snprintf(dir, sizeof dir, "%s/gfx/%03d_stage%02X_f%u", outdir, n, stage, m.frame);
    else snprintf(dir, sizeof dir, "%s/gfx/%03d_scene_f%u", outdir, n, m.frame);
    mkdirs(dir);
    static uint32_t img[256 * 224];
    for (int i = 0; i < 256 * 224; i++) img[i] = 0xFF000000u | ppu.pixels[i];
    snprintf(p, sizeof p, "%s/screen.png", dir);
    write_png(p, img, 256, 224);
    for (int i = 0; i < 256; i++)
        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 8; x++)
                img[((i / 16) * 8 + y) * 128 + (i % 16) * 8 + x] = rgb(ppu.cgram[i]);
    snprintf(p, sizeof p, "%s/palette.png", dir);
    write_png(p, img, 128, 128);
    int mode = m.ppu[0x05] & 7;
    if (mode == 7) dump_mode7(dir);
    else for (int bg = 0; bg < 4; bg++) dump_bg(dir, mode, bg);
    dump_obj(dir);
    fprintf(stderr, "gfx %s (mode %d)\n", dir, mode);
}

/* ---------- sound ---------- */

static int nsongs, nsfx;
static Spc *quiet;              /* chip after the last upload, before any command */
static uint32_t brr_seen[1024];
static int nbrr;
static uint8_t srcn_used[256];   /* sample numbers voices played in renders */

static Spc *spc_copy(const Spc *s)
{
    Spc *c = malloc(sizeof *c);
    *c = *s;
    c->samples = NULL, c->cap = c->nsamples = 0;
    c->q = NULL, c->qcap = c->qlen = c->qhead = 0;
    return c;
}

static void spc_free(Spc *c) { free(c->samples); free(c->q); free(c); }

/* Runs c for n stereo samples, or until silent for 2 s (stop_silent). */
static void render(Spc *c, size_t n, int stop_silent)
{
    size_t quiet_run = 0;
    while (c->nsamples / 2 < n) {
        size_t before = c->nsamples;
        spc_run_until(c, c->cycles + 32 * 256);
        for (int v = 0; v < 8; v++)
            if (c->dsp.v[v].env > 0) srcn_used[c->dsp.regs[v * 16 + 4]] = 1;
        int loud = 0;
        for (size_t i = before; i < c->nsamples; i++) if (c->samples[i] > 64 || c->samples[i] < -64) loud = 1;
        quiet_run = loud ? 0 : quiet_run + (c->nsamples - before) / 2;
        if (stop_silent && quiet_run > 64000 && c->nsamples / 2 > 64000) break;
    }
    if (c->nsamples / 2 > n) c->nsamples = n * 2;
}

static int has_sound(const Spc *c)
{
    for (size_t i = 0; i < c->nsamples; i++) if (c->samples[i] > 64 || c->samples[i] < -64) return 1;
    return 0;
}

/* BRR blocks from the sample directory (DSP DIR) of chip c. */
static void dump_samples(const Spc *c)
{
    uint32_t dir = c->dsp.regs[0x5D] << 8;
    char p[1100];
    for (int i = 0; i < 256; i++) {
        uint16_t start = c->ram[(dir + i * 4) & 0xFFFF] | c->ram[(dir + i * 4 + 1) & 0xFFFF] << 8;
        uint16_t loop = c->ram[(dir + i * 4 + 2) & 0xFFFF] | c->ram[(dir + i * 4 + 3) & 0xFFFF] << 8;
        if (!srcn_used[i] || !start || start == 0xFFFF) continue;
        /* walk the blocks to the end flag; give up on runaway data */
        int blocks = 0, ok = 0;
        for (uint32_t a = start; blocks < 4096 && a + 9 <= 0x10000; a += 9, blocks++)
            if (c->ram[a] & 1) { ok = 1; blocks++; break; }
        if (!ok || blocks < 2) continue;
        uint32_t h = crc32(0, c->ram + start, blocks * 9);
        int dup = 0;
        for (int k = 0; k < nbrr; k++) if (brr_seen[k] == h) dup = 1;
        if (dup || nbrr >= 1024) continue;
        brr_seen[nbrr++] = h;
        int looped = c->ram[start + (blocks - 1) * 9] & 2;
        int lblock = looped && loop >= start && loop < start + blocks * 9 ? (loop - start) / 9 : -1;
        int total = blocks + (lblock >= 0 ? blocks - lblock : 0);
        int16_t *out = malloc((size_t)total * 16 * 2);
        int p1 = 0, p2 = 0, k = 0;
        for (int b = 0; b < total; b++) {
            int bi = b < blocks ? b : lblock + (b - blocks);
            const uint8_t *blk = c->ram + start + bi * 9;
            int shift = blk[0] >> 4, filter = blk[0] >> 2 & 3;
            for (int j = 0; j < 16; j++) {
                int nib = (blk[1 + j / 2] >> (j & 1 ? 0 : 4)) & 15;
                if (nib >= 8) nib -= 16;
                int s = shift <= 12 ? (nib << shift) >> 1 : (nib < 0 ? -2048 : 0);
                if (filter == 1) s += p1 + (-p1 >> 4);
                else if (filter == 2) s += 2 * p1 + ((-3 * p1) >> 5) - p2 + (p2 >> 4);
                else if (filter == 3) s += 2 * p1 + ((-13 * p1) >> 6) - p2 + ((3 * p2) >> 4);
                if (s > 32767) s = 32767;
                if (s < -32768) s = -32768;
                s = (int16_t)(s << 1) >> 1;
                p2 = p1, p1 = s;
                out[k++] = (int16_t)(s * 2);
            }
        }
        snprintf(p, sizeof p, "%s/sound/sample_%02X_%08X.wav", outdir, i, h);
        write_wav(p, out, k, 1, 32000);
        free(out);
    }
}

static uint32_t played[1024];          /* pack << 8 | id */
static uint32_t heard[1024];           /* crc of renders */
static int nplayed, nheard;

/* Play command v (port 0) on the quiet chip of pack: a song (the first
 * command after the upload: .spc + <seconds> of render) or an effect or
 * jingle (render until 2 s of silence, 30 s at most). Same audio once. */
static void play_out(uint32_t pack, uint8_t v, int song)
{
    uint32_t key = pack << 8 | (v & 0x7F);
    for (int i = 0; i < nplayed; i++) if (played[i] == key) return;
    if (nplayed < 1024) played[nplayed++] = key;
    char p[1100];
    Spc *c = spc_copy(quiet);
    if (c->in[0] == v) v ^= 0x80;
    c->in[0] = v;
    if (song) {
        render(c, 32000 / 4, 0);
        static uint8_t img[0x10200];
        snprintf(p, sizeof p, "%s/sound/song_%06X_%02X.spc", outdir, pack, v & 0x7F);
        FILE *f = fopen(p, "wb");
        if (f) fwrite(img, 1, spc_save(c, img), f), fclose(f);
        render(c, (size_t)(song_secs * 32000), 0);
    } else render(c, 32000 * 30, 1);
    uint32_t h = crc32(0, (const uint8_t *)c->samples, c->nsamples * 2);
    int dup = 0;
    for (int i = 0; i < nheard; i++) if (heard[i] == h) dup = 1;
    if (!dup && has_sound(c)) {
        if (nheard < 1024) heard[nheard++] = h;
        snprintf(p, sizeof p, "%s/sound/%s_%06X_%02X.wav", outdir, song ? "song" : "sfx", pack, v & 0x7F);
        write_wav(p, c->samples, c->nsamples / 2, 2, 32000);
        fprintf(stderr, "sound: %s %02X of pack %06X (%.1f s, stage %02X, frame %u)\n", song ? "song" : "sfx",
                v & 0x7F, pack, c->nsamples / 64000.0, m.wram[0x1A], m.frame);
        nsongs += song;
        nsfx += !song;
    }
    dump_samples(c);
    memset(srcn_used, 0, sizeof srcn_used);
    spc_free(c);
}

static int last_read[4] = {-1, -1, -1, -1};
static uint64_t spc_base, clk_base;

/* SPC cycles (1.024 MHz) at the machine's master clock (21.477 MHz). */
static uint64_t spc_time(const Snes *s)
{
    return spc_base + (s->clock - clk_base) * 1024000ULL / 21477273ULL;
}

/* Music: C3:A385 uploads a song pack (pointer at WRAM $0001-$0003) through
 * the driver's transfer command and C3:A5AE ends it with $07 on port 1.
 * Then SoundQueuePump (C3:A436) sends play commands on port 0 (bit 7
 * toggles): the first one after an upload starts the pack's music, the
 * others are effects and jingles (what an id means depends on the pack).
 * Port 1 from the pump carries volume/fade commands ($18, $98). */
static uint32_t cur_pack;
static int await_song;

static void apu_tap(Snes *s, int port, uint8_t v, int write)
{
    uint32_t pc = (uint32_t)s->cpu.pb << 16 | s->cpu.pc;
    int pump = pc >= 0xC3A436 && pc < 0xC3A4B5;
    int start = pc >= 0xC3A5AE && pc < 0xC3A5CE && port == 1 && v == 0x07;
    if (!write) {
        if (v != last_read[port]) { last_read[port] = v; spc_feed_sync(&spc, spc_time(s), port, v); }
        return;
    }
    static int dbg = -1;
    if (dbg < 0) dbg = getenv("SBM2_APUDBG") != NULL;
    if (dbg && !(pc >= 0xC3A5CE && pc < 0xC3A647))
        fprintf(stderr, "apu f%u pc %06X p%d=%02X\n", s->frame, pc, port, v);
    spc_feed_write(&spc, spc_time(s), port, v);
    if (start) {
        spc_drain(&spc, 20ULL * 1024000);      /* the pack is in, $07 taken */
        spc_run_until(&spc, spc.cycles + 32000);
        if (quiet) spc_free(quiet);
        quiet = spc_copy(&spc);
        cur_pack = s->wram[1] | s->wram[2] << 8 | s->wram[3] << 16;
        await_song = 1;
    } else if (pump && port == 0 && (v & 0x7F) && quiet) {
        play_out(cur_pack, v, await_song);
        await_song = 0;
    }
}

/* ---------- per frame ---------- */

static int gfx = 1, ndump;

/* After a frame: dump the screen once VRAM changed a lot (> 1024 words in a
 * frame) and then held still (< 64 words a frame for 8 frames) at full
 * brightness, if it differs from the last dump by > 1024 words. draw: frame-step (the PPU drew no lines). */
static void gfx_frame(int draw)
{
    static uint16_t prev[0x8000], at_dump[0x8000];
    static int pending, still, waited;
    if (!gfx) return;
    int changed = 0, since = 0;
    for (int i = 0; i < 0x8000; i++) {
        changed += prev[i] != ppu.vram[i];
        since += at_dump[i] != ppu.vram[i];
    }
    memcpy(prev, ppu.vram, sizeof prev);
    if (changed > 1024) pending = 1, still = waited = 0;
    still = changed < 64 ? still + 1 : 0;
    waited += pending;
    int bright = m.ppu[0x00] & 0x80 ? 0 : m.ppu[0x00] & 15;
    /* full brightness and 8 still frames; a scene that never gets there:
     * after 10 s, any brightness */
    int ready = still >= 8 && (bright == 15 || (waited > 600 && bright));
    if (pending && ready && (since > 1024 || !ndump)) {
        if (draw) for (int y = 1; y <= 224; y++) ppu_line(&m, y);
        dump_screen(ndump++);
        memcpy(at_dump, ppu.vram, sizeof at_dump);
        pending = 0;
    }
}

/* ---------- main ---------- */

static uint16_t *load_log(const char *path, uint32_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc(size + 1);
    uint16_t *in = calloc(size / 2 + 1, 2);
    if (fread(b, 1, size, f) != (size_t)size) size = 0;
    fclose(f);
    for (long i = 0; i + 1 < size; i += 2) in[i / 2] = b[i] | b[i + 1] << 8;
    free(b);
    *len = size / 2;
    return in;
}

int main(int argc, char **argv)
{
    if (argc < 4) {
        fprintf(stderr, "usage: extract <rom> <run.inputs> <outdir> [-t start.inputs] [-n frames] [-s song-seconds] [-G] [-S]\n");
        return 2;
    }
    long frames = -1;
    const char *prefix = NULL;
    int sound = 1;
    outdir = argv[3];
    for (int i = 4; i < argc; i++) {
        if (!strcmp(argv[i], "-n") && i + 1 < argc) frames = atol(argv[++i]);
        else if (!strcmp(argv[i], "-s") && i + 1 < argc) song_secs = atof(argv[++i]);
        else if (!strcmp(argv[i], "-t") && i + 1 < argc) prefix = argv[++i];
        else if (!strcmp(argv[i], "-G")) gfx = 0;
        else if (!strcmp(argv[i], "-S")) sound = 0;
        else { fprintf(stderr, "unknown option %s\n", argv[i]); return 2; }
    }
    if (snes_load(&m, argv[1])) { fprintf(stderr, "can't load %s\n", argv[1]); return 2; }
    uint32_t n;
    uint16_t *log = load_log(argv[2], &n);
    if (!log) { fprintf(stderr, "can't read %s\n", argv[2]); return 2; }
    char p[1100];
    snprintf(p, sizeof p, "%s/gfx", outdir); mkdirs(p);
    snprintf(p, sizeof p, "%s/sound", outdir); mkdirs(p);
    snes_power(&m);
    m.ppu_state = &ppu;
    if (sound) { spc_init(&spc); snes_apu_tap = apu_tap; }
    /* The start state's pad log (-t, e.g. build/lib/stage_10.inputs) in
     * frame-step, then the rest timed, as build/port/play -r -t: a timed
     * recording plays back exactly, and the sound driver gets every
     * handshake at its own pace. Without -t the whole log is frame-step
     * (sound then mostly times out). */
    m.framestep = 1;
    m.pads = log;
    m.npads = n;
    if (prefix) {
        uint32_t sn;
        uint16_t *sl = load_log(prefix, &sn);
        if (!sl || sn > n || memcmp(sl, log, sn * 2)) { fprintf(stderr, "%s is not a prefix of %s\n", prefix, argv[2]); return 2; }
        m.npads = sn;
        for (uint32_t i = 0; i < sn; i++) if (sl[i] & 0xF) { m.pad_markers = 1; break; }
        for (long steps = 0;; steps++) {
            uint32_t pc = (uint32_t)m.cpu.pb << 16 | m.cpu.pc;
            if (m.pad_pos >= m.npads && !m.fs_raised && !m.fs_in_nmi && !m.cpu.nmi &&
                m.wait_at[pc & 0xFFFF] && snes_wait_point(&m, pc) == WAIT_CMP)
                break;
            if (steps > 4000000000L) { fprintf(stderr, "replay of %s did not end\n", prefix); return 2; }
            if (m.wait_at[pc & 0xFFFF] && snes_wait_point(&m, pc) == WAIT_EXIT) {
                static long last_exit = -2;
                if (steps != last_exit + 1) { ppu_vblank(&m); gfx_frame(1); }
                last_exit = steps;
            }
            snes_step(&m);
        }
        m.framestep = 0;
        if (sound) {
            size_t left = spc_drain(&spc, 60ULL * 1024000);
            fprintf(stderr, "sound: prefix %ld handshakes, %ld timed out%s\n", spc.syncs, spc.timeouts,
                    left ? " (events left over)" : "");
            spc.delay = spc.max_lag = 0;
            spc.syncs = spc.timeouts = 0;
            spc_base = spc.cycles;
            clk_base = m.clock;
            spc.nsamples = 0;
        }
        m.pads = log + sn;
        m.npads = n - sn;
        m.pad_pos = 0;
        m.pad_markers = 0;
        free(sl);
    } else
        for (uint32_t i = 0; i < n; i++) if (log[i] & 0xF) { m.pad_markers = 1; break; }

    for (long f = 0; frames < 0 || f < frames; f++) {
        long k = 0;
        if (m.framestep) {
            do {
                snes_step(&m);
                if (++k > 50000000) { fprintf(stderr, "frame %ld does not end\n", f); goto done; }
                if (m.pad_pos >= m.npads) goto done;
            } while (!(m.wait_at[m.cpu.pc] && snes_wait_point(&m, (uint32_t)m.cpu.pb << 16 | m.cpu.pc) == WAIT_EXIT));
            ppu_vblank(&m);
            gfx_frame(1);
            if (sound) {
                spc_drain(&spc, 1024000);
                spc_run_until(&spc, spc.cycles + 1024000 / 60);
            }
        } else {
            uint32_t fr = m.frame;
            while (m.frame == fr) {
                snes_step(&m);
                if (++k > 50000000) { fprintf(stderr, "frame %ld does not end\n", f); goto done; }
            }
            if (m.pad_pos >= m.npads) goto done;
            if (sound) spc_run_until(&spc, spc_time(&m));
            gfx_frame(0);
        }
        spc.nsamples = 0;
    }
done:
    fprintf(stderr, "done at logic frame %u: %d screens, %d songs, %d effects, %d samples\n", m.frame, ndump, nsongs, nsfx, nbrr);
    if (sound) fprintf(stderr, "spc: %llu cycles, %ld handshakes, %ld timed out, %zu events left\n", (unsigned long long)spc.cycles, spc.syncs, spc.timeouts, spc.qlen);
    return 0;
}
