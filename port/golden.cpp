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

constexpr uint8_t kDriverRuns = 2;                     // Snes.apu_mode: commands, not an upload
Hash commands, uploads;                                // (of the run so far: one lost command shows from there on)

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

void watch_sound(Snes *s, int port, uint8_t value, int write) {
    if (!write) return;
    (s->apu_mode == kDriverRuns ? commands : uploads).add(uint32_t(port) << 8 | value);
}

void print_frame(long frame, const Snes &machine, const uint32_t *pixels) {
    char picture[17] = "-";
    if (pixels) {
        Hash h;
        for (unsigned i = 0; i < 256 * 224; i++) h.add(pixels[i]);
        std::snprintf(picture, sizeof picture, "%016llx", static_cast<unsigned long long>(h.value()));
    }
    std::printf("%ld %s %016llx %016llx %016llx\n", frame, picture, static_cast<unsigned long long>(commands.value()),
                static_cast<unsigned long long>(uploads.value()), static_cast<unsigned long long>(state(machine)));
}

}  // namespace golden
