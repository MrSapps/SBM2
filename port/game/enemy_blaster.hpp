// The blasters ($88, $89): chasers that count their frames and, when the count is out, crouch and set
// off a blast on their own cell.
#pragma once
#include "enemies.hpp"

namespace enemy {

// The blast a blaster sets off (C1:8962 with A = the kind).
enum class BlastKind : uint16_t {
    Plain = 0,              // $88
    Piercing = 1,           // $89: the flames go through items
};

class Blaster : public Enemy {
public:
    Blaster(uint16_t p, BlastKind kind) : Enemy(p), kind_(kind) {}
    // C1:86EB / 87BB  The frame: a chaser that counts; when the count is out it attacks.
    void update() const;
    // C1:8777 / 8890  The attack frame: no blast on a tile with bit 6 set.
    void attack() const;
    // C1:892D  Start the AI over: the type's state (+$C0-$DF) and the attack count go, the
    // walking animation, the target its own cell.
    void reset_ai() const;
    // C1:8A09  Crouch on the cell's centre for $20 frames (once).
    void start_attack() const;
    // C1:8962  When the crouch animation is over, a blast centred on `cell` (once).
    void spawn_blast(uint16_t cell) const;
    // C1:88D4  After the blast: the countdown, then the rest animation, then the AI starts again.
    void wait_after_blast() const;

private:
    BlastKind kind_;
};

}  // namespace enemy
