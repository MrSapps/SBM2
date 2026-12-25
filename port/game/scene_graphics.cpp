// The graphics a scene loads: see scene_graphics.hpp.
#include "scene_graphics.hpp"

#include "core.hpp"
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

// A list of 24-bit pointers, read one after the other (inside the list's bank).
class Pointers {
public:
    explicit Pointers(uint32_t list) : bank_(list & 0xFF0000), at_(uint16_t(list)) {}
    uint32_t next() {
        const uint32_t p = PeekLong24(bank_ + at_);
        at_ = uint16_t(at_ + 3);
        return p;
    }

private:
    uint32_t bank_;
    uint16_t at_;
};

}  // namespace

void Loader::load_palettes(uint32_t list) {
    Pointers pointers(list);
    for (unsigned row = 0; row < kPalettes; row++) {
        const uint32_t colours = pointers.next();
        for (uint16_t i = 0; i < kPaletteBytes; i += 2)
            wram::u16(kPaletteBuffer + row * kPaletteBytes + i) = PeekLong16(colours + i);
    }
}

void Loader::upload_bank(uint32_t source, uint16_t vram) {
    Vram::copy_for_scene({vram, source, kBankBytes});
}

void Loader::unpack_runs(uint32_t source) {
    wram::u16(kUnpackSource) = uint16_t(source);
    wram::u8(kUnpackSource + 2) = uint8_t(source >> 16);
    bool carry;
    stage::Setup::unpack_runs(&carry);
}

bool Loader::upload_block(uint32_t source, uint16_t vram, uint32_t returns) {
    constexpr uint32_t kUploadBlock = 0xCC7D41;
    wram::u16(kVramWord) = vram;
    wram::u16(kSource) = uint16_t(source);
    wram::u8(kSource + 2) = uint8_t(source >> 16);
    return CallLongC(kUploadBlock, returns);
}

void Loader::load_banks(uint32_t list) {
    Pointers pointers(list);
    const auto bank = [&](uint16_t vram) {
        unpack_runs(pointers.next());
        upload_bank(kUnpacked, vram);
    };
    for (uint16_t vram = 0; vram != kLowBanksEnd; vram += kBankStep) bank(vram);
    for (uint16_t vram = kHighBanksStart; vram != kHighBanksEnd; vram += kBankStep) bank(vram);
}

void Loader::clear_scroll() {
    for (unsigned i = 0; i < kScrollWords; i++) wram::u16(kScroll + 2 * i) = 0;
}

void Loader::write_registers() {
    for (uint32_t at = kRegisterTable; PeekLong8(at) != kTableEnd; at += 2)
        hw::write(kPictureRegisters + PeekLong8(at), PeekLong8(at + 1));
}

void Loader::unpack_nibbles(uint32_t source) {
    Vram::set_word_increment();
    Vram::seek(0);
    for (uint16_t i = 0; i != kNibbleSourceBytes; i++) {
        const uint8_t v = PeekLong8(source + i);
        Vram::write_word(0, v >> 4);
        Vram::write_word(0, v & 0x0F);
    }
}

void Loader::copy_rows(uint32_t source) {
    Vram::set_byte_increment();
    uint16_t word = 0;
    for (unsigned row = 0; row < kRows; row++) {
        Vram::seek(word);
        for (unsigned i = 0; i < kRowBytes; i++) Vram::write_low_byte(PeekLong8(source + row * kRowBytes + i));
        word = uint16_t(word + kRowStep);
    }
}

}  // namespace scene_graphics

// ---- hook adapters (for the fuzz; the block's upload waits for a frame, so the game runs that one) ----

using scene_graphics::Loader;
using scene_graphics::kList;
using scene_graphics::kSource;
using scene_graphics::kVramWord;

extern "C" {
void SceneGraphics_LoadPalettes(void) { Loader::load_palettes(wram::ptr24(kList)); Ret_RTL(); }
void SceneGraphics_LoadBanks(void) { Loader::load_banks(wram::ptr24(kList)); Ret_RTL(); }
void SceneGraphics_UploadBank(void) { Loader::upload_bank(wram::ptr24(kSource), wram::u16(kVramWord)); Ret_RTL(); }
void SceneGraphics_ClearScroll(void) { Loader::clear_scroll(); Ret_RTL(); }
void SceneGraphics_WriteRegisters(void) { Loader::write_registers(); Ret_RTL(); }
void SceneGraphics_UnpackNibbles(void) { Loader::unpack_nibbles(wram::ptr24(kSource)); Ret_RTL(); }
void SceneGraphics_CopyRows(void) { Loader::copy_rows(wram::ptr24(kSource)); Ret_RTL(); }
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
