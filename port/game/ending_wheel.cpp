// The ending's wheel (CC:38E3-3B1E): a wheel on the mode 7 plane turns and zooms in on the middle, with the emblem in
// front of it. When it is near the screen fades out.
//   CC:38E3 open  CC:39E3 emblem open  CC:3A0D emblem  CC:3A23 (the turn)  CC:3AAA spin  CC:3AF3 fade
#include "ending_codes.hpp"
#include "scene.hpp"
#include "scene_graphics.hpp"
#include "scene_plane.hpp"
#include "scene_screen.hpp"
#include "scene_tasks.hpp"
#include "sound.hpp"

namespace {

using scene::Task;

namespace code {
constexpr uint16_t kEmblemOpen = 0x39E3, kEmblem = 0x3A0D, kSpin = 0x3AAA, kSpinFade = 0x3AF3;
}  // namespace code

constexpr uint32_t kBanks = 0xCC7099, kPalettes = 0xCC7171, kMap = 0xCD731E;
constexpr uint32_t kEmblemScript = 0xC7FA07;
constexpr uint32_t kLayerScrollX = 0x7F4022, kLayerScrollY = 0x7F4024;

// The wheel starts at a zoom of $1000 (the plane's scale) and shrinks it to $40; it turns 9 degrees a frame.
constexpr uint16_t kStartZoom = 0x1000, kNear = 0x40, kFadeFrames = 0x20;
constexpr uint16_t kCentreX = 0x7C, kCentreY = 0x84, kEmblemAt = 0x80;
constexpr uint16_t kFullTurn = 0x0169, kTurnStep = 9;
constexpr uint16_t kSlowZoom = 0x100, kFastZoom = 0x800, kScrollPeriodMask = 3;

// What the task keeps: the zoom and the angle, the scroll (in the sprite's y), the second wait; and two words
// the original clears (the emblem's, unread).
constexpr uint16_t kZoom = 0x30, kAngle = 0x32, kScroll = Task::Y, kTimer = 0x22, kUnread1 = 0x2C, kUnread2 = 0x2E;

void open(Task t) {
    if (!t.waited(kTimer)) return;
    scene_screen::turn_off();
    scene_plane::set_sprite_sizes(ending::kBigObjects);
    scene::load_banks(kBanks);
    scene_graphics::Loader::unpack_nibbles(ending::kTiles);
    scene_graphics::Loader::copy_rows(kMap);
    scene::load_palettes(kPalettes);
    scene_graphics::Loader::clear_scroll();
    t.start(code::kEmblemOpen);
    t.start(scene::kFadeIn);
    sound::play(sound::Effect::CueEndingPicture);
    scene_plane::enter();
    scene_plane::zoom_about(kStartZoom, kCentreX, kCentreY);
    scene_plane::set_settings(ending::kPlaneSettings);
    t.u16(kZoom) = kStartZoom;
    t.u16(kUnread1) = 2;
    t.u16(kUnread2) = 0;
    t.u16(kScroll) = 0;
    t.go_on_at(code::kSpin);
}

void emblem_open(Task t) {
    t.place(kEmblemAt, kEmblemAt);
    t.u8(Task::Flags) = 0;
    t.go_on_at(code::kEmblem);
}

// (its script starts again every frame)
void emblem(Task t) {
    t.show(kEmblemScript);
    t.draw();
}

// The layer scrolls (the faster the nearer the wheel is), the matrix is set for the zoom and the angle, the zoom
// shrinks by a fraction of itself and the angle moves on.
void turn(Task t) {
    const uint16_t zoom = t.u16(kZoom);
    if (zoom < kFastZoom) {
        const bool slow = zoom >= kSlowZoom;
        if (!slow || !(zoom & kScrollPeriodMask)) {
            const uint16_t y = uint16_t(t.u16(kScroll) + (slow ? 1 : 2));
            t.u16(kScroll) = y;
            wram::u16(kLayerScrollX) = y;
            wram::u16(kLayerScrollY) = y;
        }
    }
    scene_screen::turn_plane(zoom, t.u16(kAngle));
    // slower the further it is: a eighth below $100, a sixteenth below $200, a 32nd below $400, else a 64th
    const unsigned shifts = 3 + (zoom >= 0x100) + (zoom >= 0x200) + (zoom >= 0x400);
    const uint16_t shrunk = uint16_t(zoom - (zoom >> shifts));
    if (!(shrunk & 0x8000)) t.u16(kZoom) = shrunk;
    uint16_t angle = uint16_t(t.u16(kAngle) + kTurnStep);
    if (angle >= kFullTurn) angle -= kFullTurn;
    t.u16(kAngle) = angle;
}

void spin(Task t) {
    turn(t);
    if (scene::fading() || t.u16(kZoom) >= kNear) return;
    t.u16(kTimer) = kFadeFrames;
    t.start(scene::kFadeOut);
    sound::send_volume();
    t.go_on_at(code::kSpinFade);
}

void fade(Task t) {
    turn(t);
    if (!t.waited(kTimer)) return;
    scene_task::TaskList::clear();
    scene_graphics::Loader::write_registers();
    t.go_on_at(ending::code::kCredits);
}

}  // namespace

extern "C" {
void Scenes_EndingWheelOpen(void) { scene::run(open); }
void Scenes_EndingEmblemOpen(void) { scene::run(emblem_open); }
void Scenes_EndingEmblem(void) { scene::run(emblem); }
void Scenes_EndingWheelSpin(void) { scene::run(spin); }
void Scenes_EndingWheelFade(void) { scene::run(fade); }
}
