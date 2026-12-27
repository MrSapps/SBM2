// World 3: the Shooter (0x90), the Teleporter (0x98), the mount a shot-down Shooter becomes, and the Rider (0x99)
// that sits on it.
#pragma once
#include <optional>

#include "enemies.hpp"

namespace enemy {

class World3Enemy : public Enemy {
public:
    using Enemy::Enemy;

    // World 3 (enemies_world3.cpp): mounts and their riders.
    // The rider thrown off appears.
    void throw_rider() const;
    // It is a mount from now on.
    void become_mount() const;
    // Stunned by a flame it flashes, then loses its rider and is a mount. False:
    // neither stunned nor in a flame.
    bool stunned_tick() const;
    // Nobody on it: on its cell's centre, the cell solid while the player rides another.
    void stand_as_mount() const;
    // The first player on its cell, within 8 pixels, gets on (true).
    bool take_up_player() const;
    // Ridden: at the player's position, looking its way (not while it jumps off).
    void follow_player() const;
    // The frame of a mount.
    void update_mount() const;
    // Stop, immune, and shoot that way.
    void shoot(Heading heading) const;
    // 64 frames after the last shot it looks 10 cells each way for the player.
    bool look_to_shoot() const;
    // The shooting's part of the frame (true: nothing more this frame).
    bool shoot_tick() const;
    // The Shooter.
    void update_shooter() const;
    // A cell of the stage's list, at random, that no other enemy has.
    void pick_return_cell() const;
    // Away: after 192 frames it comes back somewhere else.
    void away_tick() const;
    // After 448 frames of walking it vanishes (true: nothing more this frame).
    bool teleport_tick() const;
    // The Teleporter.
    void update_teleporter() const;
    // The side with a free cell two cells away the rider lands on.
    void pick_landing() const;
    // Thrown off.
    void fly_off() const;
    // Down: it walks from now on, or hops on when the cell is solid.
    void land_or_bounce() const;
    // A frame of the flight.
    void flight_tick() const;
    // The Rider: the flight, then the generic walker.
    void update_rider() const;
};

}  // namespace enemy
