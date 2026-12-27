// Bombs on the move: pulled by magnets, kicked, walking and thrown by the enemies.
#pragma once
#include <optional>

#include "enemies.hpp"

namespace enemy {

class MovingBomb : public Enemy {
public:
    using Enemy::Enemy;

    // Bombs on the move (enemies_carried.cpp).
    // The object is gone (parked off screen).
    void vanish_off_screen() const;
    // The bomb stands on this object's cell, ticking.
    void put_down_bomb(bombs::Bomb bomb) const;
    static void work_out_blast(bombs::Bomb bomb);
    // Worlds 1 and stage 1-7: a power spot gives it nine cells; a pulled bomb its owner's range.
    void reset_range(bombs::Bomb bomb) const;
    // The object goes and the bomb stands where it was; in a flame it goes off at once.
    void land_bomb(bombs::Bomb bomb) const;
    // On the centre of the cell it is pulled to.
    bool reached_pull_cell() const;
    // The magnets that look at it within four cells, and how far.
    void look_for_magnets() const;
    // A magnet has it: it shakes until it settles.
    void wobble() const;
    // Next to a magnet: caught.
    bool caught_by_magnet() const;
    // One cell on towards the magnet of `side`, which must be free to take it.
    void pull_towards(int side) const;
    // The magnets' part of the frame.
    void pull_tick_by_magnets() const;
    // Its fuse, flames and items on its way.
    void pulled_bomb_tick() const;
    // A bomb a magnet pulls.
    void update_pulled_bomb() const;
    // The bomb stands still again.
    void stop_bomb() const;
    // Every second frame a tick of its fuse; out: it stops (true).
    bool moving_bomb_fuse() const;
    // In a flame it stops, about to go off (true).
    bool lit_by_flame() const;
    // The next cell is solid, a bomb or taken.
    bool kicked_bomb_blocked() const;
    // A kicked bomb.
    void update_kicked_bomb() const;
    // A walking bomb: an x-ray chaser with a fuse.
    void update_walking_bomb() const;
    // The next entry of its flight path.
    void follow_flight_path() const;
    // The path is over: it is a bomb again, or hops on from an occupied cell.
    void come_down() const;
    // A bomb a mini-boss threw.
    void update_thrown_bomb() const;
};

}  // namespace enemy
