// The animated background tiles: see tile_animation.hpp.
#include "tile_animation.hpp"

#include <initializer_list>

#include "wram.hpp"

extern "C" {
#include "hook.h"
}

namespace stage {
namespace {

namespace addr = wram::addr;

// The list: 32-byte records ended by a record starting with $FF.
constexpr uint32_t kList = 0x7E2BF0;
constexpr uint16_t kRecordBytes = 0x20, kListWords = 0x200;
enum Field : uint32_t {
    Flags = 0,    // bit 7: due to be sent, bit 1: held, bit 0: when its loop ends, the fuses burn out
    Slot = 1,     // the picture's place in VRAM, in 16-word steps
    Period = 2,   // frames between two pictures
    Wait = 3,     // frames left
    Cursor = 4,   // the record's byte that holds the picture now
    FirstPicture = 0x10,
};
constexpr uint8_t kEnd = 0xFF, kDue = 0x80, kHeld = 0x02, kFuses = 0x01, kLoopFrom = 0xF0, kPictureMask = 0x7F;

// (ROM) The lists: a record's flags, slot and period, then its pictures up to kNextRecord or kEnd.
constexpr uint32_t kWorldLists = 0xC5DD34, kArenaLists = 0xC5DCA4, kBossList = 0xC5DE08;
constexpr uint32_t kListPointerBytes = 4;
constexpr uint16_t kBossLevel = 7;
constexpr uint8_t kNextRecord = 0xFE;

// What the NMI sends ($7E5EEE: set while a picture is ready; two parts of five bytes: VRAM word, 24-bit source).
constexpr uint32_t kReady = 0x7E5EEE, kParts = 0x7E5EEF;
constexpr uint16_t kPartBytes = 5, kPartSize = 0x40, kSecondPartOffset = 0x100, kSecondPartSource = 0x200;
constexpr uint32_t kPictures = 0x7E4828;           // the stage's tile pictures, kept by stage_setup.cpp (32 bytes each)
constexpr uint16_t kPictureBytesShift = 5, kSlotShift = 4;
constexpr uint8_t kWorkBank = 0x7E;

// The fuse cells of the second world ($7E30F0: {cell, picture} pairs ended by a negative cell).
constexpr uint32_t kFuseCells = addr::FuseCells;
constexpr uint16_t kFuseEntry = 4, kBurntOut = 0x0E, kBattleMode = 0x8000;

// The PPU and DMA registers (written through the data bank, as the routine does).
constexpr uint16_t kDmaMode = 0x4300, kDmaPort = 0x4301, kDmaSource = 0x4302, kDmaSourceBank = 0x4304,
                   kDmaSize = 0x4305, kDmaStart = 0x420B, kVramAddress = 0x2116;
constexpr uint8_t kToVramWords = 0x01, kVramDataPort = 0x18, kChannel0 = 0x01;

void reg(uint16_t r, uint8_t v) { WriteLong8(uint32_t(g_cpu->db) << 16 | r, v); }

// C1:33CD  The record is held, and no longer due; outside battles the fuses are burnt out.
void burn_out(uint32_t record) {
    wram::u8(record + Flags) = uint8_t((wram::u8(record + Flags) | kHeld) & kPictureMask);
    if (wram::u16(addr::GameModeFlags) & kBattleMode) return;
    for (uint32_t at = kFuseCells; !(wram::u16(at) & 0x8000); at += kFuseEntry) {
        const uint16_t cell = wram::u16(at);
        wram::u16(addr::TileMap + cell) = kBurntOut;
        wram::u16(addr::CellItems + cell) = kBurntOut;
    }
}

void send_part(uint32_t part) {
    reg(kDmaMode, kToVramWords);
    reg(kDmaPort, kVramDataPort);
    reg(kVramAddress, wram::u8(part));
    reg(kVramAddress + 1, wram::u8(part + 1));
    reg(kDmaSource, wram::u8(part + 2));
    reg(kDmaSource + 1, wram::u8(part + 3));
    reg(kDmaSourceBank, wram::u8(part + 4));
    reg(kDmaSize, kPartSize);
    reg(kDmaSize + 1, 0);
    reg(kDmaStart, kChannel0);
}

}  // namespace

void TileAnimation::clear() {
    for (uint16_t n = 0; n < kListWords; n++) wram::u16(kList + 2 * n) = 0xFFFF;
}

void TileAnimation::load_for_stage() {
    const uint16_t stage = wram::u16(addr::CurrentStage);
    const bool boss = (stage & 0x0F) == kBossLevel;
    load(boss ? kBossList : wram::rom24(kWorldLists + ((stage & 0xF0) >> 4) * kListPointerBytes));
}

void TileAnimation::load_for_battle() {
    load(wram::rom24(kArenaLists + (wram::u16(addr::CurrentStage) & 0x0F) * kListPointerBytes));
}

void TileAnimation::load(uint32_t source) {
    clear();
    wram::u8(kReady) = 0;
    uint32_t record = kList;
    while (wram::rom8(source) != kEnd) {
        for (uint32_t field : {Flags, Slot, Period}) wram::u8(record + field) = wram::rom8(source++);
        wram::u8(record + Wait) = 0;
        wram::u8(record + Cursor) = FirstPicture;
        uint32_t picture = record + FirstPicture;
        uint8_t copied;
        do wram::u8(picture++) = copied = wram::rom8(source++);
        while (copied != kEnd && copied != kNextRecord);
        record += kRecordBytes;
        if (copied == kEnd) {
            wram::u16(record) = kEnd;
            return;
        }
    }
}

void TileAnimation::tick() {
    for (uint32_t record = kList; wram::u8(record + Flags) != kEnd; record += kRecordBytes) {
        if (wram::u8(record + Flags) & kHeld) continue;
        uint8_t wait = wram::u8(record + Wait);
        if (wait && --wait) {
            wram::u8(record + Wait) = wait;
            continue;
        }
        wram::u8(record + Wait) = wram::u8(record + Period);
        wram::u8(record + Flags) |= kDue;
        const uint8_t cursor = uint8_t(wram::u8(record + Cursor) + 1);
        wram::u8(record + Cursor) = cursor;
        if (wram::u8(record + cursor) < kLoopFrom) continue;
        if (wram::u8(record + Flags) & kFuses) burn_out(record);
        wram::u8(record + Cursor) = FirstPicture;
    }
}

bool TileAnimation::prepare_next() {
    uint32_t record = kList;
    for (;; record += kRecordBytes) {
        const uint8_t flags = wram::u8(record + Flags);
        if (flags == kEnd) return false;
        if (flags & kDue) break;
    }
    const uint16_t slot = uint16_t(wram::u8(record + Slot) << kSlotShift);
    const uint8_t picture = wram::u8(record + wram::u8(record + Cursor)) & kPictureMask;
    const uint16_t source = uint16_t((picture << kPictureBytesShift) + uint16_t(kPictures));
    wram::u16(kParts) = slot;
    wram::u16(kParts + kPartBytes) = uint16_t(slot + kSecondPartOffset);
    wram::u16(kParts + 2) = source;
    wram::u16(kParts + kPartBytes + 2) = uint16_t(source + kSecondPartSource);
    wram::u8(kParts + 4) = kWorkBank;
    wram::u8(kParts + kPartBytes + 4) = kWorkBank;
    wram::u8(kReady) = 1;
    wram::u8(record + Flags) &= kPictureMask;
    return true;
}

void TileAnimation::update() {
    if (!prepare_next()) tick();
}

void TileAnimation::send() {
    if (!wram::u8(kReady)) return;
    send_part(kParts);
    send_part(kParts + kPartBytes);
    wram::u8(kReady) = 0;
}

}  // namespace stage

extern "C" {
void TileAnimation_Update(void) { stage::TileAnimation::update(); Ret_RTL(); }
void TileAnimation_Tick(void) { stage::TileAnimation::tick(); Ret_RTL(); }
void TileAnimation_PrepareNext(void) {
    SetFlag(FC, stage::TileAnimation::prepare_next());
    Ret_RTL();
}
void TileAnimation_Clear(void) { stage::TileAnimation::clear(); Ret_RTL(); }
void TileAnimation_Send(void) {   // (what the original leaves: A's low byte 0 with Z, M16)
    stage::TileAnimation::send();
    g_cpu->a &= 0xFF00;
    SetNZ8(0);
    SetM8(0);
    Ret_RTL();
}
}
