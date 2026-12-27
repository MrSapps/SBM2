// The scenes before the title: the first scene (five bombers falling past a backdrop), the second
// (five more, with palette fades) and the banner (the logo zooming out on the turned plane). Start or A skips the
// rest. The code that follows is the title (title_screen.cpp).
#include "menu.hpp"
#include "palette_fades.hpp"
#include "scene.hpp"
#include "screens.hpp"
#include "scene_graphics.hpp"
#include "screen.hpp"
#include "scene_plane.hpp"
#include "scene_screen.hpp"
#include "sound.hpp"
#include "story_map.hpp"
#include "scene_tasks.hpp"
#include "data.hpp"

namespace {

using scene::Task;

// The steps that others go on to.
void hold_skipped_then_title(Task t), wait_first(Task t), fade_first(Task t), open_second(Task t);
void run_second(Task t), fade_second(Task t), open_banner(Task t), open_emblem(Task t), zoom_banner(Task t);
void hold_banner_then_title(Task t), run_emblem(Task t), drift_sprite(Task t), wait_sprite(Task t);
void show_sprite(Task t);

// What the screen's own task keeps; the first bombers fall by its speed, the second ones wait for its frames.
struct Intro { uint16_t fall_speed, zoom; uint8_t colour_changes; };
Intro &own(Task t) { return t.own<Intro>(); }
constexpr uint16_t kFallsAt = 0x80, kFadeFrames = 0x20;
constexpr uint16_t kFirstFrames = 0x0240, kSecondFrames = 0x01C0, kBannerFrames = 0x0140, kShowFrames = 0x30;
constexpr uint16_t kPaletteFadeEvery = 0x7F;           // the second scene starts a palette fade every 128 frames

constexpr data::Ref kSongs = data::Name::IntroMusic;
constexpr int kTune = 2;
constexpr scene::Graphics kFirstGraphics = {data::Name::SceneBanksStory, data::Name::ScenePalettesIntro1, data::Name::SceneBlocksIntro1};
constexpr scene::Graphics kSecondGraphics = {data::Name::SceneBanksIntro2, data::Name::ScenePalettesIntro2, data::Name::SceneBlocksIntro2};
template <unsigned n> void first_sprite(Task t);
template <unsigned n> void second_sprite(Task t);
constexpr Task::State kFirstSprites[] = {first_sprite<1>, first_sprite<2>, first_sprite<4>, first_sprite<5>, first_sprite<3>};
constexpr Task::State kSecondSprites[] = {second_sprite<1>, second_sprite<2>, second_sprite<3>, second_sprite<4>, second_sprite<5>};

// The second scene's palette fades: two scripts in turn, on palette 1 at speed 5.
constexpr data::Ref kFadeScripts[2] = {data::Name::IntroFadeOutColours, data::Name::IntroFadeInColours};
constexpr uint8_t kFadePalette = 1, kFadeSpeed = 5;

// The banner: a picture on the plane, zooming out from 5.75 times, slower as it gets small.
constexpr data::Ref kBannerBanks = data::Name::IntroBannerBanks, kBannerPalettes = data::Name::IntroBannerPalettes, kBannerTiles = data::Name::BannerTiles, kBannerMap = data::Name::BannerMap;
constexpr uint16_t kBannerSkyScroll = 0x20, kBannerCentre = 0x80;
constexpr uint16_t kZoomStart = 0x05C0, kZoomSlow = 0x01E0, kZoomStop = 0x0060;
constexpr data::Ref kEmblemScripts[2] = {data::Name::IntroEmblemScript1, data::Name::IntroEmblemScript2};
constexpr uint16_t kEmblemX = 0x88, kEmblemY = 0x80;
constexpr uint8_t kEmblemLook = 0x30, kFirstSceneLook = 0x20;

void start_all(Task t, const Task::State (&sprites)[5]) {
    for (const Task::State sprite : sprites) t.start(sprite);
}

// Start or A: the music fades, and so does the picture.
void skip(Task t) {
    own(t).fall_speed = kFallsAt;
    t->wait = kFadeFrames;
    t.start(scene::fade_out);
    sound::fade_out_music();
    t.go_on(hold_skipped_then_title);
}

// The scene is over for now: the picture fades out.
void fade_out(Task t, Task::State then) {
    t->wait = kFadeFrames;
    t.start(scene::fade_out);
    t.go_on(then);
}

// ---- the first scene ----

void open_first(Task t) {
    scene::play_music(kSongs, kTune);
    scene_screen::turn_off();
    scene::load_graphics(kFirstGraphics);
    start_all(t, kFirstSprites);
    t.start(scene::fade_in);
    t->wait = kFirstFrames;
    own(t).fall_speed = 0;
    t.go_on(wait_first);
}

void wait_first(Task t) {
    if (scene::fading()) return;
    if (scene::confirmed()) return skip(t);
    own(t).fall_speed = kFallsAt;
    if (t.waited()) fade_out(t, fade_first);
}

void fade_first(Task t) {
    own(t).fall_speed = kFallsAt;
    if (!t.waited()) return;
    scene_task::TaskList::clear();
    t.go_on(open_second);
}

// ---- the second scene ----

void open_second(Task t) {
    scene_screen::turn_off();
    scene::load_graphics(kSecondGraphics);
    start_all(t, kSecondSprites);
    t.start(scene::fade_in);
    t->wait = kSecondFrames;
    t.go_on(run_second);
}

void run_second(Task t) {
    if ((scene::frame_count() & kPaletteFadeEvery) == 0) {
        const uint8_t turn = ++own(t).colour_changes;
        palette_fades::start(kFadePalette, kFadeScripts[turn & 1], kFadeSpeed);
    }
    if (scene::fading()) return;
    if (scene::confirmed()) return skip(t);
    if (t.waited()) fade_out(t, fade_second);
}

void fade_second(Task t) {
    if (!t.waited()) return;
    scene_task::TaskList::clear();
    t.go_on(open_banner);
}

// ---- the banner ----

void open_banner(Task t) {
    scene_screen::turn_off();
    scene_plane::set_sprites(true);
    scene::load_banks(kBannerBanks);
    scene_graphics::Loader::unpack_nibbles(kBannerTiles);
    scene_graphics::Loader::copy_rows(kBannerMap);
    t.start(open_emblem);
    scene::load_palettes(kBannerPalettes);
    scene_graphics::Loader::clear_scroll();
    g_state->scene.scroll1_y = kBannerSkyScroll;
    t.start(scene::fade_in);
    scene_plane::enter();
    scene_plane::zoom_about(kZoomStart, kBannerCentre, kBannerCentre);
    own(t).zoom = kZoomStart;
    t->wait = kBannerFrames;
    t.go_on(zoom_banner);
}

void zoom_banner(Task t) {
    uint16_t zoom = own(t).zoom;
    scene_plane::set_zoom(zoom);
    if (zoom >= kZoomStop) {                           // the zoom slows as the banner gets small
        zoom -= 2;
        if (zoom >= kZoomSlow) zoom -= 2;
    }
    own(t).zoom = zoom;
    if (scene::fading()) return;
    if (scene::confirmed()) return skip(t);
    if (!t.waited()) return;
    own(t).fall_speed = kFallsAt;
    fade_out(t, hold_banner_then_title);
}

// The banner goes on shrinking while it fades, then the title follows.
void hold_banner(Task t, Task::State next) {
    const uint16_t zoom = own(t).zoom;
    scene_plane::set_zoom(zoom);
    own(t).zoom = uint16_t(zoom - 1);
    if (!t.waited()) return;
    scene_task::TaskList::clear();
    core::Screen::set_up_scene();
    t.go_on(next);
}
void hold_banner_then_title(Task t) { hold_banner(t, screens::title_after_banner); }
void hold_skipped_then_title(Task t) { hold_banner(t, screens::title); }

void open_emblem(Task t) {
    t.place(kEmblemX, kEmblemY);
    t->look = kEmblemLook;
    t.go_on(run_emblem);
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

// ---- the bombers ----

// First scene: a bomber that falls, perhaps with blinking lights.
struct FirstSprite { Task::State lights; uint16_t x, y; data::Ref script; };
constexpr FirstSprite kFirst[] = {
    {story_map::castle1_lights, 0x80, 0xFFE0, data::Name::StoryMapCastleScript1}, {story_map::castle2_lights, 0xB4, 0xFFB0, data::Name::StoryMapCastleScript2}, {nullptr, 0x80, 0xFF80, data::Name::StoryMapCastleScript3},
    {nullptr, 0x50, 0xFFB0, data::Name::StoryMapCastleScript4},      {story_map::castle5_lights, 0x80, 0xFFB0, data::Name::StoryMapCastleScript5},
};
void start_first(Task t, const FirstSprite &s) {
    if (s.lights) t.start(s.lights);
    t.place(s.x, s.y);
    t->look = kFirstSceneLook;
    t.show(s.script);
    t.go_on(drift_sprite);
}
template <unsigned n> void first_sprite(Task t) { start_first(t, kFirst[n - 1]); }

void drift_sprite(Task t) {
    t.move_y(own(scene::screen_task()).fall_speed);
    t.draw();
}

// Second scene: a bomber that waits until the scene's frames have run down to its own delay.
struct SecondSprite { uint16_t x, y, delay; uint8_t look; data::Ref script; };
constexpr SecondSprite kSecond[] = {
    {0x40, 0x68, 0x160, 0x32, data::Name::StoryMapWayScript2}, {0xC0, 0x68, 0x130, 0x34, data::Name::StoryMapWayScript3}, {0x60, 0x88, 0x100, 0x36, data::Name::StoryMapWayScript4},
    {0xA0, 0x88, 0xD0, 0x30, data::Name::StoryMapWayScript1},  {0x80, 0xA8, 0xA0, 0x38, data::Name::StoryMapWayScript5},
};
template <unsigned n> void second_sprite(Task t) {
    const SecondSprite &s = kSecond[n - 1];
    t.place(s.x, s.y);
    t->wait = s.delay;
    t->look = s.look;
    t.show(s.script);
    t.go_on(wait_sprite);
}

void wait_sprite(Task t) {
    if (scene::screen_task()->wait >= t->wait) return;
    t->wait = kShowFrames;
    t.go_on(show_sprite);
}

// Drawn every second frame while its 48 frames run out.
void show_sprite(Task t) {
    if (const uint16_t left = t->wait) {
        t->wait = uint16_t(left - 1);
        if (!((left - 1) & 1)) return;
    }
    t.draw();
}

}  // namespace

void screens::intro(Task t) { open_first(t); }
