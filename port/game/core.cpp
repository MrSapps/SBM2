// The core of the game: see core.hpp.
#include "core.hpp"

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

// The direct page words C0:1514 takes its copy from.
constexpr uint32_t kCopyVram = 0x6A, kCopySource = 0x6D, kCopyBytes = 0x40;
// C0:154B's zero byte (also the source of its DMA).
constexpr uint32_t kZeroByte = 0x40;
// Set by C0:9E7D when the sprite tile buffer was rebuilt; C0:211A clears it.
constexpr uint32_t kSpriteTilesDirty = 0xBB;
// GameModeFlags bit 11: C0:F60E sends no map rows (what the mode is is not known).
constexpr uint16_t kModeHoldsMap = 0x0800;
constexpr uint16_t kModeTeamBattle = 0x2000;          // (scenes.cpp: kTeamBattle)

// The routines write the registers with absolute addressing: through the data bank.
void reg(uint16_t r, uint8_t v) { WriteLong8(uint32_t(g_cpu->db) << 16 | r, v); }

uint16_t channel_reg(DmaChannel ch, uint8_t field) { return uint16_t(kDmaChannels + (uint8_t(ch) << 4) + field); }

void set_vram_address(uint16_t vram) {
    reg(kVramAddress, uint8_t(vram));
    reg(kVramAddress + 1, uint8_t(vram >> 8));
}

// A DMA of `c` through channel `ch` with the transfer mode `mode`.
void dma_to_vram(DmaChannel ch, uint8_t mode, const VramCopy &c) {
    set_vram_address(c.vram);
    reg(channel_reg(ch, 0), mode);
    reg(channel_reg(ch, 1), kVramDataPort);
    reg(channel_reg(ch, 2), uint8_t(c.source));
    reg(channel_reg(ch, 3), uint8_t(c.source >> 8));
    reg(channel_reg(ch, 4), uint8_t(c.source >> 16));
    reg(channel_reg(ch, 5), uint8_t(c.bytes));
    reg(channel_reg(ch, 6), uint8_t(c.bytes >> 8));
    reg(kDmaStart, uint8_t(1u << uint8_t(ch)));   // MDMAEN: the channel's bit
}

// The stage's uploads ask for their copy the way an asm caller does, then make it.
void blanked_upload(const VramCopy &c) {
    Vram::request(c);
    Vram::copy_blanked(c);
}

}  // namespace

VramCopy Vram::requested() {
    return {wram::u16(kCopyVram), wram::ptr24(kCopySource), wram::u16(kCopyBytes)};
}

void Vram::request(const VramCopy &c) {
    wram::u16(kCopyVram) = c.vram;
    wram::u16(kCopySource) = uint16_t(c.source);
    wram::u8(kCopySource + 2) = uint8_t(c.source >> 16);
    wram::u16(kCopyBytes) = c.bytes;
}

void Vram::copy(const VramCopy &c) { dma_to_vram(DmaChannel::Upload, kToVramWords, c); }

void Vram::copy_blanked(const VramCopy &c) {
    reg(kScreenDisplay, kForcedBlank);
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
        reg(kVramData, 0);
        reg(kVramData + 1, 0);
    }
}

void Vram::seek(uint16_t word_address) { set_vram_address(word_address); }

void Vram::set_word_increment() { reg(kVramMode, kStepOnHighByte); }
void Vram::set_byte_increment() { reg(kVramMode, kStepOnLowByte); }
void Vram::write_low_byte(uint8_t low) { reg(kVramData, low); }
void Vram::copy_for_boss(const VramCopy &c) { dma_to_vram(DmaChannel::Scene, kToVramWords, c); }
void Vram::copy_for_scene(const VramCopy &c) {
    set_word_increment();
    dma_to_vram(DmaChannel::Scene, kToVramWords, c);
}

