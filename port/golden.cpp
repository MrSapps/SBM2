// The frame hashes of the referee: see golden.hpp.
#include "golden.hpp"

#include <cstdio>
#include <initializer_list>

#include "wram_names.hpp"

namespace golden {
namespace {

namespace addr = wram::addr;

class Hash {
public:
    void add(uint32_t v) { h_ = (h_ ^ v) * 1099511628211ULL; h_ ^= h_ >> 29; }
    uint64_t value() const { return h_; }

private:
    uint64_t h_ = 1469598103934665603ULL;
};

Hash sounds;                                           // (of the run so far: one that is lost shows from there on)

void write(int port, uint8_t value) { sounds.add(uint32_t(port) << 8 | value); }

uint8_t repeated(uint8_t code, uint8_t &last) {
    constexpr uint8_t kFlip = 0x80;
    if (code == last) code ^= kFlip;
    return last = code;
}

// What the rules of the game have decided: by name, in an order of their own.
uint64_t state(const Snes &m) {
    const auto word = [&](uint32_t a) {
        const uint32_t at = (a >> 16) == 0x7F ? (a & 0xFFFF) | 0x10000 : a & 0xFFFF;
        return uint16_t(m.wram[at] | m.wram[at + 1] << 8);
    };
    Hash h;
    for (uint32_t a : {addr::RngSeed, addr::GameModeFlags, addr::CurrentStage, addr::ScoreHundreds,
                       addr::TimerMinutes, addr::TimerSeconds, addr::TimerFrames, addr::Winner})
        h.add(word(a));
    h.add(m.wram[addr::Lives]);
    h.add(m.wram[addr::Brightness]);
    if (word(addr::BossObj)) for (uint32_t field : {0x11, 0x14, 0x20}) h.add(word(addr::BossObj + field));

    constexpr uint16_t kEnd = 0xFFFF;
    constexpr uint32_t kMostObjects = 64, kMostBombs = 40;
    constexpr uint32_t kX = 0x10, kY = 0x18, kCell = 0xA8, kAnimation = 0x20;
    for (uint32_t i = 0; i < kMostObjects; i++) {
        const uint16_t object = word(addr::ObjectList + 2 * i);
        if (object == kEnd) break;
        if (object < 0x8000) { h.add(0); continue; }
        for (uint32_t field : {0u, kX, kY, kCell, kAnimation}) h.add(word(0x7E0000 + object + field));
    }
    for (uint32_t i = 0; i < kMostBombs; i++) {
        const uint16_t bomb = word(addr::BombList + 2 * i);
        if (bomb == kEnd) break;
        for (uint32_t field : {0u, kX, kY}) h.add(word(0x7F0000 + bomb + field));
    }
    for (uint32_t cell = 0; cell < 0x1000; cell += 2) {
        if ((cell & 0x7F) >= 0x40) continue;
        h.add(word(addr::TileMap + cell));
        h.add(word(addr::CellItems + cell));
        h.add(word(addr::BlastMap + cell));
    }
    return h.value();
}

}  // namespace

void Sounds::play(int code) { write(0, repeated(uint8_t(code), last_)); }

void Sounds::command(uint8_t code, uint8_t argument) {
    write(3, 0);
    write(2, argument);
    write(1, repeated(code, last_command_));
}

void Sounds::silence() {
    constexpr uint8_t kRestart = 0xFF;
    if (runs_) write(0, kRestart);
    runs_ = true;
    last_ = last_command_ = 0;
}

void Sounds::use_set(int) {
    constexpr uint8_t kLoad = 0x10, kStart = 0x07;
    write(1, kLoad);
    write(1, kStart);
}

void Sounds::play_tune(int tune) { play(0x01 + tune); }
void Sounds::play_effect(int effect) { play(0x41 + effect); }
void Sounds::fade_out_music(uint8_t speed) { command(0x18, speed); }
void Sounds::stop_effects() { command(0x12, 0); }

void print_frame(long frame, const Snes &machine, const uint32_t *pixels) {
    char picture[17] = "-";
    if (pixels) {
        Hash h;
        for (unsigned i = 0; i < 256 * 224; i++) h.add(pixels[i]);
        std::snprintf(picture, sizeof picture, "%016llx", static_cast<unsigned long long>(h.value()));
    }
    std::printf("%ld %s %016llx %016llx\n", frame, picture, static_cast<unsigned long long>(sounds.value()),
                static_cast<unsigned long long>(state(machine)));
}

}  // namespace golden
