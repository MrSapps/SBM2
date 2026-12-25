// The graphics a scene loads: see scene_graphics.hpp.
#include "scene_graphics.hpp"

#include "core.hpp"
#include "dead_scratch.h"
#include "frame_wait.hpp"
#include "hardware.hpp"
#include "scene_screen.hpp"
#include "stage.hpp"
#include "wram.hpp"

namespace scene_graphics {
namespace {

using core::Vram;

// The direct page the loaders share with the screens.
constexpr uint32_t kList = 0x70;           // the list pointer (3 bytes), stepped as the loaders read
constexpr uint32_t kSource = 0x6A;         // the data pointer the copies take (3 bytes)
constexpr uint32_t kUnpackSource = 0x6D;   // where the unpacker reads from
constexpr uint32_t kVramWord = 0x40;       // the video word address the bank upload takes

constexpr uint32_t kPaletteBuffer = 0x7E2420;
constexpr uint16_t kPaletteBytes = 0x20;
constexpr uint32_t kUnpacked = 0x7F2000;   // what the unpacker leaves (8 KB)
constexpr uint16_t kBankBytes = 0x2000;
constexpr uint16_t kBankStep = 0x1000;
constexpr uint16_t kLowBanksEnd = 0x4000, kHighBanksStart = 0x6000, kHighBanksEnd = 0x8000;

constexpr uint32_t kScroll = 0x7F4022;     // the four scroll words: 22 / 24 / 26 / 28
constexpr unsigned kScrollWords = 4;

constexpr uint32_t kRegisterTable = 0xCC7E0A;   // (register, value) pairs, ended by $FF
constexpr uint16_t kPictureRegisters = 0x2100;
constexpr uint8_t kTableEnd = 0xFF;

constexpr uint16_t kNibbleSourceBytes = 0x2000;
constexpr unsigned kRows = 32, kRowBytes = 32;
constexpr uint16_t kRowStep = 0x80;

// The list pointer in $70, read the way the loaders do: the word steps (the bank stays).
class ListCursor {
public:
    ListCursor() : bank_(wram::u8(kList + 2)) {}
    uint32_t take_pointer() {
        const uint32_t at = (uint32_t(bank_) << 16) + wram::u16(kList);
        const uint32_t p = PeekLong8(at) | PeekLong8(at + 1) << 8 | PeekLong8(at + 2) << 16;
        wram::u16(kList) = uint16_t(wram::u16(kList) + 3);
        return p;
    }

private:
    uint8_t bank_;
};

}  // namespace

uint16_t Loader::load_palettes() {
    ListCursor list;
    uint32_t at = kPaletteBuffer;
    uint16_t last = 0;
    uint32_t pointer = 0;
    for (unsigned row = 0; row < kPalettes; row++) {
        pointer = list.take_pointer();
        for (uint16_t i = 0; i < kPaletteBytes; i += 2) {
            last = PeekLong8(pointer + i) | PeekLong8(pointer + i + 1) << 8;
            wram::u16(at) = last;
            at += 2;
        }
    }
    wram::u16(kSource) = uint16_t(pointer);
    wram::u8(kSource + 2) = uint8_t(pointer >> 16);
    return last;
}

void Loader::upload_bank(uint32_t source, uint16_t vram) {
    Vram::copy_for_scene({vram, source, kBankBytes});
}

void Loader::load_banks() {
    ListCursor list;
    auto bank = [&](uint16_t vram) {
        wram::u16(kVramWord) = vram;
        const uint32_t pointer = list.take_pointer();
        wram::u16(kUnpackSource) = uint16_t(pointer);
        wram::u8(kUnpackSource + 2) = uint8_t(pointer >> 16);
        bool carry;
        stage::Setup::unpack_runs(&carry);
        upload_bank(kUnpacked, vram);
    };
    for (uint16_t vram = 0; vram != kLowBanksEnd; vram += kBankStep) bank(vram);
    for (uint16_t vram = kHighBanksStart; vram != kHighBanksEnd; vram += kBankStep) bank(vram);
    wram::u16(kVramWord) = kHighBanksEnd;
    wram::u16(kSource) = uint16_t(kUnpacked);   // (the copy's source, left for what runs next)
    wram::u8(kSource + 2) = uint8_t(kUnpacked >> 16);
    dead_scratch_poison(DEAD_SCENE_GRAPHICS);
}

void Loader::clear_scroll() {
    for (unsigned i = 0; i < kScrollWords; i++) wram::u16(kScroll + 2 * i) = 0;
}

uint8_t Loader::write_registers() {
    uint8_t reg = 0;
    for (unsigned at = 0; PeekLong8(kRegisterTable + at) != kTableEnd; at += 2) {
        reg = PeekLong8(kRegisterTable + at);
        hw::write(kPictureRegisters + reg, PeekLong8(kRegisterTable + at + 1));
    }
    return reg;
}

uint8_t Loader::unpack_nibbles(uint32_t source) {
    Vram::set_word_increment();
    Vram::seek(0);
    uint8_t low = 0;
    for (uint16_t i = 0; i != kNibbleSourceBytes; i++) {
        const uint8_t v = PeekLong8(source + i);
        Vram::write_word(0, v >> 4);
        low = v & 0x0F;
        Vram::write_word(0, low);
    }
    return low;
}

void Loader::copy_rows(uint32_t source) {
    Vram::set_byte_increment();
    uint16_t word = 0;
    for (unsigned row = 0; row < kRows; row++) {
        Vram::seek(word);
        for (unsigned i = 0; i < kRowBytes; i++) Vram::write_low_byte(PeekLong8(source + row * kRowBytes + i));
        word = uint16_t(word + kRowStep);
    }
    dead_scratch_poison(DEAD_SCENE_GRAPHICS);
}

// ---- the registers the originals leave ----

void leave_palettes(uint16_t last_colour) {
    SetM8(false);
    g_cpu->a = last_colour;
    g_cpu->y = kPaletteBytes;
    SetNZ16(g_cpu->x);   // (the plx)
    SetFlag(FC, 1);
}

void leave_banks() {
    SetM8(false);
    g_cpu->a = kHighBanksEnd;
    g_cpu->y = kBankBytes;
    SetNZ16(0);
    SetFlag(FC, 1);
    SetFlag(FV, 1);      // (the last step, $7000 + $1000, overflows as a signed sum)
}

void leave_bank_upload() {
    SetM8(true);
    g_cpu->a = uint16_t(g_cpu->a & 0xFF00) | 1;   // (the channel's start bit)
    SetNZ8(1);
}

void leave_scroll() {
    SetM8(false);
    g_cpu->a = 0;
    SetNZ16(0);
}

void leave_registers(uint8_t last_register) {
    SetM8(false);
    g_cpu->a = uint16_t(g_cpu->a & 0xFF00) | kTableEnd;
    g_cpu->y = last_register;
    SetNZ16(g_cpu->x);
    SetFlag(FC, 1);
}

void leave_nibbles(uint8_t last_nibble) {
    SetM8(true);
    g_cpu->a = uint16_t(g_cpu->a & 0xFF00) | last_nibble;
    g_cpu->y = kNibbleSourceBytes;
    SetNZ16(0);
    SetFlag(FC, 1);
}

void leave_rows() {
    SetM8(true);
    g_cpu->a = uint16_t(kRows * kRowStep);
    g_cpu->y = uint16_t(kRows * kRowBytes);
    SetNZ8(0);
    SetFlag(FC, 0);
    SetFlag(FV, 0);
}

}  // namespace scene_graphics

