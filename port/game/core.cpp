// The core of the game: see core.hpp.
#include "core.hpp"

#include "hardware.hpp"
#include "tiles.hpp"
#include "wram.hpp"

namespace core {
namespace {

// The PPU and DMA registers the uploads write.
constexpr uint16_t kScreenDisplay = 0x2100;            // INIDISP
constexpr uint8_t kForcedBlank = 0x80;
constexpr uint16_t kVramMode = 0x2115;                 // VMAIN
constexpr uint8_t kStepOnHighByte = 0x80;
constexpr uint8_t kStepOnLowByte = 0x00;
constexpr uint16_t kVramAddress = 0x2116;              // VMADDL / VMADDH
constexpr uint16_t kVramData = 0x2118;                 // VMDATAL / VMDATAH
constexpr uint16_t kDmaStart = 0x420B;                 // MDMAEN
constexpr uint16_t kDmaChannels = 0x4300;              // channel n: $43n0-$43n6
constexpr uint8_t kToVramWords = 0x01;                 // DMAP: two registers (low, high), A-bus stepping
constexpr uint8_t kFixedToVramLowBytes = 0x08;         // the same, one register ($2118)
constexpr uint8_t kFixedToVramWords = 0x09;            // the same from a fixed A-bus address
constexpr uint8_t kVramDataPort = 0x18;                // BBAD: $2118

// Where the copies come from and go (VRAM word addresses, sources in WRAM / ROM).
constexpr VramCopy kObjectTiles = {0x6000, 0x7F6000, 0x4000};
constexpr VramCopy kStageTiles = {0x0000, 0x7F6000, 0x8000};
constexpr VramCopy kLayer3Tiles = {0x5000, 0xC90000, 0x1000};
constexpr VramCopy kStageMap = {0x4000, 0x7FA000, 0x1F40};
constexpr VramCopy kMapRows = {0x4060, 0x7FA0C0, 0x0340};          // C0:F60E
constexpr VramCopy kSpriteTileBuffer = {0x6000, 0x7E7800, 0x0400};  // C0:211A
constexpr VramCopy kPlayerTilesUpper = {0x6000, 0x7E7800, 0x0080};   // C1:581C
constexpr VramCopy kPlayerTilesLower = {0x6100, 0x7E7A00, 0x0080};
constexpr uint16_t kStatusBarVram = 0x5C00, kStatusBarBytes = 0x00C0;
constexpr uint32_t kStatusBarNormal = 0xC33C99, kStatusBarBattle = 0xC33D59, kStatusBarTeam = 0xC33E19;
constexpr uint16_t kLayer3Map = 0x5800, kLayer3MapWords = 0x0800;
// C0:154B: a fixed-source DMA of the byte at $00:0040, $FF00 bytes from word address 0.
constexpr VramCopy kClearAll = {0x0000, 0x000040, 0xFF00};

// C0:154B's zero byte (also the source of its DMA).
constexpr uint32_t kZeroByte = 0x40;
// Set by C0:9E7D when the sprite tile buffer was rebuilt; C0:211A clears it.
constexpr uint32_t kSpriteTilesDirty = 0xBB;
// GameModeFlags bit 11: C0:F60E sends no map rows (what the mode is is not known).
constexpr uint16_t kModeHoldsMap = 0x0800;
constexpr uint16_t kModeTeamBattle = 0x2000;          // (game_mode::TeamBattle)


void set_vram_address(uint16_t vram) { hw::write16(kVramAddress, vram); }

// A DMA of `c` through channel `ch` with the transfer mode `mode`.
void dma_to_vram(DmaChannel ch, uint8_t mode, const VramCopy &c) {
    set_vram_address(c.vram);
    hw::run({uint8_t(ch), mode, kVramDataPort, c.source, c.bytes});
}


}  // namespace

void Vram::copy(const VramCopy &c) { dma_to_vram(DmaChannel::Upload, kToVramWords, c); }

void Vram::copy_blanked(const VramCopy &c) {
    hw::write(kScreenDisplay, kForcedBlank);
    copy(c);
}

void Vram::clear_all() {
    wram::u8(kZeroByte) = 0;
    dma_to_vram(DmaChannel::Sprites, kFixedToVramWords, kClearAll);
}

void Vram::clear_low_bytes(uint16_t word_address, uint16_t bytes) {
    wram::u8(kZeroByte) = 0;
    dma_to_vram(DmaChannel::Scene, kFixedToVramLowBytes, {word_address, kZeroByte, bytes});
}

void Vram::clear_layer3_map() {
    set_vram_address(kLayer3Map);
    for (uint16_t i = 0; i < kLayer3MapWords; i++) {
        hw::write(kVramData, 0);
        hw::write(kVramData + 1, 0);
    }
}

void Vram::seek(uint16_t word_address) { set_vram_address(word_address); }

void Vram::set_word_increment() { hw::write(kVramMode, kStepOnHighByte); }
void Vram::set_byte_increment() { hw::write(kVramMode, kStepOnLowByte); }
void Vram::write_low_byte(uint8_t low) { hw::write(kVramData, low); }
void Vram::copy_for_boss(const VramCopy &c) { dma_to_vram(DmaChannel::Scene, kToVramWords, c); }
void Vram::copy_for_scene(const VramCopy &c) {
    set_word_increment();
    dma_to_vram(DmaChannel::Scene, kToVramWords, c);
}

void Vram::write_word(uint8_t low, uint8_t high) {
    hw::write(kVramData, low);
    hw::write(kVramData + 1, high);
}

bool Vram::sprite_tiles_pending() { return wram::u8(kSpriteTilesDirty) != 0; }

bool Vram::upload_sprite_tiles() {
    if (!wram::u8(kSpriteTilesDirty)) return false;
    dma_to_vram(DmaChannel::Sprites, kToVramWords, kSpriteTileBuffer);
    wram::u8(kSpriteTilesDirty) = 0;
    return true;
}

bool Vram::upload_map_rows() {
    if (wram::u16(wram::addr::GameModeFlags) & kModeHoldsMap) return false;
    dma_to_vram(DmaChannel::Map, kToVramWords, kMapRows);
    return true;
}

void Vram::upload_player_tiles() {
    if (!wram::u8(kSpriteTilesDirty)) return;
    dma_to_vram(DmaChannel::Sprites, kToVramWords, kPlayerTilesUpper);
    dma_to_vram(DmaChannel::SpritesLower, kToVramWords, kPlayerTilesLower);
    wram::u8(kSpriteTilesDirty) = 0;
}

void Vram::upload_visible_map_rows() {
    constexpr uint16_t kRowPixels = 0x01F0, kBytes = 0x03C0;   // (the origin's row, in steps of 16 pixels)
    if (wram::u16(wram::addr::GameModeFlags) & kModeHoldsMap) return;
    const uint16_t row = wram::u16(wram::addr::StageOriginY) & kRowPixels;
    dma_to_vram(DmaChannel::Map, kToVramWords,
                {uint16_t(kStageMap.vram + row * 2), kStageMap.source + row * 4u, kBytes});
}

void Vram::upload_object_tiles() { Vram::copy_blanked(kObjectTiles); }
void Vram::upload_stage_tiles() { Vram::copy_blanked(kStageTiles); }
void Vram::upload_layer3_tiles() { Vram::copy_blanked(kLayer3Tiles); }
void Vram::upload_stage_map() { Vram::copy_blanked(kStageMap); }

void Vram::upload_status_bar() {
    clear_layer3_map();
    const uint16_t mode = wram::u16(wram::addr::GameModeFlags);
    const uint32_t rows = !(mode & game_mode::Battle) ? kStatusBarNormal
                          : (mode & kModeTeamBattle)  ? kStatusBarTeam
                                                      : kStatusBarBattle;
    Vram::copy_blanked({kStatusBarVram, rows, kStatusBarBytes});
}

}  // namespace core

