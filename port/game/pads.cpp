// The control pads: see pads.hpp.
#include "pads.hpp"

#include "dead_scratch.h"
#include "player.hpp"
#include "tiles.hpp"
#include "wram.hpp"

namespace core {
namespace {

namespace addr = wram::addr;

// The pads' hardware.
constexpr uint16_t kPort1 = 0x4016, kPort2 = 0x4017;          // the serial lines (write 1, 0 to port 1: latch)
constexpr uint16_t kPort2Select = 0x4201;                     // which pair of a multitap's pads port 2 shows
constexpr uint16_t kStatus = 0x4212;                          // bit 0: the automatic read is running
constexpr uint16_t kPad1 = 0x4218, kPad2 = 0x421A, kPad3 = 0x421E;   // what the automatic read found
constexpr uint8_t kFirstPair = 0x80, kSecondPair = 0x00;

// Direct page: a word of buttons a pad ($C3-$CC) and a byte that says what is plugged in ($CD-$D1).
constexpr uint32_t kButtons = 0xC3, kPlugged = 0xCD;
constexpr uint8_t kPluggedMask = 0x1F, kStandardPad = 0x01;   // (the 4 id bits, then the line: 1 with a pad)
constexpr uint32_t kMultitap = 0xC2;                          // bit 7 / 6: one in port 1 / 2
constexpr uint32_t kLatched = 0xD3, kShifted = 0xD2;          // the data-2 line of port 1 (+2: port 2)

// Buttons.
constexpr uint16_t kLeftRight = 0x0300, kUpDown = 0x0C00, kIdBits = 0x000F;

constexpr int kPlayers = 4;
constexpr uint16_t kFrozen = 0x0001;                          // player flag and status bit

uint8_t in(uint16_t r) { return ReadLong8(r); }
void out(uint16_t r, uint8_t v) { WriteLong8(r, v); }
void wait_for_automatic_read() { while (in(kStatus) & 1) {} }

wram::Ref<uint16_t> buttons(int pad) { return wram::u16(kButtons + pad * 2u); }

// The two serial lines of port 2, each shifted into a word.
void shift_in_port2(uint16_t &line1, uint16_t &line2) {
    const uint8_t v = in(kPort2);
    line1 = uint16_t(line1 << 1 | (v & 1));
    line2 = uint16_t(line2 << 1 | (v >> 1 & 1));
}

// Holding two opposite directions counts as holding neither.
uint16_t without_opposites(uint16_t held) {
    if ((held & kLeftRight) == kLeftRight) held &= uint16_t(~kLeftRight);
    if ((held & kUpDown) == kUpDown) held &= uint16_t(~kUpDown);
    return held;
}

}  // namespace

// C0:1797  Pads 1-3 come from the automatic read, 4 and 5 are shifted in by hand.
void Pads::read() {
    uint16_t plugged[5];
    wram::u8(kMultitap) = 0;
    wait_for_automatic_read();
    const uint16_t pad1 = uint16_t(in(kPad1 + 1) << 8 | in(kPad1));
    plugged[0] = uint16_t((pad1 & kIdBits) << 1 | (in(kPort1) & 1));
    const uint16_t pad2 = uint16_t(in(kPad2 + 1) << 8 | in(kPad2));
    const uint16_t pad3 = uint16_t(in(kPad3 + 1) << 8 | in(kPad3));
    plugged[1] = pad2 & kIdBits;
    plugged[2] = pad3 & kIdBits;
    shift_in_port2(plugged[1], plugged[2]);

    out(kPort2Select, kSecondPair);
    uint16_t pad4 = 0, pad5 = 0;
    for (int bit = 0; bit < 16; bit++) shift_in_port2(pad4, pad5);
    plugged[3] = pad4 & kIdBits;
    plugged[4] = pad5 & kIdBits;
    shift_in_port2(plugged[3], plugged[4]);
    out(kPort2Select, kFirstPair);

    const uint16_t held[5] = {pad1, pad2, pad3, pad4, pad5};
    for (int i = 0; i < 5; i++) {
        buttons(i) = held[i];
        wram::u8(kPlugged + i) = uint8_t(plugged[i]);
    }
}

// C0:1862  A multitap keeps the second line of its port high while the pads are latched, and not after.
void Pads::look_for_multitap() {
    wram::u8(kMultitap) = 0;
    wait_for_automatic_read();
    auto read_lines = [](uint32_t line) {
        uint8_t port1 = 0, port2 = 0;
        for (int bit = 0; bit < 8; bit++) {
            port1 = uint8_t(port1 << 1 | (in(kPort1) >> 1 & 1));
            port2 = uint8_t(port2 << 1 | (in(kPort2) >> 1 & 1));
        }
        wram::u8(line) = port1;
        wram::u8(line + 2) = port2;
    };
    out(kPort1, 0);
    out(kPort1, 1);
    read_lines(kLatched);
    out(kPort1, 0);
    read_lines(kShifted);
    for (int port = 0; port < 2; port++)
        if (wram::u8(kLatched + port * 2u) == 0xFF && wram::u8(kShifted + port * 2u) != 0xFF)
            wram::u8(kMultitap) |= uint8_t(0x80 >> port);
}

// CC:96BB  A boss's scene holds buttons for player 1, once.
void Pads::apply_script() {
    if (!wram::u16(addr::BossObj) || !wram::u16(addr::BossForcedPad)) return;
    buttons(0) = wram::u16(addr::BossForcedPad) & uint16_t(~kIdBits);
    wram::u16(addr::BossForcedPad) = 0;
}

// C0:1625 / 167C / 16D3 / 172A
void Pads::give_to_player(int n) {
    using namespace player;
    const Player p(uint16_t(addr::Player1 + n * 0x100));
    if (p.u16(off::State) & state::Dying) return;
    if ((p.u16(off::Flags) & kFrozen) || (p.u16(off::Status) & kFrozen)) return;
    if ((wram::u8(kPlugged + n) & kPluggedMask) != kStandardPad) return;
    buttons(n) = without_opposites(buttons(n));
    p.u16(off::Pad) = buttons(n);
}

void Pads::update() {
    read();
    look_for_multitap();
    apply_script();
    const int players = wram::u16(addr::GameModeFlags) & game_mode::Battle ? kPlayers : 1;
    for (int n = 0; n < players; n++) give_to_player(n);
}

}  // namespace core

// Hook adapter: C0:1602. Its callers load their registers next.
extern "C" void Core_PadsUpdate(void) {
    core::Pads::update();
    dead_scratch_poison(DEAD_PADS);
    SetM8(0);
    SetX8(0);
    Ret_RTL();
}
