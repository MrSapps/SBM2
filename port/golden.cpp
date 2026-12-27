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
uint64_t state(const Machine &m) {
    Hash h;
    const GameState &g = m.state;
    for (uint16_t v : {g.random.seed, g.mode.flags, g.stage.number, g.player.score_hundreds, g.clock.minutes, g.clock.seconds,
                       g.clock.frames, g.battle.winner})
        h.add(v);
    h.add(uint8_t(g.mode.lives));
    h.add(g.frame.brightness);
    if (const BossRecord &boss = g.boss.records[0]; boss.state) for (uint16_t v : {boss.x, boss.y, boss.hit_points}) h.add(v);

    constexpr uint16_t kEnd = 0xFFFF;
    constexpr uint32_t kMostObjects = 64, kMostBombs = 40;
    for (uint32_t i = 0; i < kMostObjects; i++) {
        const uint16_t object = g.objects.list[i];
        if (object == kEnd) break;
        if (object < 0x8000) { h.add(0); continue; }
        const ObjectRecord &o = g.objects.records[object >> 8 & 31];
        for (uint16_t v : {o.state, o.x, o.y, o.cell, o.x_pull}) h.add(v);
    }
    for (uint32_t i = 0; i < kMostBombs && !g.frame.scene_shown && !g.frame.loading; i++) {
        const uint16_t bomb = g.bombs.list[i];
        if (bomb == kEnd) break;
        const BombRecord &b = g.bombs.record(bomb);
        for (uint16_t v : {b.state, b.flames[0][0].picture, b.flames[0][1].cell}) h.add(v);
    }
    for (uint32_t cell = 0; cell < 0x1000; cell += 2) {
        if ((cell & 0x7F) >= 0x40) continue;
        h.add(g.field.maps.tiles[cell / 2]);
        h.add(g.field.maps.tiles[CellMaps::kCells + cell / 2]);
        h.add(g.field.maps.blasts[cell / 2]);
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

void print_frame(long frame, const Machine &machine, const uint32_t *pixels) {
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
