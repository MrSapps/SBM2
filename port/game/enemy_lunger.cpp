// The lunger $92.
#include "enemy_lunger.hpp"
#include "enemy_fields.hpp"
#include "rom.hpp"
#include "tiles.hpp"

namespace enemy {
namespace {

constexpr uint16_t kLungeCount = 0xBC;            // counts the frames up to the next lunge ...
constexpr uint16_t kLungePeriod = 0xC0;           // ... 192
constexpr uint16_t kLungeStep = 0xBE;             // the cell offset of one cell ahead
constexpr uint16_t kLungeState = 0xD0;            // kLunging, kStruck
constexpr uint16_t kLunging = 0x0001;             // it lunges
constexpr uint16_t kStruck = 0x0002;              // ... and struck the player
constexpr uint16_t kLungeFrames = 0xDA;           // the frames of the lunge so far
constexpr uint16_t kStrikeFirst = 0x3E, kStrikeEnd = 0x55;   // the frames it strikes in
constexpr uint16_t kStrikeReach = 3;              // cells ahead
constexpr uint16_t kStruckCell = 0xDE;            // the cell it struck (0: none) ...
constexpr uint16_t kStruckTile = 0xDC;            // ... and the tile that was there
constexpr uint16_t kSavedHitPoints = 0xBB;        // byte: the hit points, kept while it lunges
constexpr uint8_t kLungeImmune = 0xFF;
constexpr uint16_t kLungeWalkAnim = 0x08;

// The lunge animation and the cell step of each heading.
struct LungeHeading { uint16_t anim, step; };
LungeHeading lunge_heading(uint16_t heading) {
    if (heading & uint16_t(Heading::Right)) return {0x14, 0x0002};
    if (heading & uint16_t(Heading::Left)) return {0x18, 0xFFFE};
    if (heading & uint16_t(Heading::Down)) return {0x16, 0x0080};
    return {0x12, 0xFF80};
}

}  // namespace

void Lunger::start_lunge() const {
    LungeHeading h = lunge_heading(u16(off_heading));
    u16(AnimNumber) = h.anim;
    u16(kLungeStep) = h.step;
    stop_on_cell_centre();
    u16(off_action) = 0;
    u16(Timer) = 0;
    u16(AnimFlags) = 0;
    u8(kSavedHitPoints) = u8(field::HitPoints);
    u8(field::HitPoints) = kLungeImmune;
    u16(kLungeCount) = 0;
    u16(kLungeFrames) = 0;
}

void Lunger::strike() const {
    if (u16(kLungeState) & kStruck) return;
    uint16_t frames = u16(kLungeFrames);
    if (frames < kStrikeFirst || frames >= kStrikeEnd) return;
    uint16_t step = u16(kLungeStep);
    const uint16_t player_cell = first_player().u16(Cell);
    uint16_t cell = u16(Cell);
    for (uint16_t n = kStrikeReach; n; --n) {
        cell = uint16_t(cell + step);
        if (cell == player_cell) {
            u16(kStruckCell) = cell;
            u16(kStruckTile) = wram::tile(cell);
            wram::tile(cell) = tile::Flame;
            u16(kLungeState) = uint16_t(u16(kLungeState) | kStruck);
            return;
        }
    }
    u16(kStruckCell) = 0;
}

bool Lunger::lunge_frame() const {
    if (u16(Timer) != kAnimationOver) {
        strike();
        return false;
    }
    u16(off_move) = 0;
    u16(kLungeState) = 0;
    u16(kLungeCount) = 0;
    u16(off_target) = u16(Cell);
    u8(field::HitPoints) = u8(kSavedHitPoints);
    u16(off_action) = 0;
    u16(Timer) = 0;
    u16(AnimFlags) = 0;
    u16(AnimNumber) = kLungeWalkAnim;
    uint16_t struck = u16(kStruckCell);
    if (!struck) return true;
    // The cell gets back the tile it had, or (when that changed meanwhile) its floor.
    uint16_t saved = u16(kStruckTile), floor = wram::cell_item(struck);
    wram::tile(struck) = saved == floor ? saved : floor;
    return true;
}

bool Lunger::lunge_tick() const {
    if (has(Move::Hurt)) return false;
    if (u16(kLungeState) & kLunging) {
        u16(kLungeFrames) = uint16_t(u16(kLungeFrames) + 1);
        return !lunge_frame();
    }
    uint16_t count = u16(kLungeCount);
    if (count < kLungePeriod) {
        u16(kLungeCount) = uint16_t(count + 1);
        return false;
    }
    if (!near_cell_centre(rom::enemy_centre_tolerance(u16(off_speed)))) return false;
    start_lunge();
    u16(kLungeState) = uint16_t(u16(kLungeState) | kLunging);
    return true;
}

void Lunger::update() const {
    flame_and_tick();
    if (lunge_tick()) return;
    if (frozen_by_hurt()) return;
    walk();
}

}  // namespace enemy
