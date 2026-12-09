#include "sound.hpp"

#include <cstdio>
#include <cstdlib>

#include "dead_scratch.h"

extern "C" {
#include "hook.h"
}

namespace sound {
namespace {

// WRAM state of the queue (docs/mechanics.md, section on sound).
constexpr uint32_t kRing = 0x0900;           // 16 commands of 4 bytes
constexpr uint16_t kRingMask = 0x3F;         // byte index wraps at 64
constexpr uint16_t kEntrySize = 4;
constexpr uint32_t kHead = 0x24;             // index of the next command to send
constexpr uint32_t kTail = 0x3E;             // index where the next command goes
constexpr uint32_t kUploading = 0x1C80;      // non-zero while the chip is being loaded: no commands go out
constexpr uint32_t kLastEffect = 0x1C82;     // last port-0 command queued / the other kind, to tell repeats
constexpr uint32_t kLastPortCommand = 0x1C84;
constexpr uint32_t kEchoEffect = 0x1C86;     // what the chip must show on port 0 / 1 before it takes the next
constexpr uint32_t kEchoPortCommand = 0x1C88;
constexpr uint32_t kLoadedPack = 0x0001;     // 24-bit pointer of the music pack the chip holds
constexpr uint8_t kRepeatFlip = 0x80;        // a repeated command goes out with this bit flipped

// The ports as the CPU addresses them (bank 0, long addressing).
constexpr uint32_t kPortBase = 0x2140;

// The chip's side of the handshake (the values its boot ROM and the loaded program show).
constexpr uint8_t kReadyPort0 = 0xAA, kReadyPort1 = 0xBB;   // after a reset
constexpr uint8_t kRestartPort0 = 0xFF;                      // boot: port 0 = $FF restarts it
constexpr uint8_t kRestartPort1 = 0x10;                      // music pack: port 1 = $10 restarts it
constexpr uint8_t kFirstCounter = 0xCC;                      // first value of the transfer counter
constexpr uint8_t kBlockHeader = 0xFF;                       // port 1 while a block header is sent
constexpr uint8_t kProgramReady = 0xAA;                      // ports 2 and 3 once the program runs
constexpr uint8_t kStartProgram = 0x07;                      // port 1: run the program
constexpr uint8_t kProgramStarted = 0x87;
constexpr uint32_t kBootPackList = 0xC3A24F;                 // the list of 24-bit pointers uploaded at boot
constexpr unsigned kSpinLimit = 50u * 1000 * 1000;

class Apu {
public:
    static uint8_t read(Port p) { return ReadLong8(kPortBase + uint8_t(p)); }
    static void write(Port p, uint8_t v) { WriteLong8(kPortBase + uint8_t(p), v); }
    static void wait_for(Port p, uint8_t v) {
        for (unsigned spin = 0; read(p) != v; spin++) give_up_if(spin);
    }
    // Both ports show their values; the first is polled until it does, then the second once, and
    // a mismatch starts over with the first (the original's loop shape: the number of bus reads
    // decides when the chip answers).
    static void wait_for_both(Port a, uint8_t va, Port b, uint8_t vb) {
        for (unsigned spin = 0;; spin++) {
            if (read(a) == va && read(b) == vb) return;
            give_up_if(spin);
        }
    }

private:
    static void give_up_if(unsigned spin) {
        if (spin < kSpinLimit) return;
        std::fprintf(stderr, "sound: the chip does not answer\n");
        std::abort();
    }
};

// A transfer to the chip: the program as a list of blocks (length, address, bytes), each sent
// byte by byte against a counter the chip echoes.
class Upload {
public:
    enum class Start { Boot, MusicPack };

    // The chip is restarted and shows it is ready.
    explicit Upload(Start how) {
        if (how == Start::Boot) {
            Apu::write(Port::Command, kRestartPort0);
        } else {
            Apu::write(Port::Data, kRestartPort1);
        }
        Apu::wait_for_both(Port::Command, kReadyPort0, Port::Data, kReadyPort1);
        counter_ = kFirstCounter;
    }

