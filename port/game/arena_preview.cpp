// The picture of the arena on the arena select. When the select's count changes, its task goes on here: the picture
// blurs out, the new arena's map is unpacked and sent to the tile memory in four blocks, a frame each, its palette
// is set, the picture scrolls to the arena and sharpens again; then the task goes on with what it has kept.
#include "flow.hpp"
#include "palette.hpp"

#include "picture.hpp"
#include "arena_preview.hpp"

#include "scene.hpp"
#include "scene_graphics.hpp"
#include "scene_screen.hpp"
#include "wram.hpp"
#include "data.hpp"

namespace arena_preview {
namespace {

using scene::Task;

// The steps that others go on to.
void blur(Task t), send_block(Task t), scroll_to_arena(Task t), sharpen(Task t), set_palettes(Task t);

constexpr data::Ref kMaps = data::Name::ArenaPreviewMaps, kPalettes = data::Name::ArenaPreviewPalettes, kScrollTargets = data::Name::ArenaPreviewScrollTargets;
constexpr uint16_t kAwayX = 0x0300, kChangeBase = 0x03E8;
constexpr uint8_t kFirstMosaic = 0x02, kLargestMosaic = 0xF2, kMosaicStep = 0x10;
constexpr uint16_t kMapBlockWords = 0x0400, kMapBlocks = 4;
constexpr uint16_t kArenaMask = 0xF, kFirstRow = 6, kSecondRow = 7;
constexpr uint16_t kPaletteEntryBytes = 6, kScrollEntryBytes = 4;

struct Change {
    uint8_t mosaic;
    uint16_t block, blocks_left;       // the next one of the map
};
Change &own(Task t) { return t.own<Change>(); }

uint16_t arena() { return g_state->menu.arena & kArenaMask; }

// The scroll words move one pixel together (every second step of the blur: it scrolls with the picture).
void nudge_scroll(int by) {
    g_state->scene.scroll2_x = uint16_t(g_state->scene.scroll2_x + by);
    g_state->scene.scroll2_y = uint16_t(g_state->scene.scroll2_y + by);
}

// The new arena's map is unpacked and the four blocks of it are to be sent.
void unpack_map(Task t) {
    scene_screen::apply_fade();
    scene_graphics::Loader::unpack_runs(wram::rom24(kMaps + 3u * arena()));
    g_state->scene.scroll2_y = kAwayX;
    own(t).blocks_left = kMapBlocks;
    own(t).block = 0;
    t.go_on(send_block);
}

// The map is drawn in blocks of 1 to 16 pixels: the high digit of the task's number.
void blur_map(uint8_t mosaic) { core::picture().layer2_blocks = (mosaic >> 4) + 1; }

void blur(Task t) {
    const unsigned mosaic = own(t).mosaic + kMosaicStep;
    if (mosaic > 0xFF) return unpack_map(t);
    own(t).mosaic = uint8_t(mosaic);
    blur_map(uint8_t(mosaic));
    if (!(mosaic & kMosaicStep)) nudge_scroll(+1);
}

// ---- the map goes up a block a frame ----

// A block goes to video memory at the end of the frame.
void send_block(Task t) {
    flow::then(flow::Step::PreviewBlockSent, t.number());
    scene_graphics::Loader::upload_block(own(t).block, uint16_t(own(t).block * kMapBlockWords));
}

// ---- the arena's colours and place ----

void set_palettes(Task t) {
    const uint32_t rows = kPalettes + kPaletteEntryBytes * arena();
    core::Palette::set_row(kFirstRow, wram::rom24(rows));
    core::Palette::set_row(kSecondRow, wram::rom24(rows + 3));
    t.go_on(scroll_to_arena);
}

void scroll_to_arena(Task t) {
    aim_scroll(g_state->menu.arena, kChangeBase);
    own(t).mosaic = kLargestMosaic;
    t.go_on(sharpen);
}

void sharpen(Task t) {
    const uint8_t mosaic = own(t).mosaic;
    blur_map(mosaic);
    if (mosaic < kMosaicStep) {                        // sharp again: back to what the task has kept
        blur_map(0);
        return t.resume();
    }
    const uint8_t now = uint8_t(mosaic - kMosaicStep);
    own(t).mosaic = now;
    if (!(now & kMosaicStep)) nudge_scroll(-1);
}

}  // namespace

void change(Task t) {
    g_state->scene.scroll1_x = kAwayX;
    g_state->scene.scroll1_y = 0;
    own(t).mosaic = kFirstMosaic;
    t.go_on(blur);
}

// The scroll goes back and forth while the blocks go up.
void block_sent(uint16_t task) {
    const Task t(task);
    ++own(t).block;
    const uint16_t step = uint16_t((own(t).blocks_left & 2) - 1);
    g_state->scene.scroll2_x = uint16_t(g_state->scene.scroll2_x + step);
    if (t.waited(own(t).blocks_left)) t.go_on(set_palettes);
}

void aim_scroll(uint16_t arena, uint16_t base) {
    const uint16_t entry = uint16_t(arena * kScrollEntryBytes);
    g_state->scene.scroll2_x = uint16_t(wram::rom16(kScrollTargets + entry) + base);
    g_state->scene.scroll2_y = uint16_t(wram::rom16(kScrollTargets + uint16_t(entry + 2)) + base);
}

}  // namespace arena_preview
