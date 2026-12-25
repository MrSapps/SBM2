// The ending's credits (CC:3B1F-3E79). The text is typed a line at a time on a layer, then the plane (mode 7) it is
// on zooms in, and the screen fades out.
//   CC:3B1F open  CC:3C32 wait  CC:3C63 type  CC:3D86 zoom  CC:3E05 fade
#include "core.hpp"
#include "ending_codes.hpp"
#include "scene.hpp"
#include "scene_graphics.hpp"
#include "scene_plane.hpp"
#include "scene_screen.hpp"
#include "scene_tasks.hpp"
#include "menu.hpp"

namespace {

using scene::Task;

namespace code {
constexpr uint16_t kType = 0x3C63, kWait = 0x3C32, kZoom = 0x3D86, kZoomFade = 0x3E05;
}  // namespace code

constexpr uint32_t kSongs = 0xC3A25B;
constexpr uint8_t kTune = 3;
constexpr uint32_t kBanks = 0xCC70AB, kPalettes = 0xCC70BD, kBlocks = 0xCC70ED, kMap = 0xCD6E7E, kText = 0xCC81E4;
constexpr uint32_t kLayerScrollX = 0x7F4022, kLayerScrollY = 0x7F4024;

constexpr uint16_t kFirstZoom = 0x0100, kCentre = 0x80, kScrollX = 0x0200;
constexpr uint16_t kPlaneZoom = 0x2000, kPlaneCentreY = 0x74, kPlaneScrollY = 4;
constexpr uint16_t kWaitFrames = 0x40, kZoomFrames = 0x1A0, kFadeFrames = 0x20;

// What the task keeps: a second wait; the zoom; the text's pointer (a word, then its bank); the VRAM word its line
// starts at and the one the next tile goes to.
constexpr uint16_t kTimer = 0x22, kZoom = 0x30, kText0 = 0x30, kTextBank = 0x32, kLine = 0x34, kCursor = 0x36;
constexpr uint16_t kUnread = Task::Wait;     // (set at the end, nothing reads it)

// The text: bytes are the characters (the font's tiles), $0A ends a line, $FF the text. The text layer's rows are
// 32 words apart; a line is cleared after it has gone by.
constexpr uint8_t kNewline = 0x0A, kTextEnd = 0xFF, kSpace = 0x20;
constexpr uint8_t kBlankTile = 0x8F, kFirstLetter = 0x40, kDigitShift = 0x50, kTileShift = 0x40;
constexpr uint16_t kTextVram = 0x1047, kRowStep = 0x80, kRowMask = 0x3FC0, kClearAhead = 0x2F80, kClearBytes = 0x40,
                   kVramMask = 0x3FFF;
constexpr uint16_t kTypePeriod = 8;     // (a line every 8 scroll steps)

void open(Task t) {
    scene_screen::turn_off();
    scene::play_music(kSongs, kTune);
    scene::load_banks(kBanks);
    scene::load_palettes(kPalettes);
    menu::TileBlocks::draw_list_plain(kBlocks);
    scene_graphics::Loader::unpack_nibbles(ending::kTiles);
    scene_graphics::Loader::copy_rows(kMap);
    scene_plane::enter();
    scene_plane::set_sprite_sizes(ending::kSmallObjects);
    scene_plane::set_settings(0);
    scene_plane::zoom_about(kFirstZoom, kCentre, kCentre);
    scene_graphics::Loader::clear_scroll();
    wram::u16(kLayerScrollX) = kScrollX;
    t.set_pointer(kText0, kText);
    t.u16(kLine) = kTextVram;
    t.u16(kCursor) = kTextVram;
    t.start(ending::code::kCast);
    t.u16(kTimer) = kWaitFrames;
    t.go_on_at(code::kWait);
}

void wait(Task t) {
    if (!t.waited(kTimer)) return;
    t.start(scene::kFadeIn);
    t.go_on_at(code::kType);
}

uint8_t tile_of(uint8_t c) {
    uint8_t tile = c == kSpace ? kBlankTile : c;
    if (tile < kFirstLetter) tile = uint8_t(tile + kDigitShift);
    return uint8_t(tile + kTileShift);
}

// A line ends: the row two lines on, and the row at the other end of the layer, are wiped.
void end_line(Task t) {
    core::Vram::clear_low_bytes(uint16_t((t.u16(kCursor) + kRowStep) & kRowMask), kClearBytes);
    core::Vram::clear_low_bytes(uint16_t((t.u16(kCursor) + kClearAhead) & kRowMask), kClearBytes);
    t.u16(kLine) += kRowStep;
    t.u16(kCursor) = t.u16(kLine);
    t.u16(kText0) += 1;
}

// The end of the text starts the zoom.
void start_zoom(Task t) {
    scene_plane::zoom_about(kPlaneZoom, kCentre, kPlaneCentreY);
    scene_plane::set_settings(ending::kPlaneSettings);
    t.u16(kZoom) = kPlaneZoom;
    scene_graphics::Loader::clear_scroll();
    wram::u16(kLayerScrollY) = kPlaneScrollY;
    t.u16(kTimer) = kZoomFrames;
    t.go_on_at(code::kZoom);
}

// One line of the credits is written, a tile at a time, every eighth scroll step (every second frame).
void type(Task t) {
    if (scene::frame_count() & 1) return;
    const uint16_t step = wram::u16(kLayerScrollY);
    wram::u16(kLayerScrollY) = uint16_t(step + 1);
    if (!((step ^ uint16_t(step + 1)) & kTypePeriod)) return;
    core::Vram::set_byte_increment();
    for (;;) {
        const uint8_t c = wram::rom8(uint32_t(t.u8(kTextBank)) << 16 | t.u16(kText0));
        if (c == kNewline) return end_line(t);
        if (c == kTextEnd) return start_zoom(t);
        core::Vram::seek(uint16_t(t.u16(kCursor) & kVramMask));
        core::Vram::write_low_byte(tile_of(c));
        t.u16(kCursor) += 1;
        t.u16(kText0) += 1;
    }
}

// The plane zooms in by a step that shrinks as it gets near: 5, 6 below $1E0, 8 below $240, 11 below $2A0, 23 below
// $300... (the original's chain of subtractions).
uint16_t zoomed_in(uint16_t zoom) {
    uint16_t z = uint16_t(zoom - 5);
    if (z < 0x1E0) return z;
    z = uint16_t(z - 1);
    if (z < 0x240) return z;
    z = uint16_t(z - 2);
    if (z < 0x2A0) return z;
    z = uint16_t(z - 3);
    if (z < 0x300) return z;
    return uint16_t(z - 0x0C);
}

void zoom(Task t) {
    scene_plane::set_zoom(t.u16(kZoom));
    t.u16(kZoom) = zoomed_in(t.u16(kZoom));
    if (scene::fading() || !t.waited(kTimer)) return;
    t.u16(kUnread) = 0x80;
    t.u16(kTimer) = kFadeFrames;
    t.start(scene::kFadeOut);
    t.go_on_at(code::kZoomFade);
}

void zoom_fade(Task t) {
    scene_plane::set_zoom(t.u16(kZoom));
    t.u16(kZoom) -= 4;
    if (!t.waited(kTimer)) return;
    scene_task::TaskList::clear();
    scene_graphics::Loader::write_registers();
    t.go_on_at(ending::code::kPhoto);
}

}  // namespace

extern "C" {
void Scenes_EndingCreditsOpen(void) { scene::run(open); }
void Scenes_EndingCreditsWait(void) { scene::run(wait); }
void Scenes_EndingCreditsType(void) { scene::run(type); }
void Scenes_EndingCreditsZoom(void) { scene::run(zoom); }
void Scenes_EndingCreditsFade(void) { scene::run(zoom_fade); }
}