    // C3:A5CE  Sends the blocks of one program part, up to its end marker (length 0).
    // The part starts at the 24-bit address `from`.
    void send_part(uint32_t from) {
        pos_ = from;
        for (;;) {
            unsigned length = next_byte();
            length |= unsigned(next_byte()) << 8;
            if (length == 0) return;
            send_block(length);
        }
    }

    // Ends the transfer: the next two bytes are the program's start address.
    void finish_boot() {
        send_start_address();
    }
    void finish_music_pack() {
        send_start_address();
        Apu::wait_for_both(Port::ArgLow, kProgramReady, Port::ArgHigh, kProgramReady);
        Apu::write(Port::Data, kStartProgram);
        Apu::wait_for(Port::Data, kProgramStarted);
        Apu::wait_for_both(Port::ArgLow, kProgramReady, Port::ArgHigh, kProgramReady);
    }

private:
    // C3:A647  The next byte of the stream.
    uint8_t next_byte() { return ReadLong8(pos_++ & 0xFFFFFF); }

    // The block header: destination address on ports 2 and 3; then every byte on port 1, each
    // against the counter on port 0 which the chip echoes when it has stored the byte.
    void send_block(unsigned length) {
        Apu::write(Port::Data, kBlockHeader);
        Apu::write(Port::ArgLow, next_byte());
        Apu::write(Port::ArgHigh, next_byte());
        Apu::write(Port::Command, counter_);
        Apu::wait_for(Port::Command, counter_);
        uint8_t n = 0;
        for (unsigned i = 0; i < length; i++, n++) {
            Apu::write(Port::Data, next_byte());
            Apu::write(Port::Command, n);
            Apu::wait_for(Port::Command, n);
        }
        // The counter for the next header: one past the last byte's, never 0 (0 is a byte count).
        counter_ = uint8_t(n + 1);
        if (counter_ == 0) counter_ = 1;
    }

    void send_start_address() {
        Apu::write(Port::ArgLow, next_byte());
        Apu::write(Port::ArgHigh, next_byte());
        Apu::write(Port::Data, 0);
        Apu::write(Port::Command, counter_);
        Apu::wait_for(Port::Command, counter_);
    }

