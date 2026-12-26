// Standalone front-end: the game running natively (hooks only; the interpreter steps in just for
// the NMI wait loops, see native.c), drawn by ppu.c into an SDL2 texture, sound from spc.c through
// SDL audio, keyboard / game controller as pad 1.
//
//   sbm2 [ASSETS]                   play (window, sound); ASSETS is the folder build/port/assets made from the
//                                   ROM (docs/assets.md), "assets" if none is given; the ROM itself will do too
//   sbm2 ... --replay run.inputs    play a pad log (bot/drive.py's run.inputs) in the window
//   sbm2 ... --replay run.inputs --check [-n N]
//                                   headless: print "<frame> <WRAM hash>" for every logic frame
//   sbm2 ROM --replay run.inputs --check --interp
//                                   the same through the pure interpreter (the reference to diff)
//   options: -n N frames, -u run uncapped, --no-audio, --scale K,
//            --shot FILE.bmp  no window: run (a replay, -n N frames) and save the last picture
//
// Keys: arrows, Z = B, X = A, A = Y, S = X, Q = L, W = R, Enter = Start, Right Shift = Select,
// Tab = run 8x faster, F11 = fullscreen, Esc = quit. Nothing of the ROM is compiled in.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <cmath>
#include <vector>

extern "C" {
#include "hook.h"
#include "native.h"
#include "ppu.h"
#include "spc.h"
}
#include <SDL2/SDL.h>
#include <sys/stat.h>

#include "assets/pack.hpp"
#include "game/moved_data.hpp"

namespace {

Snes m;
Ppu ppu;
Spc spc;
bool sound;
int last_read[4] = {-1, -1, -1, -1};
uint64_t spc_t0, clk0;   // SPC cycles / master clock at the start of the logic frame

constexpr uint64_t kFrameCycles = 1024000 / 60;   // SPC cycles per frame (1.024 MHz)
constexpr size_t kSoundBacklog = 512;             // port events the sound CPU may still owe before the game waits

// Logic frames take no real time on the machine's clock, so the shadow sound CPU gets one
// 60th of a second per logic frame, and an event inside a frame is placed by the CPU's own
// clock within it.
uint64_t spc_time(const Snes *s)
{
    uint64_t d = (s->clock - clk0) * 1024000ULL / 21477273ULL;
    return spc_t0 + (d < kFrameCycles ? d : kFrameCycles - 1);
}

void apu_tap(Snes *s, int port, uint8_t v, int write)
{
    if (s != &m) return;
    if (write) {
        spc_feed_write(&spc, spc_time(s), port, v);
    } else if (v != last_read[port]) {
        last_read[port] = v;
        spc_feed_sync(&spc, spc_time(s), port, v);
    }
}

// n stereo samples (the DSP's 32 kHz for one frame) to exactly 800 at 48 kHz, linear,
// continuing from the last frame's last sample.
void resample_frame(const int16_t *in, size_t n, int16_t *out)
{
    static int16_t last[2];
    for (int k = 0; k < 800; k++) {
        double x = (k + 1) * (double)n / 800 - 1;
        long i = (long)std::floor(x);
        double t = x - (double)i;
        for (int c = 0; c < 2; c++) {
            double a = i < 0 ? last[c] : (n ? in[2 * i + c] : 0);
            double b = i + 1 < (long)n ? in[2 * (i + 1) + c] : a;
            out[2 * k + c] = (int16_t)std::lrint(a + (b - a) * t);
        }
    }
    if (n) { last[0] = in[2 * (n - 1)]; last[1] = in[2 * (n - 1) + 1]; }
}

std::vector<uint16_t> load_log(const char *path)
{
    std::vector<uint16_t> v;
    FILE *f = fopen(path, "rb");
    if (!f) return v;
    uint8_t b[2];
    while (fread(b, 1, 2, f) == 2) v.push_back((uint16_t)(b[0] | b[1] << 8));
    fclose(f);
    return v;
}

extern "C" {
#include "dead_scratch.h"
}

uint64_t wram_hash()
{
    uint64_t h = 1469598103934665603ULL;
    // (the stack's free space below SP is scratch the hooks need not leave as the original does:
    // hybrid's compare skips it too; and so are the A and X a frame wait keeps in the 4 bytes above)
    for (uint32_t i = 0; i < 0x20000; i++) {
        if (i >= 0x100 && i <= m.cpu.sp + 4u) continue;
        if (dead_scratch(i)) continue;
        h ^= m.wram[i];
        h *= 1099511628211ULL;
    }
    return h;
}

// --wav: the exact 48 kHz stereo frames handed to SDL, as a 16-bit PCM WAV (header patched at exit).
struct WavOut { FILE *f = nullptr; uint32_t bytes = 0; };
WavOut *wav;

WavOut *wav_open(const char *path)
{
    static WavOut w;
    w.f = fopen(path, "wb");
    if (!w.f) return nullptr;
    uint8_t h[44] = {};
    fwrite(h, 1, sizeof h, w.f);
    return &w;
}

void wav_write(WavOut *w, const int16_t *out48)
{
    fwrite(out48, 2, 1600, w->f);
    w->bytes += 3200;
}

void wav_close(WavOut *w)
{
    auto le32 = [](uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); };
    uint8_t h[44] = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 2, 0};
    le32(h + 4, 36 + w->bytes);
    le32(h + 24, 48000);
    le32(h + 28, 48000 * 4);
    h[32] = 4, h[34] = 16;
    memcpy(h + 36, "data", 4);
    le32(h + 40, w->bytes);
    fseek(w->f, 0, SEEK_SET);
    fwrite(h, 1, sizeof h, w->f);
    fclose(w->f);
}

