// The enemies that go after something: $96 (the extra life, which only wanders), $95 (heads for bombs and
// eats them) and $91 (chases the player and sets the cell next to it on fire).
#pragma once
#include <optional>

#include "enemies.hpp"

namespace enemy {

class Hunter : public Enemy {
public:
    using Enemy::Enemy;

    // The enemies that go after something (enemies_hunters.cpp).
    // C1:CABD  The extra life on the first player's cell: a life, and it is gone (true).
    bool give_life() const;
    // C1:CA78  Type $96.
    void update_extra_life() const;
    // C1:B389  The bomb on its cell goes (with 4 ticks of fuse or more, not exploding or frozen):
    // its cell and blast marks are cleared and its owner may place another.
    void eat_bomb() const;
    // C1:B792 / B695 / B6E6 / B737  The nearest bomb within 5 cells that way, up to a solid tile:
    // its distance ($FF: none) and slot go to the two fields.
    void smell(Heading heading, uint16_t distance_field, uint16_t bomb_field) const;
    // C1:B440  The way to the nearest bomb smelt.
    std::optional<Heading> nearest_smell() const;
    // C1:B5AE / B4C4 / B513 / B55F  Head that way unless another enemy has the next cell.
    void turn_to_bomb(Heading heading) const;
    // C1:B3F7  On a bomb it eats it; at the centre of a cell it looks for one.
    void seek_bomb() const;
    // C1:B61D  A move step (C1:6366) that only solid tiles stop, not bombs.
    void step_over_bombs() const;
    // C1:B347  Type $95.
    void update_bomb_eater() const;
    // C1:BD2F  Stop on the cell's centre, immune, in the attack's animation.
    void start_igniting(Heading heading) const;
    // C1:BC12  From the centre of its cell it looks 4 cells each way for the player (true: started).
    bool look_to_ignite() const;
    // C1:BAF2  A player on a neighbour cell: that cell burns (once an attack).
    void ignite_neighbour() const;
    // C1:BB5E (the end)  The chase starts over and the burnt cell gets its floor back.
    void end_igniting() const;
    // C1:BAD2  The attack's part of the frame; true: nothing more this frame.
    bool ignite_tick() const;
    // C1:BA6B  Type $91.
    void update_igniter() const;
};

}  // namespace enemy
