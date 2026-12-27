// The game for the PC: a window, sound, the keyboard and game controllers.
//
//   sbm2 [ASSETS]                   play; ASSETS is the folder build/port/assets made from the ROM (docs/assets.md),
//                                   "assets" if none is given; the ROM itself will do too
//   sbm2 ... --replay FILE          play a recorded game (recording.hpp) in the window
//   sbm2 ... --replay FILE --check [-n N]
//                                   no window: print "<frame> <hash of the memory>" for every frame
//   sbm2 ... --replay FILE --golden [--every K]
//                                   no window: a line a frame that tells nothing of the inside (golden.hpp); the
//                                   picture is drawn every K-th frame
//   options: -n N frames, -u run uncapped, --no-audio, --scale K,
//            --wav FILE  no window: the sound as a WAV file
//            --shot FILE.bmp  no window: run (a replay, -n N frames) and save the last picture
//
// Keys: arrows, Z = B, X = A, A = Y, S = X, Q = L, W = R, Enter = Start, Right Shift = Select,
// Tab = run 8x faster, F11 = fullscreen, Esc = quit. Game controllers are pads 1 to 5.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <cmath>
#include <vector>

extern "C" {
#include "spc.h"
}
#include <SDL2/SDL.h>

#include "game/game.hpp"
#include "game_data.hpp"
#include "golden.hpp"
#include "recording.hpp"

namespace {

Snes m;
video::Picture picture;
uint32_t pixels[video::kWidth * video::kHeight];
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

extern "C" {
#include "dead_scratch.h"
}

// All of the memory but the stack and what is known to be of no use.
uint64_t wram_hash()
{
    constexpr size_t kStep = sizeof(uint64_t);
    static uint8_t counts[sizeof m.wram];
    if (!counts[0x2000])
        for (uint32_t i = 0; i < sizeof counts; i++) counts[i] = (i >= 0x100 && i < 0x300) || dead_scratch(i) ? 0 : 0xFF;
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < sizeof counts; i += kStep) {
        uint64_t bytes, mask;
        memcpy(&bytes, m.wram + i, kStep);
        memcpy(&mask, counts + i, kStep);
        h = (h ^ (bytes & mask)) * 1099511628211ULL;
        h ^= h >> 32;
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

// The keyboard is pad 1, and so is the first game controller; the others are pads 2 to 5.
core::Input read_pads(const uint8_t *keys, SDL_GameController *const *controllers)
{
    using namespace core;
    static const struct { SDL_Scancode key; Button button; } kKeys[] = {
        {SDL_SCANCODE_UP, kUp}, {SDL_SCANCODE_DOWN, kDown}, {SDL_SCANCODE_LEFT, kLeft}, {SDL_SCANCODE_RIGHT, kRight},
        {SDL_SCANCODE_Z, kB}, {SDL_SCANCODE_X, kA}, {SDL_SCANCODE_A, kY}, {SDL_SCANCODE_S, kX}, {SDL_SCANCODE_Q, kL},
        {SDL_SCANCODE_W, kR}, {SDL_SCANCODE_RETURN, kStart}, {SDL_SCANCODE_RSHIFT, kSelect},
    };
    static const struct { SDL_GameControllerButton from; Button button; } kButtons[] = {
        {SDL_CONTROLLER_BUTTON_DPAD_UP, kUp}, {SDL_CONTROLLER_BUTTON_DPAD_DOWN, kDown},
        {SDL_CONTROLLER_BUTTON_DPAD_LEFT, kLeft}, {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, kRight},
        {SDL_CONTROLLER_BUTTON_A, kB}, {SDL_CONTROLLER_BUTTON_B, kA}, {SDL_CONTROLLER_BUTTON_X, kY}, {SDL_CONTROLLER_BUTTON_Y, kX},
        {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, kL}, {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, kR},
        {SDL_CONTROLLER_BUTTON_START, kStart}, {SDL_CONTROLLER_BUTTON_BACK, kSelect},
    };
    constexpr int kStickPushed = 12000;
    Input input;
    for (auto &k : kKeys) if (keys[k.key]) input.held[0] |= k.button;
    for (int n = 0; n < Input::kPads; n++) {
        SDL_GameController *const c = controllers[n];
        if (!c) continue;
        input.plugged[n] = true;
        for (auto &b : kButtons) if (SDL_GameControllerGetButton(c, b.from)) input.held[n] |= b.button;
        const int x = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTX), y = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTY);
        if (x < -kStickPushed) input.held[n] |= kLeft;
        if (x > kStickPushed) input.held[n] |= kRight;
        if (y < -kStickPushed) input.held[n] |= kUp;
        if (y > kStickPushed) input.held[n] |= kDown;
    }
    return input;
}

