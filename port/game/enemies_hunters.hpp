// The enemies that go after something: 0x96 (the extra life, which only wanders), 0x95 (heads for bombs and
// eats them) and 0x91 (chases the player and sets the cell next to it on fire).
#pragma once
#include <optional>

#include "enemies.hpp"

namespace enemy {

class Hunter : public Enemy {
public:
    using Enemy::Enemy;

    // The enemies that go after something (enemies_hunters.cpp).
    // The extra life on the first player's cell: a life, and it is gone (true).
    bool give_life() const;
    // The extra life.
    void update_extra_life() const;
    // The bomb on its cell goes (with 4 ticks of fuse or more, not exploding or frozen):
    // its cell and blast marks are cleared and its owner may place another.
    void eat_bomb() const;
    // The nearest bomb within 5 cells that way, up to a solid tile:
    // its distance (0xFF: none) and slot go to the two fields.
    void smell(Heading heading, uint8_t &distance_to, uint16_t &bomb_there) const;
    // The way to the nearest bomb smelt.
    std::optional<Heading> nearest_smell() const;
    // Head that way unless another enemy has the next cell.
    void turn_to_bomb(Heading heading) const;
    // On a bomb it eats it; at the centre of a cell it looks for one.
    void seek_bomb() const;
    // A move step that only solid tiles stop, not bombs.
    void step_over_bombs() const;
    // The bomb eater.
    void update_bomb_eater() const;
    // Stop on the cell's centre, immune, in the attack's animation.
    void start_igniting(Heading heading) const;
    // From the centre of its cell it looks 4 cells each way for the player (true: started).
    bool look_to_ignite() const;
    // A player on a neighbour cell: that cell burns (once an attack).
    void ignite_neighbour() const;
    // The end of the attack: the chase starts over and the burnt cell gets its floor back.
    void end_igniting() const;
    // The attack's part of the frame; true: nothing more this frame.
    bool ignite_tick() const;
    // The igniter.
    void update_igniter() const;
};

}  // namespace enemy