void Vram::write_word(uint8_t low, uint8_t high) {
    reg(kVramData, low);
    reg(kVramData + 1, high);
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

void Vram::upload_object_tiles() { blanked_upload(kObjectTiles); }
void Vram::upload_stage_tiles() { blanked_upload(kStageTiles); }
void Vram::upload_layer3_tiles() { blanked_upload(kLayer3Tiles); }
void Vram::upload_stage_map() { blanked_upload(kStageMap); }

void Vram::upload_status_bar() {
    clear_layer3_map();
    const uint16_t mode = wram::u16(wram::addr::GameModeFlags);
    const uint32_t rows = !(mode & game_mode::Battle) ? kStatusBarNormal
                          : (mode & kModeTeamBattle)  ? kStatusBarTeam
                                                      : kStatusBarBattle;
    blanked_upload({kStatusBarVram, rows, kStatusBarBytes});
}

}  // namespace core

// ---- hook adapters: the original's exit registers (asm callers may read A and the flags) ----

namespace {

// Every routine ends in `rep #$20`. The copies leave the low byte of A at the last value they
// loaded (8-bit), the high byte as it was.
void leave_a8(uint8_t low) {
    SetM8(0);
    g_cpu->a = uint16_t((g_cpu->a & 0xFF00) | low);
    SetNZ8(low);
}

// What a copy leaves in A: the last value it loaded, its channel's bit for $420B.
constexpr uint8_t start_bit(core::DmaChannel ch) { return uint8_t(1u << uint8_t(ch)); }
constexpr uint8_t kStartChannel7 = start_bit(core::DmaChannel::Upload);

}  // namespace

extern "C" void Core_VramCopy(void) {   // C0:1514
    core::Vram::copy(core::Vram::requested());
    leave_a8(kStartChannel7);
    Ret_RTL();
}

extern "C" void Core_VramCopyBlanked(void) {   // C0:150B
    core::Vram::copy_blanked(core::Vram::requested());
    leave_a8(kStartChannel7);
    Ret_RTL();
}

extern "C" void Core_VramClearAll(void) {   // C0:154B
    core::Vram::clear_all();
    leave_a8(start_bit(core::DmaChannel::Sprites));
    Ret_RTL();
}

extern "C" void Core_VramClearLayer3Map(void) {   // C0:F354: Y counted down to 0 (dey: N clear, Z set)
    core::Vram::clear_layer3_map();
    SetM8(0);
    g_cpu->a &= 0xFF00;
    g_cpu->y = 0;
    SetNZ16(0);
    Ret_RTL();
}

extern "C" void Core_VramSpriteTiles(void) {   // C0:211A: A low = $BB (0), or the channel's bit once sent
    leave_a8(core::Vram::upload_sprite_tiles() ? start_bit(core::DmaChannel::Sprites) : 0);
    Ret_RTL();
}

extern "C" void Core_VramMapRows(void) {   // C0:F60E
    const uint16_t mode = wram::u16(wram::addr::GameModeFlags);
    if (core::Vram::upload_map_rows()) {
        g_cpu->a = mode;
        leave_a8(start_bit(core::DmaChannel::Map));
    } else {
        // lda GameModeFlags / bit #$0800: N from the mode, Z clear (the bit is set)
        g_cpu->a = mode;
        SetNZ16(mode);
    }
    Ret_RTL();
}

extern "C" void Core_VramObjectTiles(void) {   // C0:207C
    core::Vram::upload_object_tiles();
    leave_a8(kStartChannel7);
    Ret_RTL();
}

extern "C" void Core_VramStageTiles(void) {   // C0:F2F5
    core::Vram::upload_stage_tiles();
    leave_a8(kStartChannel7);
    Ret_RTL();
}

extern "C" void Core_VramLayer3Tiles(void) {   // C0:F314
    core::Vram::upload_layer3_tiles();
    leave_a8(kStartChannel7);
    Ret_RTL();
}

extern "C" void Core_VramStageMap(void) {   // C0:F64D
    core::Vram::upload_stage_map();
    leave_a8(kStartChannel7);
    Ret_RTL();
}

extern "C" void Core_VramStatusBar(void) {   // C0:F8B3: A high byte from its `lda GameModeFlags`, Y = 0 (C0:F354)
    core::Vram::upload_status_bar();
    g_cpu->a = wram::u16(wram::addr::GameModeFlags);
    g_cpu->y = 0;
    leave_a8(kStartChannel7);
    Ret_RTL();
}