    uint32_t pos_ = 0;
    uint8_t counter_ = 0;
};

// Sends every part of a list of 24-bit pointers (ends at a zero pointer).
void send_parts(Upload &up, uint32_t list) {
    for (;; list += 3) {
        uint32_t part = ReadLong8(list & 0xFFFFFF) | uint32_t(ReadLong8((list + 1) & 0xFFFFFF)) << 8 |
                        uint32_t(ReadLong8((list + 2) & 0xFFFFFF)) << 16;
        if (part == 0) return;
        up.send_part(part);
    }
}

// What follows an upload: the queue is empty, nothing is waiting for an echo.
void queue_reset_after_upload() {
    wram::u16(kTail) = 0;
    wram::u16(kHead) = 0;
    wram::u8(kUploading) = 0;
    wram::u8(kEchoEffect) = Apu::read(Port::Command) ^ kRepeatFlip;
    wram::u8(kEchoPortCommand) = Apu::read(Port::Data) ^ kRepeatFlip;
}

}  // namespace

bool Queue::push(Command &c) {
    if (c.port0) {
        if (c.port0 == wram::u8(kLastEffect)) c.port0 ^= kRepeatFlip;
        wram::u8(kLastEffect) = c.port0;
    } else {
        if (c.port1 == wram::u8(kLastPortCommand)) c.port1 ^= kRepeatFlip;
        wram::u8(kLastPortCommand) = c.port1;
    }
    uint16_t at = wram::u16(kTail);
    // Full when the next slot is the head. (The test is on the unwrapped index, so the last slot
    // is never seen as full: a push there overwrites the oldest command.)
    if (uint16_t(at + kEntrySize) == wram::u16(kHead)) return false;
    wram::u8(kRing + at) = c.port0;
    wram::u8(kRing + at + 1) = c.port1;
    wram::u8(kRing + at + 2) = c.port2;
    wram::u8(kRing + at + 3) = c.port3;
    wram::u16(kTail) = uint16_t(at + kEntrySize) & kRingMask;
    return true;
}

uint16_t Queue::tail() { return wram::u16(kTail); }
uint16_t Queue::head() { return wram::u16(kHead); }

void Queue::pump() {
    uint16_t head = wram::u16(kHead);
    if (head == wram::u16(kTail) || wram::u8(kUploading)) return;
    uint8_t port0 = wram::u8(kRing + head), port1 = wram::u8(kRing + head + 1);
    uint8_t port2 = wram::u8(kRing + head + 2), port3 = wram::u8(kRing + head + 3);
    if (port1 == 0) {
        // An effect: the chip must show the previous one's echo.
        if (uint8_t(wram::u8(kEchoEffect) ^ kRepeatFlip) != Apu::read(Port::Command)) return;
        Apu::write(Port::Command, port0);
        wram::u8(kEchoEffect) = port0;
    } else {
        if (uint8_t(wram::u8(kEchoPortCommand) ^ kRepeatFlip) != Apu::read(Port::Data)) return;
        Apu::write(Port::ArgHigh, port3);
        Apu::write(Port::ArgLow, port2);
        Apu::write(Port::Data, port1);
        wram::u8(kEchoPortCommand) = port1;
    }
    wram::u16(kHead) = uint16_t(head + kEntrySize) & kRingMask;
}

void play(Effect e) {
    Command c = Command::effect(e);
    Queue::push(c);
}

void upload_boot() {
    wram::u16(kTail) = 0;
    wram::u16(kHead) = 0;
    Upload up(Upload::Start::Boot);
    send_parts(up, kBootPackList);
    g_cpu->db = 0;
    up.finish_boot();
    queue_reset_after_upload();
}

bool upload_music_pack(uint32_t pack) {
    if (pack == (wram::u16(kLoadedPack) | uint32_t(wram::u8(kLoadedPack + 2)) << 16)) return false;
    wram::u16(kLoadedPack) = uint16_t(pack);
    wram::u8(kLoadedPack + 2) = uint8_t(pack >> 16);
    wram::u16(kUploading) = 1;
    Upload up(Upload::Start::MusicPack);
    send_parts(up, pack);
    g_cpu->db = 0;
    up.finish_music_pack();
    queue_reset_after_upload();
    SetFlag(FI, 0);   // (the upload ends with interrupts enabled, whatever its caller had)
    return true;
}

}  // namespace sound

// --- hook adapters ---------------------------------------------------------------------------

namespace {
constexpr uint32_t kCommandBytes = 0x40;     // the caller's command: $40..$43
constexpr uint32_t kPackPointer = 0x70;      // C3:A385's argument: $70..$72
}  // namespace

namespace sound {
// The body of C3:A4B5 on the command in [$40..$43], with the registers a caller may read: A = the
// new tail (or the slot index when full), C = the slot index + 4 reached the head, N/Z from the X
// the routine restores.
void push_scratch_command() {
    Cpu *c = g_cpu;
    Command cmd{wram::u8(kCommandBytes), wram::u8(kCommandBytes + 1), wram::u8(kCommandBytes + 2),
                wram::u8(kCommandBytes + 3)};
    uint16_t next = uint16_t(Queue::tail() + 4), head = Queue::head();
    bool stored = Queue::push(cmd);
    wram::u8(kCommandBytes) = cmd.port0;
    wram::u8(kCommandBytes + 1) = cmd.port1;
    SetM8(0);
    c->a = stored ? uint16_t(next & 0x3F) : next;
    SetNZ16(c->x);
    SetFlag(FC, next >= head);
}

namespace {
void set_command(uint8_t port0, uint8_t port1, uint8_t port2) {
    wram::u8(kCommandBytes) = port0;
    wram::u8(kCommandBytes + 1) = port1;
    wram::u8(kCommandBytes + 2) = port2;
    wram::u8(kCommandBytes + 3) = 0;
}
}  // namespace

// CC:815D  The routine takes the id in A and adds $40 (carry clear) to get the port-0 command.
void send_effect(Effect e) {
    constexpr uint8_t kIdBias = 0x40;
    SetM8(1);
    uint8_t id = uint8_t(e) - kIdBias;
    uint16_t sum = uint16_t(id) + kIdBias;
    set_command(uint8_t(sum), 0, 0);
    g_cpu->a = (g_cpu->a & 0xFF00) | uint8_t(sum);
    SetFlag(FV, (~(id ^ kIdBias) & (id ^ sum) & 0x80) != 0);
    push_scratch_command();
}

void send_raw(uint8_t command) {
    SetM8(1);
    set_command(command, 0, 0);
    push_scratch_command();
}

void send_volume() {
    SetM8(1);
    Command c = Command::volume();
    set_command(c.port0, c.port1, c.port2);
    g_cpu->a = (g_cpu->a & 0xFF00) | c.port2;
    push_scratch_command();
}

void send_fade() {
    SetM8(1);
    Command c = Command::fade();
    set_command(c.port0, c.port1, c.port2);
    g_cpu->a = (g_cpu->a & 0xFF00) | c.port2;
    push_scratch_command();
}
}  // namespace sound