// ---- hook adapters: the original's exit registers (asm callers may read A and the flags) ----

// The copy the original's callers ask C0:1514 for, in the direct page.
static core::VramCopy requested() { return {wram::u16(0x6A), wram::ptr24(0x6D), wram::u16(0x40)}; }

extern "C" {
void Core_VramCopy(void) { core::Vram::copy(requested()); Ret_RTL(); }                  // C0:1514
void Core_VramCopyBlanked(void) { core::Vram::copy_blanked(requested()); Ret_RTL(); }   // C0:150B
void Core_VramClearAll(void) { core::Vram::clear_all(); Ret_RTL(); }                                // C0:154B
void Core_VramClearLayer3Map(void) { core::Vram::clear_layer3_map(); Ret_RTL(); }                   // C0:F354
void Core_VramSpriteTiles(void) { core::Vram::upload_sprite_tiles(); Ret_RTL(); }                   // C0:211A
void Core_VramMapRows(void) { core::Vram::upload_map_rows(); Ret_RTL(); }                           // C0:F60E
void Core_VramObjectTiles(void) { core::Vram::upload_object_tiles(); Ret_RTL(); }                   // C0:207C
void Core_VramStageTiles(void) { core::Vram::upload_stage_tiles(); Ret_RTL(); }                     // C0:F2F5
void Core_VramLayer3Tiles(void) { core::Vram::upload_layer3_tiles(); Ret_RTL(); }                   // C0:F314
void Core_VramStageMap(void) { core::Vram::upload_stage_map(); Ret_RTL(); }                         // C0:F64D
void Core_VramStatusBar(void) { core::Vram::upload_status_bar(); Ret_RTL(); }                       // C0:F8B3
}
