// The ending's credits. The text is typed a line at a time on a layer, then the plane it is on zooms in, and the
// screen fades out.
#include "tile_memory.hpp"
#include "ending.hpp"
#include "screens.hpp"
#include "scene.hpp"
#include "scene_graphics.hpp"
#include "screen.hpp"
#include "scene_plane.hpp"
#include "scene_screen.hpp"
#include "scene_tasks.hpp"
#include "menu.hpp"
#include "sound.hpp"
#include "state.hpp"
#include "data.hpp"

namespace {

using scene::Task;

// The steps that others go on to.
void wait(Task t), type(Task t), zoom(Task t), zoom_fade(Task t);

constexpr sound::Music kSongs = sound::Music::Title;
constexpr int kTune = 2;
constexpr data::Ref kBanks = data::Name::EndingCreditsBanks, kPalettes = data::Name::EndingCreditsPalettes, kBlocks = data::Name::EndingCreditsBlocks, kMap = data::Name::BannerMap, kText = data::Name::EndingCreditsText;

constexpr uint16_t kFirstZoom = 0x0100, kCentre = 0x80, kScrollX = 0x0200;
constexpr uint16_t kPlaneZoom = 0x2000, kPlaneCentreY = 0x74, kPlaneScrollY = 4;
constexpr uint16_t kWaitFrames = 0x40, kZoomFrames = 0x1A0, kFadeFrames = 0x20;

struct Credits {
    uint32_t text;                     // where the text goes on
    uint16_t line, cursor;             // the places its line starts at and the next tile goes to
    uint16_t zoom;
};
Credits &own(Task t) { return t.own<Credits>(); }

// The text: bytes are the characters (the font's tiles), 0x0A ends a line, 0xFF the text. The text layer's rows are
// 32 words apart; a line is cleared after it has gone by.
constexpr uint8_t kNewline = 0x0A, kTextEnd = 0xFF, kSpace = 0x20;
constexpr uint8_t kBlankTile = 0x8F, kFirstLetter = 0x40, kDigitShift = 0x50, kTileShift = 0x40;
constexpr uint16_t kTextPlace = 0x1047, kRowStep = 0x80, kRowMask = 0x3FC0, kClearAhead = 0x2F80, kClearBytes = 0x40,
                   kTileMemoryMask = 0x3FFF;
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
    scene_plane::set_sprites(false);
    scene_plane::set_settings(0);
    scene_plane::zoom_about(kFirstZoom, kCentre, kCentre);
    scene_graphics::Loader::clear_scroll();
    g_state->scene.scroll1_x = kScrollX;
    own(t).text = kText;
    own(t).line = kTextPlace;
    own(t).cursor = kTextPlace;
    t.start(ending::start_cast);
    t->wait = kWaitFrames;
    t.go_on(wait);
}

void wait(Task t) {
    if (!t.waited()) return;
    t.start(scene::fade_in);
    t.go_on(type);
}

uint8_t tile_of(uint8_t c) {
    uint8_t tile = c == kSpace ? kBlankTile : c;
    if (tile < kFirstLetter) tile = uint8_t(tile + kDigitShift);
    return uint8_t(tile + kTileShift);
}

// A line ends: the row two lines on, and the row at the other end of the layer, are wiped.
void end_line(Task t) {
    core::TileMemory::clear_low_bytes(uint16_t((own(t).cursor + kRowStep) & kRowMask), kClearBytes);
    core::TileMemory::clear_low_bytes(uint16_t((own(t).cursor + kClearAhead) & kRowMask), kClearBytes);
    own(t).line += kRowStep;
    own(t).cursor = own(t).line;
    own(t).text += 1;
}

// The end of the text starts the zoom.
void start_zoom(Task t) {
    scene_plane::zoom_about(kPlaneZoom, kCentre, kPlaneCentreY);
    scene_plane::set_settings(ending::kPlaneSettings);
    own(t).zoom = kPlaneZoom;
    scene_graphics::Loader::clear_scroll();
    g_state->scene.scroll1_y = kPlaneScrollY;
    t->wait = kZoomFrames;
    t.go_on(zoom);
}

// One line of the credits is written, a tile at a time, every eighth scroll step (every second frame).
void type(Task t) {
    if (scene::frame_count() & 1) return;
    const uint16_t step = g_state->scene.scroll1_y;
    g_state->scene.scroll1_y = uint16_t(step + 1);
    if (!((step ^ uint16_t(step + 1)) & kTypePeriod)) return;
    for (;;) {
        const uint8_t c = data::byte(own(t).text);
        if (c == kNewline) return end_line(t);
        if (c == kTextEnd) return start_zoom(t);
        core::TileMemory::seek(uint16_t(own(t).cursor & kTileMemoryMask));
        core::TileMemory::put_low(tile_of(c));
        own(t).cursor += 1;
        own(t).text += 1;
    }
}

// The plane zooms in by a step that shrinks as it gets near: 5, 6 below 0x1E0, 8 below 0x240, 11 below 0x2A0, 23 below
// 0x300... (the original's chain of subtractions).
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
    scene_plane::set_zoom(own(t).zoom);
    own(t).zoom = zoomed_in(own(t).zoom);
    if (scene::fading() || !t.waited()) return;
    t->wait = kFadeFrames;
    t.start(scene::fade_out);
    t.go_on(zoom_fade);
}

void zoom_fade(Task t) {
    scene_plane::set_zoom(own(t).zoom);
    own(t).zoom -= 4;
    if (!t.waited()) return;
    scene_task::TaskList::clear();
    core::Screen::set_up_scene();
    t.go_on(screens::ending_photo);
}

}  // namespace

void screens::ending_credits(Task t) { open(t); }