extern "C" void Sound_QueuePush(void) {
    sound::push_scratch_command();
    Ret_RTL();
}

extern "C" void Sound_Cmd(void) {
    sound::send_effect(sound::Effect(uint8_t(g_cpu->a) + 0x40));
    Ret_RTL();
}
extern "C" void Sound_CmdRaw(void) {
    sound::send_raw(uint8_t(g_cpu->a));
    Ret_RTL();
}
extern "C" void Sound_CmdVolume(void) {
    sound::send_volume();
    Ret_RTL();
}
extern "C" void Sound_CmdFade(void) {
    sound::send_fade();
    Ret_RTL();
}
// The one-effect entries CC:8193-81DB: A = the id, then CC:815D.
#define EFFECT_HOOK(name, effect) \
    extern "C" void name(void) { sound::send_effect(sound::Effect::effect); Ret_RTL(); }
EFFECT_HOOK(Sound_MenuMove, MenuMove)
EFFECT_HOOK(Sound_MenuConfirm, MenuConfirm)
EFFECT_HOOK(Sound_PasswordRejected, PasswordRejected)
EFFECT_HOOK(Sound_PasswordChecked, PasswordChecked)
EFFECT_HOOK(Sound_CueRecordStart, CueRecordStart)
EFFECT_HOOK(Sound_CuePasswordIdle, CuePasswordIdle)
EFFECT_HOOK(Sound_CueAccepted, CueAccepted)
EFFECT_HOOK(Sound_CueCountdownEnd, CueCountdownEnd)
EFFECT_HOOK(Sound_CueCountdown, CueCountdown)
#undef EFFECT_HOOK

// The caller is the NMI body, which reads no flag the pump leaves.
extern "C" void Sound_QueuePump(void) {
    sound::Queue::pump();
    SetM8(0);
    SetX8(0);
    Ret_RTL();
}

extern "C" void Sound_UploadBoot(void) {
    Cpu *c = g_cpu;
    sound::upload_boot();
    uint8_t v = wram::u8(0x1C88);
    dead_scratch_poison(DEAD_SOUND);
    SetM8(1);
    SetX8(0);
    c->a = v;
    SetNZ8(v);
    SetFlag(FC, 1);
    SetFlag(FI, 0);
    Ret_RTL();
}

extern "C" void Sound_UploadPack(void) {
    Cpu *c = g_cpu;
    uint32_t pack = wram::u16(kPackPointer) | uint32_t(wram::u8(kPackPointer + 2)) << 16;
    SetFlag(FC, 1);
    if (!sound::upload_music_pack(pack)) {
        // Already loaded: the routine returns after comparing the pack pointers.
        SetM8(0);
        c->a = wram::u16(kPackPointer + 1);
        SetNZ16(0);
        SetFlag(FZ, 1);
        Ret_RTL();
        return;
    }
    uint8_t v = wram::u8(0x1C88);
    dead_scratch_poison(DEAD_SOUND);
    SetM8(1);
    SetX8(0);
    c->a = v;
    SetNZ8(v);
    SetFlag(FC, 1);
    SetFlag(FI, 0);
    Ret_RTL();
}
