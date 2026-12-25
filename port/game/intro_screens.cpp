// The scenes before the title (CC:03F4-0C0B): the first scene (five bombers falling past a backdrop), the second
// (five more, with palette fades) and the banner (the logo zooming out on the turned plane). Start or A skips the
// rest. The code that follows is the title (title_screen.cpp).
#include "menu.hpp"
#include "palette_fades.hpp"
#include "scene.hpp"
#include "scene_codes.hpp"
#include "scene_graphics.hpp"
#include "scene_plane.hpp"
#include "scene_screen.hpp"
#include "sound.hpp"

namespace {

using scene::Task;

// The codes of the tasks.
namespace code {
constexpr uint16_t kWait = 0x04D0, kFade = 0x0529, kSecondOpen = 0x0554, kSecondRun = 0x0610, kSecondFade = 0x06A0;
constexpr uint16_t kBannerOpen = 0x06C4, kBannerZoom = 0x079E, kBannerHold = 0x0817, kSkipHold = 0x0889;
constexpr uint16_t kEmblemOpen = 0x0BB7, kEmblemRun = 0x0BE1;
constexpr uint16_t kSpriteDrift = 0x0A1E, kSpriteWait = 0x0B79, kSpriteShow = 0x0B9F;
}  // namespace code

// The screen's own task keeps the speed the bombers fall at and the frames the scene has left; the sprites read both.
constexpr uint16_t kFallSpeed = 0x20, kTimer = 0x22, kFlips = 0x24, kZoom = 0x30;
constexpr uint32_t kSceneFallSpeed = 0x7F0020, kSceneTimer = 0x7F0022;
constexpr uint16_t kFallsAt = 0x80, kFadeFrames = 0x20;
constexpr uint16_t kFirstFrames = 0x0240, kSecondFrames = 0x01C0, kBannerFrames = 0x0140, kShowFrames = 0x30;
constexpr uint16_t kPaletteFadeEvery = 0x7F;           // the second scene starts a palette fade every 128 frames

constexpr uint32_t kSongs = 0xC3A2A3;
constexpr uint8_t kTune = 3;
constexpr scene::Graphics kFirstGraphics = {0xCC70FD, 0xCC7039, 0xCC710F};
constexpr scene::Graphics kSecondGraphics = {0xCC715F, 0xCC712F, 0xCC711F};
constexpr uint16_t kFirstSprites[] = {0x08C4, 0x0910, 0x0997, 0x09D2, 0x095C};
constexpr uint16_t kSecondSprites[] = {0x0A2F, 0x0A71, 0x0AB3, 0x0AF5, 0x0B37};

// The second scene's palette fades: two scripts in turn, on palette 1 at speed 5.
constexpr uint32_t kFadeScripts[2] = {0xC2F0AF, 0xC2F14F};
constexpr uint8_t kFadePalette = 1, kFadeSpeed = 5;

// The banner: a picture on the plane, zooming out from 5.75 times, slower as it gets small.
constexpr uint32_t kBannerBanks = 0xCC71D1, kBannerPalettes = 0xCC71A1, kBannerTiles = 0xC7D906, kBannerMap = 0xCD6E7E;
constexpr uint32_t kSkyScroll = 0x7F4024;
constexpr uint16_t kBannerSkyScroll = 0x20, kBannerCentre = 0x80;
constexpr uint16_t kZoomStart = 0x05C0, kZoomSlow = 0x01E0, kZoomStop = 0x0060;
constexpr uint8_t kBannerSprites = 0x63;
constexpr uint32_t kEmblemScripts[2] = {0xC7788D, 0xC77897};
constexpr uint16_t kEmblemX = 0x88, kEmblemY = 0x80;
constexpr uint8_t kEmblemLook = 0x30, kFirstSceneLook = 0x20;

void start_all(Task t, const uint16_t (&codes)[5]) {
    for (const uint16_t c : codes) t.start(c);
}

// Start or A: the music fades, and so does the picture.
void skip(Task t) {
    t.u16(kFallSpeed) = kFallsAt;
    t.u16(kTimer) = kFadeFrames;
    t.start(scene::kFadeOut);
    sound::send_volume();
    t.go_on_at(code::kSkipHold);
}

// The scene is over for now: the picture fades out.
void fade_out(Task t, uint16_t then) {
    t.u16(kTimer) = kFadeFrames;
    t.start(scene::kFadeOut);
    t.go_on_at(then);
}

// ---- the first scene ----

void open_first(Task t) {
    scene::play_music(kSongs, kTune);
    scene_screen::turn_off();
    scene::load_graphics(kFirstGraphics);
    start_all(t, kFirstSprites);
    t.start(scene::kFadeIn);
    t.u16(kTimer) = kFirstFrames;
    t.u16(kFallSpeed) = 0;
    t.go_on_at(code::kWait);
}

void wait_first(Task t) {
    if (scene::fading()) return;
    if (scene::confirmed()) return skip(t);
    t.u16(kFallSpeed) = kFallsAt;
    if (t.waited(kTimer)) fade_out(t, code::kFade);
}

void fade_first(Task t) {
    t.u16(kFallSpeed) = kFallsAt;
    if (!t.waited(kTimer)) return;
    scene_task::TaskList::clear();
    t.go_on_at(code::kSecondOpen);
}

// ---- the second scene ----

void open_second(Task t) {
    scene_screen::turn_off();
    scene::load_graphics(kSecondGraphics);
    start_all(t, kSecondSprites);
    t.start(scene::kFadeIn);
    t.u16(kTimer) = kSecondFrames;
    t.go_on_at(code::kSecondRun);
}

void run_second(Task t) {
    if ((scene::frame_count() & kPaletteFadeEvery) == 0) {
        const uint8_t turn = ++t.u8(kFlips);
        palette_fades::start(kFadePalette, kFadeScripts[turn & 1], kFadeSpeed);
    }
    if (scene::fading()) return;
    if (scene::confirmed()) return skip(t);
    if (t.waited(kTimer)) fade_out(t, code::kSecondFade);
}

void fade_second(Task t) {
    if (!t.waited(kTimer)) return;
    scene_task::TaskList::clear();
    t.go_on_at(code::kBannerOpen);
}

// ---- the banner ----

void open_banner(Task t) {
    scene_screen::turn_off();
    scene_plane::set_sprite_sizes(kBannerSprites);
    scene::load_banks(kBannerBanks);
    scene_graphics::Loader::unpack_nibbles(kBannerTiles);
    scene_graphics::Loader::copy_rows(kBannerMap);
    t.start(code::kEmblemOpen);
    scene::load_palettes(kBannerPalettes);
    scene_graphics::Loader::clear_scroll();
    wram::u16(kSkyScroll) = kBannerSkyScroll;
    t.start(scene::kFadeIn);
    scene_plane::enter();
    scene_plane::zoom_about(kZoomStart, kBannerCentre, kBannerCentre);
    t.u16(kZoom) = kZoomStart;
    t.u16(kTimer) = kBannerFrames;
    t.go_on_at(code::kBannerZoom);
}

void zoom_banner(Task t) {
    uint16_t zoom = t.u16(kZoom);
    scene_plane::set_zoom(zoom);
    if (zoom >= kZoomStop) {                           // the zoom slows as the banner gets small
        zoom -= 2;
        if (zoom >= kZoomSlow) zoom -= 2;
    }
    t.u16(kZoom) = zoom;
    if (scene::fading()) return;
    if (scene::confirmed()) return skip(t);
    if (!t.waited(kTimer)) return;
    t.u16(kFallSpeed) = kFallsAt;
    fade_out(t, code::kBannerHold);
}

// The banner goes on shrinking while it fades, then the title follows.
void hold_banner(Task t, uint16_t next) {
    const uint16_t zoom = t.u16(kZoom);
    scene_plane::set_zoom(zoom);
    t.u16(kZoom) = uint16_t(zoom - 1);
    if (!t.waited(kTimer)) return;
    scene_task::TaskList::clear();
    scene_graphics::Loader::write_registers();
    t.go_on_at(next);
}
void hold_banner_then_title(Task t) { hold_banner(t, scene::to::kTitleAgain); }
void hold_skipped_then_title(Task t) { hold_banner(t, scene::to::kTitle); }

void open_emblem(Task t) {
    t.place(kEmblemX, kEmblemY);
    t.u8(Task::Flags) = kEmblemLook;
    t.go_on_at(code::kEmblemRun);
}

// One of the emblem's two layers: its script starts again every frame.
void emblem_layer(Task t, unsigned layer) {
    t.show(kEmblemScripts[layer]);
    t.draw();
}
void run_emblem(Task t) {
    emblem_layer(t, 0);
    emblem_layer(t, 1);
}
void run_emblem_second(Task t) { emblem_layer(t, 1); }

// ---- the bombers ----

// First scene: a bomber that falls, perhaps with a shadow task of its own beside it.
struct FirstSprite { uint16_t shadow, x, y; uint32_t script; };
constexpr FirstSprite kFirst[] = {
    {0x3473, 0x80, 0xFFE0, 0xC7FEEE}, {0x34DB, 0xB4, 0xFFB0, 0xC7FEF3}, {0, 0x80, 0xFF80, 0xC7FEF8},
    {0, 0x50, 0xFFB0, 0xC7FF05},      {0x3515, 0x80, 0xFFB0, 0xC7FF12},
};
template <unsigned n> void first_sprite(Task t) {
    const FirstSprite &s = kFirst[n - 1];
    if (s.shadow) t.start(s.shadow);
    t.place(s.x, s.y);
    t.u8(Task::Flags) = kFirstSceneLook;
    t.show(s.script);
    t.go_on_at(code::kSpriteDrift);
}

void drift_sprite(Task t) {
    menu::TaskPosition(t.record()).move_y(wram::u16(kSceneFallSpeed));
    t.draw();
}

// Second scene: a bomber that waits until the scene's frames have run down to its own delay.
struct SecondSprite { uint16_t x, y, delay; uint8_t look; uint32_t script; };
constexpr SecondSprite kSecond[] = {
    {0x40, 0x68, 0x160, 0x32, 0xC7FF28}, {0xC0, 0x68, 0x130, 0x34, 0xC7FF31}, {0x60, 0x88, 0x100, 0x36, 0xC7FF5A},
    {0xA0, 0x88, 0xD0, 0x30, 0xC7FF17},  {0x80, 0xA8, 0xA0, 0x38, 0xC7FF5F},
};
template <unsigned n> void second_sprite(Task t) {
    const SecondSprite &s = kSecond[n - 1];
    t.place(s.x, s.y);
    t.u16(kTimer) = s.delay;
    t.u8(Task::Flags) = s.look;
    t.show(s.script);
    t.go_on_at(code::kSpriteWait);
}

void wait_sprite(Task t) {
    if (wram::u16(kSceneTimer) >= t.u16(kTimer)) return;
    t.u16(kTimer) = kShowFrames;
    t.go_on_at(code::kSpriteShow);
}

// Drawn every second frame while its 48 frames run out.
void show_sprite(Task t) {
    if (const uint16_t left = t.u16(kTimer)) {
        t.u16(kTimer) = uint16_t(left - 1);
        if (!((left - 1) & 1)) return;
    }
    t.draw();
}

}  // namespace

