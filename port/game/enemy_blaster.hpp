// The blasters (0x88, 0x89): chasers that count their frames and, when the count is out, crouch and set
// off a blast on their own cell.
#pragma once
#include "enemies.hpp"

namespace enemy {

// The blast a blaster sets off (by its kind).
enum class BlastKind : uint16_t {
    Plain = 0,              // 0x88
    Piercing = 1,           // 0x89: the flames go through items
};

class Blaster : public Enemy {
public:
    Blaster(uint16_t p, BlastKind kind) : Enemy(p), kind_(kind) {}
    // The frame: a chaser that counts; when the count is out it attacks.
    void update() const;
    // The attack frame: no blast on a tile with bit 6 set.
    void attack() const;
    // Start the AI over: the type's state (`move` to the end of the own fields) and the attack count go, the
    // walking animation, the target its own cell.
    void reset_ai() const;
    // Crouch on the cell's centre for 0x20 frames (once).
    void start_attack() const;
    // When the crouch animation is over, a blast centred on `cell` (once).
    void spawn_blast(uint16_t cell) const;
    // After the blast: the countdown, then the rest animation, then the AI starts again.
    void wait_after_blast() const;

private:
    BlastKind kind_;
};

}  // namespace enemy
