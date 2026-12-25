// The juggler mini-boss ($A5 / $A7 / $A8): by the world it kicks the bombs of the list at the player
// (world 1), makes them walk (world 3) or sets them off when the player is in their reach (world 4).
#include "enemy_mini_boss.hpp"
#include "bombs.hpp"
#include "enemy_fields.hpp"
#include "stage.hpp"

namespace enemy {
namespace {

constexpr uint16_t kListEnd = 0xFFFF;
constexpr uint16_t kNotPlayable = 0x5100;       // bomb state: going off, held, or bit 8
constexpr uint16_t kWorldOf = 0x00F0;           // CurrentStage: the world
constexpr uint16_t kKickWorld = 0x10, kWalkWorld = 0x30, kDetonateWorld = 0x40;
constexpr uint8_t kLatestFuse = 3;              // a bomb with fewer fuse ticks left is left alone
constexpr uint16_t kKickRange = 10;             // cells a kick looks along
constexpr uint16_t kSlidingBomb = 0xEF, kWalkingBomb = 0xB0;
constexpr uint16_t kBombObjectAnim = 0x14;
constexpr uint16_t kSlideSpeed = 2;             // px a frame
constexpr uint16_t kWalkSpeed = 1;
constexpr uint16_t kReachMask = 0x000F;         // the reach of a bomb: its range + 1, 4 bits
constexpr uint16_t kLiveState = 0x9000;
constexpr uint16_t kDroppedFlags = 0x0C00;
constexpr uint16_t kSolid = 0x0080;
constexpr uint16_t kBombTile = 0x43;
constexpr uint16_t kFirstSpawned = 0x8500;      // the first spawned object
constexpr uint16_t kPlayerAbsent = 0x0800;
struct BombLine { Heading heading; uint16_t step; };
constexpr BombLine kBombLines[] = {
    {Heading::Right, 2}, {Heading::Left, 0xFFFE}, {Heading::Down, 0x80}, {Heading::Up, 0xFF80}};

bool player_absent() { return first_player().u16(Object::State) & kPlayerAbsent; }

}  // namespace

void MiniBoss::play_bombs() const {
    wram::u8(0x99) = 0x7F;                      // [$97]: each bomb of the list in turn (bank $7F)
    for (uint16_t i = 0;; i += 2) {
        uint16_t bomb = wram::u16(wram::addr::BombList + i);
        if (bomb == kListEnd) return;
        wram::u16(0x97) = bomb;
        uint16_t state = bombs::Bomb(bomb).state();
        if ((state & kNotPlayable) || !(state & bombs::state::AltAnim)) continue;
        play_bomb(bomb);
    }
}

void MiniBoss::play_bomb(uint16_t bomb) const {
    switch (wram::u16(wram::addr::CurrentStage) & kWorldOf) {
    case kKickWorld:
        return kick_bomb(bomb);
    case kWalkWorld:
        if (auto o = bomb_object(bomb)) {
            o->u16(off_speed) = kWalkSpeed;
            finish_bomb_object(*o, bomb, kWalkingBomb);
        }
        return;
    case kDetonateWorld:
        return detonate_bomb(bomb);
    }
}

void MiniBoss::kick_bomb(uint16_t bomb) const {
    if (player_absent()) return;
    const uint16_t from = bombs::Bomb(bomb).cell(), player_cell = first_player().u16(Cell);
    for (const BombLine &line : kBombLines) {
        uint16_t at = from;
        for (uint16_t n = kKickRange; n; n--) {
            at = uint16_t(at + line.step);
            if (at != player_cell) continue;
            // The player is in line: the bomb slides if the cell next to it is free.
            uint16_t next = uint16_t(from + line.step);
            uint16_t tile = wram::tile(next);
            if ((tile & kSolid) || tile == kBombTile || next == player_cell) break;
            if (auto o = bomb_object(bomb)) {
                slide(*o, line.heading);
                finish_bomb_object(*o, bomb, kSlidingBomb);
            }
            return;
        }
    }
}

void MiniBoss::detonate_bomb(uint16_t bomb) const {
    if (player_absent()) return;
    bombs::Bomb b(bomb);
    const uint16_t from = b.cell();
    if (from == u16(Cell)) return;                          // the bomb lies on the boss's own cell
    const uint16_t reach = uint8_t(b.range() + 1) & kReachMask;    // (0: 65536 cells)
    // The first spawned object in its reach spares it; then the player sets it off.
    for (bool player : {false, true}) {
        const uint16_t target = Object(player ? kPlayerOne : kFirstSpawned).u16(Cell);
        for (const BombLine &line : kBombLines) {
            uint16_t at = from, n = reach;
            do {
                at = uint16_t(at + line.step);
                if (at != target) continue;
                if (!player) return;
                b.fuse() = 1;
                return;
            } while (--n);
        }
    }
}

std::optional<Object> MiniBoss::bomb_object(uint16_t bomb) const {
    bombs::Bomb b(bomb);
    if (b.fuse() < kLatestFuse) return std::nullopt;
    auto o = Object::allocate();
    if (!o) return std::nullopt;
    o->clear();
    b.state() = uint16_t(b.state() | bombs::state::Frozen);
    const uint16_t cell = b.cell();
    stage::Map::restore(cell, b.gfx());
    o->u16(State) = kLiveState;
    o->u16(Flags) = kDroppedFlags;
    o->u16(Cell) = cell;
    o->u16(off_target) = cell;
    stage::CellCentre at = stage::Map::centre(cell);
    o->u16(X) = at.x;
    o->u16(Y) = at.y;
    return o;
}

void MiniBoss::slide(const Object &o, Heading heading) {
    o.u16(off_step) = step_towards(heading);
    bool across = heading == Heading::Right || heading == Heading::Left;
    o.u16(across ? XSpeed : YSpeed) = kSlideSpeed;
    uint16_t state = uint16_t(o.u16(State) & ~(RunsLeft | RunsUp));
    if (heading == Heading::Left) state |= RunsLeft;
    if (heading == Heading::Up) state |= RunsUp;
    o.u16(State) = state;
}

void MiniBoss::finish_bomb_object(const Object &o, uint16_t bomb, uint16_t kind) const {
    o.u16(field::NormalPalette) = u16(field::NormalPalette);
    o.u16(field::Palette) = u16(field::NormalPalette);
    o.u16(Kind) = kind;
    o.u16(field::FrameCount) = u16(field::FrameCount);
    o.u16(AnimNumber) = kBombObjectAnim;
    for (uint16_t i = 0; i < 3; i++) o.u8(AiRoutine + i) = u8(AiRoutine + i);
    o.u16(field::CarriedWord) = bomb;
    bombs::Bomb(bomb).clear_blast_map();
}

}  // namespace enemy