struct Options {
    const char *data = nullptr, *replay = nullptr;
    bool check = false, golden = false, uncapped = false, audio = true;
    const char *shot = nullptr;  // --shot PATH: the last picture as a BMP
    const char *wav = nullptr;   // --wav PATH: also write the 48 kHz stereo frames queued to SDL
    long frames = -1, every = 1;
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
        else if (!strcmp(s, "--golden")) o.golden = true;
        else if (!strcmp(s, "--every") && i + 1 < argc) o.every = atol(argv[++i]);
        else if (!strcmp(s, "-u")) o.uncapped = true;
        else if (!strcmp(s, "--no-audio")) o.audio = false;
        else if (!strcmp(s, "--wav") && i + 1 < argc) o.wav = argv[++i];
        else if (!strcmp(s, "--shot") && i + 1 < argc) o.shot = argv[++i];
        else if (!strcmp(s, "-n") && i + 1 < argc) o.frames = atol(argv[++i]);
        else if (!strcmp(s, "--scale") && i + 1 < argc) o.scale = atoi(argv[++i]);
        else if (s[0] != '-' && !o.data) o.data = s;
        else {
            fprintf(stderr, "bad option %s\n", s);
            fprintf(stderr, "usage: sbm2 [ASSETS | ROM] [--replay run.inputs] [--check] [-n N] [-u] [--no-audio] [--wav PATH] [--shot PATH] [--scale K]\n");
            return 2;
        }
    }
    if (!o.data) o.data = "assets";
    if ((o.check || o.golden) && !o.replay) { fprintf(stderr, "--check and --golden need --replay\n"); return 2; }
    if (o.every < 1) o.every = 1;
    if (!game_data::load(m, o.data)) return 2;

    snes_power(&m);
    recording::Pads replay;
    if (o.replay) {
        if (!recording::load(o.replay, replay)) return 2;
        if (o.frames < 0) o.frames = long(replay.size());
    }
    // --check and --wav run without SDL at all: no window, no audio device (a driver or display
    // connection that blocks would also swallow SIGTERM), no real-time pacing.
    const bool headless = o.check || o.golden || o.wav || o.shot;
    game::use(m, picture);

    SDL_Window *win = nullptr;
    SDL_Renderer *ren = nullptr;
    SDL_Texture *tex = nullptr;
    SDL_AudioDeviceID dev = 0;
    SDL_GameController *pads[core::Input::kPads] = {};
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
        for (int i = 0, n = 0; i < SDL_NumJoysticks() && n < core::Input::kPads; i++)
            if (SDL_IsGameController(i) && (pads[n] = SDL_GameControllerOpen(i))) n++;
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
    if (o.golden) snes_apu_tap = golden::watch_sound;
    clk0 = m.clock;
    game::start();
    if (o.wav && !(wav = wav_open(o.wav))) { fprintf(stderr, "can't write %s\n", o.wav); return 2; }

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
    core::Input input;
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
            if (!o.replay) input = read_pads(ks, pads);
            if (ks[SDL_SCANCODE_TAB]) fast = 8;
        }
        for (int k = 0; k < fast; k++) {
            if (sound) clk0 = m.clock;
            game::run_logic();
            if (o.replay) input = size_t(frames_done) < replay.size() ? replay[size_t(frames_done)] : 0;
            game::end_frame(input);
            frames_done++;
            if (headless) {
                if (o.golden) {
                    const bool draw = frames_done % o.every == 0;
                    if (draw) video::draw(picture, pixels);
                    golden::print_frame(frames_done, m, draw ? pixels : nullptr);
                }
                if (o.check) printf("%ld %016llx\n", frames_done, (unsigned long long)wram_hash());
                if (o.check) dead_scratch_poison(m.wram);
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
            video::draw(picture, pixels);
            SDL_UpdateTexture(tex, nullptr, pixels, 256 * 4);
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
        video::draw(picture, pixels);
        SDL_Surface *s = SDL_CreateRGBSurfaceWithFormatFrom(pixels, 256, 224, 32, 256 * 4, SDL_PIXELFORMAT_XRGB8888);
        if (!s || SDL_SaveBMP(s, o.shot)) { fprintf(stderr, "can't write %s\n", o.shot); rc = 1; }
        SDL_FreeSurface(s);
    }
    if (wav) wav_close(wav);
    if (dev) SDL_CloseAudioDevice(dev);
    if (!headless) SDL_Quit();
    if (o.check) fprintf(stderr, "%ld logic frames\n", frames_done);
    return rc;
}