bool load_assets(const char *folder)
{
    static std::vector<moved_data::Move> moves;
    assets::Image image;
    std::string why;
    if (!assets::load(folder, image, why)) { fprintf(stderr, "%s\n", why.c_str()); return false; }
    for (const std::string &file : image.edited) fprintf(stderr, "edited: %s\n", file.c_str());
    for (const std::string &note : image.notes) fprintf(stderr, "note: %s\n", note.c_str());
    for (const assets::Move &move : image.moved) moves.push_back({move.from, move.to});
    moved_data::set(moves.data(), moves.size());
    return snes_load_image(&m, image.data.data(), uint32_t(image.data.size())) == 0;
}

struct Options {
    const char *data = nullptr, *replay = nullptr;
    bool check = false, interp = false, uncapped = false, audio = true, script = false;
    const char *shot = nullptr;  // --shot PATH: the last picture as a BMP
    const char *wav = nullptr;   // --wav PATH: also write the 48 kHz stereo frames queued to SDL
    long frames = -1;
    int scale = 3;
};

}  // namespace

int main(int argc, char **argv)
{
    Options o;
    for (int i = 1; i < argc; i++) {
        const char *s = argv[i];
        if (!strcmp(s, "--replay") && i + 1 < argc) o.replay = argv[++i];
        else if (!strcmp(s, "--check")) o.check = true;
        else if (!strcmp(s, "--interp")) o.interp = true;
        else if (!strcmp(s, "-u")) o.uncapped = true;
        else if (!strcmp(s, "--no-audio")) o.audio = false;
        else if (!strcmp(s, "--wav") && i + 1 < argc) o.wav = argv[++i];
        else if (!strcmp(s, "--shot") && i + 1 < argc) o.shot = argv[++i];
        else if (!strcmp(s, "-n") && i + 1 < argc) o.frames = atol(argv[++i]);
        else if (!strcmp(s, "--scale") && i + 1 < argc) o.scale = atoi(argv[++i]);
        else if (s[0] != '-' && !o.data) o.data = s;
        else { fprintf(stderr, "bad option %s\n", s); return 2; }
    }
    if (!o.data) o.data = "assets";
    struct stat info;
    if (stat(o.data, &info)) {
        fprintf(stderr, "no %s: make it with  assets ROM %s\n", o.data, o.data);
        fprintf(stderr, "usage: sbm2 [ASSETS | ROM] [--replay run.inputs] [--check [--interp]] [-n N] [-u] [--no-audio] [--wav PATH] [--shot PATH] [--scale K]\n");
        return 2;
    }
    if (o.check && !o.replay) { fprintf(stderr, "--check needs --replay\n"); return 2; }
    if (S_ISDIR(info.st_mode)) {
        if (o.interp) { fprintf(stderr, "--interp runs the original's code: it needs the ROM\n"); return 2; }
        if (!load_assets(o.data)) return 2;
    } else if (snes_load(&m, o.data)) {
        fprintf(stderr, "can't load %s\n", o.data);
        return 2;
    }

    snes_power(&m);
    m.framestep = 1;   // the frame ends where snes.c ends it in the twin tests: the NMI wait loop's exit
    std::vector<uint16_t> log;
    const uint32_t cap = 1u << 22;
    std::vector<uint16_t> pads(cap, 0);
    m.input = pads.data();
    m.input_len = cap;
    std::vector<uint16_t> script;
    size_t rl = o.replay ? strlen(o.replay) : 0;
    if (o.replay && !(rl > 7 && !strcmp(o.replay + rl - 7, ".inputs"))) {
        // a text input script ("<frame> <buttons>" lines, as bot/test/battle/*.txt): one pad per logic frame
        uint32_t n = 0;
        uint16_t *sc = snes_load_input(o.replay, &n);
        if (!sc) { fprintf(stderr, "can't read %s\n", o.replay); return 2; }
        script.assign(sc, sc + n);
        free(sc);
        for (uint32_t i = 0; i < n && i < cap; i++) pads[i] = script[i];
        if (o.frames < 0) o.frames = (long)n;
        o.replay = nullptr;     // the pad comes from the script, not the keyboard
        o.script = true;
    }
    if (o.replay) {
        log = load_log(o.replay);
        if (log.empty()) { fprintf(stderr, "can't read %s\n", o.replay); return 2; }
        m.pads = log.data();
        m.npads = (uint32_t)log.size();
        for (uint16_t v : log) if (v & 0xF) { m.pad_markers = 1; break; }
    }
    // --check and --wav run without SDL at all: no window, no audio device (a driver or display
    // connection that blocks would also swallow SIGTERM), no real-time pacing.
    const bool headless = o.check || o.wav || o.shot;
    if (!headless || o.shot) m.ppu_state = &ppu;
    if (!o.interp) {
        hook_install(&m, nullptr);
    }

    SDL_Window *win = nullptr;
    SDL_Renderer *ren = nullptr;
    SDL_Texture *tex = nullptr;
    SDL_AudioDeviceID dev = 0;
    SDL_GameController *pad = nullptr;
    if (!headless) {
        if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER)) {
            fprintf(stderr, "SDL: %s\n", SDL_GetError());
            return 1;
        }
        win = SDL_CreateWindow("Super Bomberman 2", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                               256 * o.scale, 224 * o.scale, SDL_WINDOW_RESIZABLE);
        ren = SDL_CreateRenderer(win, -1, 0);
        SDL_RenderSetLogicalSize(ren, 256, 224);
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
        tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, 256, 224);
        for (int i = 0; i < SDL_NumJoysticks() && !pad; i++)
            if (SDL_IsGameController(i)) pad = SDL_GameControllerOpen(i);
        if (o.audio) {
            SDL_AudioSpec want{}, have{};
            want.freq = 48000;
            want.format = AUDIO_S16SYS;
            want.channels = 2;
            want.samples = 1024;
            dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
            if (dev) SDL_PauseAudioDevice(dev, 0);
            else fprintf(stderr, "no audio: %s\n", SDL_GetError());
            if (dev) {
                spc_init(&spc);
                spc.debug = getenv("SBM2_SPCDBG") != nullptr;
                sound = true;
                snes_apu_tap = apu_tap;
            }
        }
    } else if (o.wav) {
        spc_init(&spc);
        spc.debug = getenv("SBM2_SPCDBG") != nullptr;
        sound = true;
        snes_apu_tap = apu_tap;
    }
    clk0 = m.clock;
    if (o.wav && !(wav = wav_open(o.wav))) { fprintf(stderr, "can't write %s\n", o.wav); return 2; }

    static const struct { SDL_Scancode k; uint16_t b; } keys[] = {
        {SDL_SCANCODE_UP, PAD_UP}, {SDL_SCANCODE_DOWN, PAD_DOWN}, {SDL_SCANCODE_LEFT, PAD_LEFT},
        {SDL_SCANCODE_RIGHT, PAD_RIGHT}, {SDL_SCANCODE_Z, PAD_B}, {SDL_SCANCODE_X, PAD_A},
        {SDL_SCANCODE_A, PAD_Y}, {SDL_SCANCODE_S, PAD_X}, {SDL_SCANCODE_Q, PAD_L},
        {SDL_SCANCODE_W, PAD_R}, {SDL_SCANCODE_RETURN, PAD_START}, {SDL_SCANCODE_RSHIFT, PAD_SELECT},
    };
    static const struct { SDL_GameControllerButton k; uint16_t b; } buttons[] = {
        {SDL_CONTROLLER_BUTTON_DPAD_UP, PAD_UP}, {SDL_CONTROLLER_BUTTON_DPAD_DOWN, PAD_DOWN},
        {SDL_CONTROLLER_BUTTON_DPAD_LEFT, PAD_LEFT}, {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, PAD_RIGHT},
        {SDL_CONTROLLER_BUTTON_A, PAD_B}, {SDL_CONTROLLER_BUTTON_B, PAD_A},
        {SDL_CONTROLLER_BUTTON_X, PAD_Y}, {SDL_CONTROLLER_BUTTON_Y, PAD_X},
        {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, PAD_L}, {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, PAD_R},
        {SDL_CONTROLLER_BUTTON_START, PAD_START}, {SDL_CONTROLLER_BUTTON_BACK, PAD_SELECT},
    };

    // one 60th of a second of the sound CPU, resampled to 48 kHz and handed to SDL (and --wav)
    auto sound_frame = [&](bool keep) {
        spc_t0 += kFrameCycles;
        spc_run_until(&spc, spc_t0);
        int16_t out48[1600];
        resample_frame(spc.samples, spc.nsamples / 2, out48);
        spc.nsamples = 0;
        if (!keep) return;
        if (wav) wav_write(wav, out48);
        if (dev && SDL_GetQueuedAudioSize(dev) < 4u * 800 * 4 * 3)   // drop when far ahead
            SDL_QueueAudio(dev, out48, sizeof out48);
    };

    long frames_done = 0;
    double next = 0;
    int rc = 0;
    for (;;) {
        if (o.frames >= 0 && frames_done >= o.frames) break;
        int fast = 1;
        if (!headless) {
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                if (e.type == SDL_QUIT) goto done;
                if (e.type == SDL_KEYDOWN && e.key.keysym.scancode == SDL_SCANCODE_F11)
                    SDL_SetWindowFullscreen(win, SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN_DESKTOP ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
            }
            const uint8_t *ks = SDL_GetKeyboardState(nullptr);
            if (ks[SDL_SCANCODE_ESCAPE]) break;
            if (!o.replay && !o.script) {
                uint16_t p = 0;
                for (auto &k : keys) if (ks[k.k]) p |= k.b;
                if (pad) {
                    for (auto &b : buttons) if (SDL_GameControllerGetButton(pad, b.k)) p |= b.b;
                    int ax = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX);
                    int ay = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
                    if (ax < -12000) p |= PAD_LEFT;
                    if (ax > 12000) p |= PAD_RIGHT;
                    if (ay < -12000) p |= PAD_UP;
                    if (ay > 12000) p |= PAD_DOWN;
                }
                // a hook that runs a whole frame driver can pass several NMIs in one step: hold the pad
                for (uint32_t k = 0; k < 8 && m.frame + k < cap; k++) pads[m.frame + k] = p;
            }
            if (ks[SDL_SCANCODE_TAB]) fast = 8;
        }
        for (int k = 0; k < fast; k++) {
            if (sound) clk0 = m.clock;
            int r = o.interp ? 0 : native_run_frame(&m);
            if (o.interp) {
                // the pure interpreter, same end of frame (run_frame in hybrid.c)
                long n = 0;
                do {
                    snes_step(&m);
                    if (++n > 50000000) { r = -1; break; }
                } while (!(m.wait_at[m.cpu.pc] && snes_wait_point(&m, (uint32_t)m.cpu.pb << 16 | m.cpu.pc) == WAIT_EXIT));
            }
            if (r) { fprintf(stderr, "stuck at frame %ld\n", frames_done); rc = 1; goto done; }
            if (o.replay && m.pad_pos >= m.npads) { goto done; }
            frames_done++;
            if (headless) {
                if (o.check) printf("%ld %016llx\n", frames_done, (unsigned long long)wram_hash());
                if (o.check && !o.interp) dead_scratch_poison(m.wram, uint32_t(m.cpu.pb) << 16 | m.cpu.pc);
            } else {
                ppu_vblank(&m);
                for (int y = 1; y <= 224; y++) ppu_line(&m, y);
            }
            if (sound) {
                sound_frame(true);
                // The game's upload loops wait on the sound CPU. Here the fake APU answers at once, so
                // the game would race ahead of a song upload that takes the real driver seconds (and
                // the next pack would cut it off). Hold the game until the sound CPU has caught up,
                // running it flat out; what it plays meanwhile (nothing: the pack is being replaced)
                // is not sent to the speakers.
                while (spc.qlen > kSoundBacklog) sound_frame(false);
            }
        }
        if (!headless) {
            SDL_UpdateTexture(tex, nullptr, ppu.pixels, 256 * 4);
            SDL_RenderClear(ren);
            SDL_RenderCopy(ren, tex, nullptr, nullptr);
            SDL_RenderPresent(ren);
            if (!o.uncapped && !o.wav) {
                double now = (double)SDL_GetTicks64();
                next = next > 0 && next > now - 100 ? next + 1000.0 / 60 * (fast == 8 ? 1.0 / 8 : 1.0) : now + 1000.0 / 60;
                if (next > now + 1) SDL_Delay((uint32_t)(next - now));
            }
        }
    }
done:
    if (o.shot) {
        ppu_vblank(&m);
        for (int y = 1; y <= 224; y++) ppu_line(&m, y);
        SDL_Surface *s = SDL_CreateRGBSurfaceWithFormatFrom(ppu.pixels, 256, 224, 32, 256 * 4, SDL_PIXELFORMAT_XRGB8888);
        if (!s || SDL_SaveBMP(s, o.shot)) { fprintf(stderr, "can't write %s\n", o.shot); rc = 1; }
        SDL_FreeSurface(s);
    }
    if (wav) wav_close(wav);
    if (dev) SDL_CloseAudioDevice(dev);
    if (!headless) SDL_Quit();
    if (o.check) fprintf(stderr, "%ld logic frames\n", frames_done);
    return rc;
}
