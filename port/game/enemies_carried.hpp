// Bombs on the move: pulled by magnets, kicked, walking and thrown by the enemies.
#pragma once
#include <optional>

#include "enemies.hpp"

namespace enemy {

class MovingBomb : public Enemy {
public:
    using Enemy::Enemy;

    // Bombs on the move (enemies_carried.cpp).
    // C0:8CA3  The object is gone (parked off screen).
    void vanish_off_screen() const;
    // The bomb stands on this object's cell, ticking.
    void put_down_bomb(bombs::Bomb bomb) const;
    static void work_out_blast(bombs::Bomb bomb);
    // C0:8CF0  Worlds 1 and stage 1-7: a power spot gives it nine cells; a pulled bomb its owner's range.
    void reset_range(bombs::Bomb bomb) const;
    // C0:8C14  The object goes and the bomb stands where it was; in a flame it goes off at once.
    void land_bomb(bombs::Bomb bomb) const;
    // C1:AF56  On the centre of the cell it is pulled to.
    bool reached_pull_cell() const;
    // C1:AECF / AE87 / AE3F / ADF7  The magnets that look at it within four cells, and how far.
    void look_for_magnets() const;
    // C1:AD18  A magnet has it: it shakes until it settles.
    void wobble() const;
    // C1:ACD7  Next to a magnet: caught.
    bool caught_by_magnet() const;
    // C1:AC77  One cell on towards the magnet of `side`, which must be free to take it.
    void pull_towards(int side) const;
    // C1:AB6B  The magnets' part of the frame.
    void pull_tick_by_magnets() const;
    // C1:AF90  Its fuse, flames and items on its way.
    void pulled_bomb_tick() const;
    // C1:AB52  Types $A9 / $E9.
    void update_pulled_bomb() const;
    // C1:B18A  The bomb stands still again.
    void stop_bomb() const;
    // C1:B15B  Every second frame a tick of its fuse; out: it stops (true).
    bool moving_bomb_fuse() const;
    // C1:B05D / B11A  In a flame it stops, about to go off (true).
    bool lit_by_flame() const;
    // C1:B138  The next cell is solid, a bomb or taken.
    bool kicked_bomb_blocked() const;
    // C1:B0E0  Types $AF / $EF.
    void update_kicked_bomb() const;
    // C1:B07D  Type $B0: an x-ray chaser with a fuse.
    void update_walking_bomb() const;
    // C1:B1CA  The next entry of its flight path.
    void follow_flight_path() const;
    // C1:B23B  The path is over: it is a bomb again, or hops on from an occupied cell.
    void come_down() const;
    // C1:B1AE  Types $B1 / $F1.
    void update_thrown_bomb() const;
};

}  // namespace enemy