// ---- hook adapters ----

extern "C" void SceneGraphics_LoadPalettes(void) {
    scene_graphics::leave_palettes(scene_graphics::Loader::load_palettes());
    Ret_RTL();
}
extern "C" void SceneGraphics_LoadBanks(void) {
    scene_graphics::Loader::load_banks();
    scene_graphics::leave_banks();
    Ret_RTL();
}
extern "C" void SceneGraphics_UploadBank(void) {
    scene_graphics::Loader::upload_bank(wram::ptr24(0x6A), wram::u16(0x40));
    scene_graphics::leave_bank_upload();
    Ret_RTL();
}
extern "C" void SceneGraphics_ClearScroll(void) {
    scene_graphics::Loader::clear_scroll();
    scene_graphics::leave_scroll();
    Ret_RTL();
}
extern "C" void SceneGraphics_WriteRegisters(void) {
    scene_graphics::leave_registers(scene_graphics::Loader::write_registers());
    Ret_RTL();
}
extern "C" void SceneGraphics_UnpackNibbles(void) {
    scene_graphics::leave_nibbles(scene_graphics::Loader::unpack_nibbles(wram::ptr24(0x6A)));
    Ret_RTL();
}
extern "C" void SceneGraphics_CopyRows(void) {
    scene_graphics::Loader::copy_rows(wram::ptr24(0x6A));
    scene_graphics::leave_rows();
    Ret_RTL();
}

extern "C" void SceneGraphics_UploadBlock(void) {
    using namespace scene_graphics;
    constexpr uint32_t kEntry = 0xCC7D41, kFrameWait = 0xCC7D4C;
    constexpr uint16_t kBlockBytes = 0x0800;
    if (g_entry_pc == kEntry) {
        scene_screen::apply_fade();
        return core::begin_frame_wait(kFrameWait);
    }
    core::end_frame_wait();
    Vram::copy_for_scene({wram::u16(kVramWord), wram::ptr24(kSource), kBlockBytes});
    SetM8(1);
    Ret_RTL();
}
