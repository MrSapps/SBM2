// The dasher $86 and the lurker $8B.
#include "enemy_dasher.hpp"
#include "enemy_fields.hpp"
#include "rom.hpp"
#include "tiles.hpp"

namespace enemy {
namespace {

// $86.
constexpr uint16_t kWarmCount = 0xBC;             // counts its first frames ...
constexpr uint16_t kWarmFrames = 0x40;            // ... up to 64
constexpr uint16_t kDashedCells = 0xBE;           // the cells of the dash so far ...
constexpr uint16_t kDashCells = 4;                // ... at most
constexpr uint16_t kDashRest = 0x80;              // frames it rests after a dash
constexpr uint16_t kDashRestAnim = 0x12;
constexpr uint16_t kDashSightRange = 8;
constexpr Move kKeepAfterStop = Move(0x7F00);     // only the type's own bits stay when a move stops
// $8B.
constexpr uint16_t kLurkRest = 0x500;             // frames it rests where a move stopped
constexpr uint16_t kLurkCrouchAt = 0x20;          // ... crouching for the last of them
constexpr uint16_t kLurkCrouchAnim = 0x16;
constexpr uint16_t kLurkRestAnim = 0x12;

bool blocked_tile(uint16_t tile) { return tile == tile::BombTicking || (tile & tile::Solid); }

// Start the animation `anim` from its first frame (the timer and the restart flag cleared).
void start_pose(const Enemy &e, uint16_t anim) {
    e.u16(Object::Timer) = 0;
    e.u16(Object::AnimFlags) &= uint16_t(~kRestartAnim);
    e.u16(Object::AnimNumber) = anim;
}

}  // namespace

bool Dasher::warming_up() const {
    uint16_t n = u16(kWarmCount);
    if (n >= kWarmFrames) return false;
    u16(kWarmCount) = uint16_t(n + 1);
    u16(off_wait) = 0;
    return true;
}

void Dasher::dash_step() const {
    keep_to_lane();
    // The cell on from its own and the target cell must be free; then it counts the cells it has dashed.
    bool stops = blocked_tile(wram::tile(uint16_t(u16(Cell) + u16(off_step)))) || blocked_tile(wram::tile(target_cell()));
    if (!stops) {
        if (u16(Cell) != target_cell()) return;
        if (!near_cell_centre(rom::enemy_centre_tolerance(u16(off_speed)))) return;
        uint16_t cells = uint16_t(u16(kDashedCells) + 1);
        u16(kDashedCells) = cells;
        if (cells < kDashCells && try_continue()) return;
    }
    stop_for_a_while(kKeepAfterStop, kDashRest);
    start_pose(*this, kDashRestAnim);
}

bool Dasher::pick_dash_direction() const {
    if (count_down_wait()) return false;
    release_own_entry();
    auto sight = look_around(kDashSightRange);
    uint16_t h = sight ? heading_index(sight->way) : uint16_t(wram::u16(wram::addr::RandomWord) & 3);
    if (!pick_heading(h)) return false;
    u16(kDashedCells) = 0;
    return true;
}

void Dasher::update() const {
    flame_and_tick();
    if (warming_up()) return;
    if (frozen_by_hurt()) return;
    if (moving()) return dash_step();
    read_neighbours();
    if (pick_dash_direction()) start_move();
}

void Lurker::lurk_pose() const {
    if (has(Move::Hurt)) return;
    if (u16(off_wait) == kLurkCrouchAt) start_pose(*this, kLurkCrouchAnim);
}

void Lurker::lurk_step() const {
    if (step_or_rest(kLurkRest) == StepResult::Stopped) start_pose(*this, kLurkRestAnim);
}

void Lurker::update() const {
    flame_and_tick();
    lurk_pose();
    if (frozen_by_hurt()) return;
    if (moving()) lurk_step();
    else wander();
}

}  // namespace enemy
