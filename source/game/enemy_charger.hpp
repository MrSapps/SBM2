// The charger (0x81): a walker that charges at a player it sees in line within 6 cells.
#pragma once
#include "enemies.hpp"

namespace enemy {

class Charger : public Enemy {
public:
    using Enemy::Enemy;
    // The frame: the generic walker that watches for the player in line.
    void update() const;
    // Set off along the row / column the player was seen on (`step` the cell
    // offset towards it): stopped, the charge's speed noted (1.5 px a frame), a wait of 32 frames,
    // the heading, its animation and the sign of the speed.
    void set_off_charge(Axis axis, uint16_t step) const;
    // Look for the player (the stage's sight words; the target noted) and set off. True:
    // it saw the player.
    bool look_to_charge() const;
    // A step of the walk: at a cell's centre it looks for the player first.
    void watch_step() const;
    // A step of the charge: the wait, then the speed, then move steps.
    void charge_step() const;
};

}  // namespace enemy
