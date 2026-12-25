// The picture of the arena on the arena select (CC:6295-6489). When the select's count changes the task keeps its
// own code (+$38) and runs these: the picture blurs out (mosaic), the new arena's map is unpacked and sent to video
// memory in four blocks, a frame each, its palette is set, the picture scrolls to the arena and sharpens again; then
// the kept code runs on.
#include "arena_preview.hpp"

#include "battle_settings.hpp"
#include "scene.hpp"
#include "scene_graphics.hpp"
#include "scene_screen.hpp"

extern "C" {
#include "hook.h"
}

namespace arena_preview {
namespace {

using scene::Task;

namespace code {
constexpr uint16_t kBlur = 0x62BF, kUploaded = 0x637C, kUpload = 0x6360, kPalette = 0x63C9, kScroll = 0x6401,
                   kSharpen = 0x6449;
}  // namespace code

constexpr uint32_t kMaps = 0xCC64F3, kPalettes = 0xCC6493, kScrollTargets = 0xCC6523;
constexpr uint32_t kMosaicReg = 0x002106;
constexpr uint32_t kPictureScrollX = 0x7F4022, kPictureScrollY = 0x7F4024;      // the layer's
constexpr uint32_t kScrollX = 0x7F4026, kScrollY = 0x7F4028;                    // the one the arena is brought to
constexpr uint16_t kAwayX = 0x0300, kChangeBase = 0x03E8;
constexpr uint8_t kFirstMosaic = 0x02, kLargestMosaic = 0xF2, kMosaicStep = 0x10;
constexpr uint32_t kMapBuffer = 0x7F2000;                // where the unpacked map is
constexpr uint16_t kMapBlockBytes = 0x0800, kMapBlockWords = 0x0400, kMapBlocks = 4;
constexpr uint16_t kArenaMask = 0xF, kPalettesFrom = 0xC0, kPalettesAt = 0xE0;
constexpr uint16_t kPaletteEntryBytes = 6, kScrollEntryBytes = 4;

// The fields the change keeps in the task: the blur's step, the map block to send next (a pointer, and the word
// address it goes to), the blocks left.
constexpr uint16_t kMosaic = 0x20, kSource = 0x22, kVram = 0x26, kFlag = 0x28, kBlocksLeft = 0x2A;

uint16_t arena() { return wram::u16(battle_settings::menu::kArena) & kArenaMask; }

// The scroll words move one pixel together (every second step of the blur: it scrolls with the picture).
void nudge_scroll(int by) {
    wram::u16(kScrollX) = uint16_t(wram::u16(kScrollX) + by);
    wram::u16(kScrollY) = uint16_t(wram::u16(kScrollY) + by);
}

void change(Task t) {
    wram::u16(kPictureScrollX) = kAwayX;
    wram::u16(kPictureScrollY) = 0;
    t.u8(kMosaic) = kFirstMosaic;
    t.go_on_at(code::kBlur);
}

// The new arena's map is unpacked and the four blocks of it are to be sent.
void unpack_map(Task t) {
    scene_screen::apply_fade();
    scene_graphics::Loader::unpack_runs(wram::rom24(kMaps + 3u * arena()));
    wram::u16(kScrollY) = kAwayX;
    t.u16(kBlocksLeft) = kMapBlocks;
    t.set_pointer(kSource, kMapBuffer);
    t.u16(kVram) = 0;
    t.u8(kFlag) = 0;
    t.go_on_at(code::kUpload);
}

void blur(Task t) {
    const unsigned mosaic = t.u8(kMosaic) + kMosaicStep;
    if (mosaic > 0xFF) return unpack_map(t);
    t.u8(kMosaic) = uint8_t(mosaic);
    WriteLong8(kMosaicReg, uint8_t(mosaic));
    if (!(mosaic & kMosaicStep)) nudge_scroll(+1);
}

// ---- the map goes up a block a frame ----

// A block goes to video memory in the next frame's blanking (CC:7D41); the task is entered again where that ends.
bool send_block(Task t) {
    return scene_graphics::Loader::upload_block(t.ptr24(kSource), t.u16(kVram), 0xCC0000u | code::kUploaded);
}

// The scroll goes back and forth while the blocks go up.
void block_sent(Task t) {
    t.u16(kSource) = uint16_t(t.u16(kSource) + kMapBlockBytes);
    t.u16(kVram) = uint16_t(t.u16(kVram) + kMapBlockWords);
    const uint16_t step = uint16_t((t.u16(kBlocksLeft) & 2) - 1);
    wram::u16(kScrollX) = uint16_t(wram::u16(kScrollX) + step);
    if (t.waited(kBlocksLeft)) t.go_on_at(code::kPalette);
}

// ---- the arena's colours and place ----

void set_palettes(Task t) {
    const uint16_t at = uint16_t(uint16_t(kPalettes) + kPaletteEntryBytes * arena());
    scene::copy_colours(wram::rom24(0xCC0000u | at), kPalettesFrom);
    scene::copy_colours(wram::rom24(0xCC0000u | uint16_t(at + 3)), kPalettesAt);
    t.go_on_at(code::kScroll);
}

void scroll_to_arena(Task t) {
    aim_scroll(wram::u16(battle_settings::menu::kArena), kChangeBase);
    t.u8(kMosaic) = kLargestMosaic;
    t.go_on_at(code::kSharpen);
}

void sharpen(Task t) {
    const uint8_t mosaic = t.u8(kMosaic);
    WriteLong8(kMosaicReg, mosaic);
    if (mosaic < kMosaicStep) {                        // sharp again: back to the code the task kept
        WriteLong8(kMosaicReg, 0);
        return t.resume();
    }
    const uint8_t now = uint8_t(mosaic - kMosaicStep);
    t.u8(kMosaic) = now;
    if (!(now & kMosaicStep)) nudge_scroll(-1);
}

}  // namespace

void aim_scroll(uint16_t arena, uint16_t base) {
    const uint16_t entry = uint16_t(arena * kScrollEntryBytes);
    wram::u16(kScrollX) = uint16_t(wram::rom16(kScrollTargets + entry) + base);
    wram::u16(kScrollY) = uint16_t(wram::rom16(kScrollTargets + uint16_t(entry + 2)) + base);
}

}  // namespace arena_preview

extern "C" {
using namespace arena_preview;
void Scenes_PreviewChange(void) { scene::run(change); }
void Scenes_PreviewBlur(void) { scene::run(blur); }
void Scenes_PreviewPalette(void) { scene::run(set_palettes); }
void Scenes_PreviewScroll(void) { scene::run(scroll_to_arena); }
void Scenes_PreviewSharpen(void) { scene::run(sharpen); }
// CC:6360 sends a block of the map and waits for the frame; CC:637C is where it comes back.
void Scenes_PreviewUpload(void) {
    const bool comes_back = g_entry_pc == (0xCC0000u | code::kUploaded);
    if (!comes_back && !send_block(scene::Task(g_cpu->x))) return;
    scene::run(block_sent);
}
}
