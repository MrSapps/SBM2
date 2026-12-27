// The ending's wheel: it turns on the plane and zooms in on the middle, with the emblem in front of it. When it is
// near the screen fades out.
#include "ending.hpp"
#include "screens.hpp"
#include "scene.hpp"
#include "scene_graphics.hpp"
#include "screen.hpp"
#include "scene_plane.hpp"
#include "scene_screen.hpp"
#include "scene_tasks.hpp"
#include "sound.hpp"
#include "data.hpp"

namespace {

using scene::Task;

// The steps that others go on to.
void emblem_open(Task t), spin(Task t), emblem(Task t), fade(Task t);

constexpr data::Ref kBanks = data::Name::EndingWheelBanks, kPalettes = data::Name::EndingWheelPalettes, kMap = data::Name::EndingWheelMap;
constexpr data::Ref kEmblemScript = data::Name::EndingWheelEmblemScript;

// The wheel starts at a zoom of 0x1000 (the plane's scale) and shrinks it to 0x40; it turns 9 degrees a frame.
constexpr uint16_t kStartZoom = 0x1000, kNear = 0x40, kFadeFrames = 0x20;
constexpr uint16_t kCentreX = 0x7C, kCentreY = 0x84, kEmblemAt = 0x80;
constexpr uint16_t kFullTurn = 0x0169, kTurnStep = 9;
constexpr uint16_t kSlowZoom = 0x100, kFastZoom = 0x800, kScrollPeriodMask = 3;

struct Wheel { uint16_t zoom, angle, scroll; };
Wheel &own(Task t) { return t.own<Wheel>(); }

void open(Task t) {
    if (!t.waited()) return;
    scene_screen::turn_off();
    scene_plane::set_sprites(true);
    scene::load_banks(kBanks);
    scene_graphics::Loader::unpack_nibbles(ending::kTiles);
    scene_graphics::Loader::copy_rows(kMap);
    scene::load_palettes(kPalettes);
    scene_graphics::Loader::clear_scroll();
    t.start(emblem_open);
    t.start(scene::fade_in);
    sound::play(sound::Effect::CueEndingPicture);
    scene_plane::enter();
    scene_plane::zoom_about(kStartZoom, kCentreX, kCentreY);
    scene_plane::set_settings(ending::kPlaneSettings);
    own(t) = {kStartZoom, 0, 0};
    t.go_on(spin);
}

void emblem_open(Task t) {
    t.place(kEmblemAt, kEmblemAt);
    t->look = 0;
    t.go_on(emblem);
}

// (its script starts again every frame)
void emblem(Task t) {
    t.show(kEmblemScript);
    t.draw();
}

// The layer scrolls (the faster the nearer the wheel is), the matrix is set for the zoom and the angle, the zoom
// shrinks by a fraction of itself and the angle moves on.
void turn(Task t) {
    const uint16_t zoom = own(t).zoom;
    if (zoom < kFastZoom) {
        const bool slow = zoom >= kSlowZoom;
        if (!slow || !(zoom & kScrollPeriodMask)) {
            const uint16_t y = uint16_t(own(t).scroll + (slow ? 1 : 2));
            own(t).scroll = y;
            g_state->scene.scroll1_x = y;
            g_state->scene.scroll1_y = y;
        }
    }
    scene_screen::turn_plane(zoom, own(t).angle);
    // slower the further it is: a eighth below 0x100, a sixteenth below 0x200, a 32nd below 0x400, else a 64th
    const unsigned shifts = 3 + (zoom >= 0x100) + (zoom >= 0x200) + (zoom >= 0x400);
    const uint16_t shrunk = uint16_t(zoom - (zoom >> shifts));
    if (!(shrunk & 0x8000)) own(t).zoom = shrunk;
    uint16_t angle = uint16_t(own(t).angle + kTurnStep);
    if (angle >= kFullTurn) angle -= kFullTurn;
    own(t).angle = angle;
}

void spin(Task t) {
    turn(t);
    if (scene::fading() || own(t).zoom >= kNear) return;
    t->wait = kFadeFrames;
    t.start(scene::fade_out);
    sound::fade_out_music();
    t.go_on(fade);
}

void fade(Task t) {
    turn(t);
    if (!t.waited()) return;
    scene_task::TaskList::clear();
    core::Screen::set_up_scene();
    t.go_on(screens::ending_credits);
}

}  // namespace

void screens::ending_wheel(Task t) { open(t); }