extern "C" {
void Scenes_IntroOpen(void) { scene::run(open_first); }
void Scenes_IntroWait(void) { scene::run(wait_first); }
void Scenes_IntroFade(void) { scene::run(fade_first); }
void Scenes_IntroSecondOpen(void) { scene::run(open_second); }
void Scenes_IntroSecondRun(void) { scene::run(run_second); }
void Scenes_IntroSecondFade(void) { scene::run(fade_second); }
void Scenes_IntroBannerOpen(void) { scene::run(open_banner); }
void Scenes_IntroBannerZoom(void) { scene::run(zoom_banner); }
void Scenes_IntroBannerHold(void) { scene::run(hold_banner_then_title); }
void Scenes_IntroSkip(void) { scene::run(skip); }
void Scenes_IntroSkipHold(void) { scene::run(hold_skipped_then_title); }
void Scenes_IntroSprite1(void) { scene::run(first_sprite<1>); }
void Scenes_IntroSprite2(void) { scene::run(first_sprite<2>); }
void Scenes_IntroSprite3(void) { scene::run(first_sprite<3>); }
void Scenes_IntroSprite4(void) { scene::run(first_sprite<4>); }
void Scenes_IntroSprite5(void) { scene::run(first_sprite<5>); }
void Scenes_IntroSpriteDrift(void) { scene::run(drift_sprite); }
void Scenes_IntroSecondSprite1(void) { scene::run(second_sprite<1>); }
void Scenes_IntroSecondSprite2(void) { scene::run(second_sprite<2>); }
void Scenes_IntroSecondSprite3(void) { scene::run(second_sprite<3>); }
void Scenes_IntroSecondSprite4(void) { scene::run(second_sprite<4>); }
void Scenes_IntroSecondSprite5(void) { scene::run(second_sprite<5>); }
void Scenes_IntroSpriteWait(void) { scene::run(wait_sprite); }
void Scenes_IntroSpriteShow(void) { scene::run(show_sprite); }
void Scenes_IntroEmblemOpen(void) { scene::run(open_emblem); }
void Scenes_IntroEmblemRun(void) { scene::run(run_emblem); }          // CC:0BE1: both layers
void Scenes_IntroEmblemSecond(void) { scene::run(run_emblem_second); }   // CC:0BF6
}
