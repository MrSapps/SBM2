// World 3: the Shooter ($90), the Teleporter ($98), the mount a shot-down Shooter becomes, and the Rider ($99)
// that sits on it.
#pragma once
#include <optional>

#include "enemies.hpp"

namespace enemy {

class World3Enemy : public Enemy {
public:
    using Enemy::Enemy;

    // World 3 (enemies_world3.cpp): mounts and their riders.
    // C1:C790  The rider thrown off appears.
    void throw_rider() const;
    // C1:C87A / C91D  It is a mount from now on.
    void become_mount() const;
    // C1:C0BC / C49E  Stunned by a flame it flashes, then loses its rider and is a mount. False:
    // neither stunned nor in a flame.
    bool stunned_tick() const;
    // C1:C721  Nobody on it: on its cell's centre, the cell solid while the player rides another.
    void stand_as_mount() const;
    // C1:C983  The first player on its cell, within 8 pixels, gets on (true).
    bool take_up_player() const;
    // C1:CA2A  Ridden: at the player's position, looking its way (not while it jumps off).
    void follow_player() const;
    // C1:C0A6 / C47A + C6EE  The frame of a mount.
    void update_mount() const;
    // C1:C1D1  Stop, immune, and shoot that way.
    void shoot(Heading heading) const;
    // C1:C186  64 frames after the last shot it looks 10 cells each way for the player.
    bool look_to_shoot() const;
    // C1:C13F  The shooting's part of the frame (true: nothing more this frame).
    bool shoot_tick() const;
    // C1:C091  Type $90.
    void update_shooter() const;
    // C1:C59E  A cell of the stage's list, at random, that no other enemy has.
    void pick_return_cell() const;
    // C1:C56F  Away: after 192 frames it comes back somewhere else.
    void away_tick() const;
    // C1:C523  After 448 frames of walking it vanishes (true: nothing more this frame).
    bool teleport_tick() const;
    // C1:C473  Type $98.
    void update_teleporter() const;
    // C1:982B  The side with a free cell two cells away the rider lands on.
    void pick_landing() const;
    // C1:97C3  Thrown off.
    void fly_off() const;
    // C1:9748  Down: it walks from now on, or hops on when the cell is solid.
    void land_or_bounce() const;
    // C1:65F1 / 971C  A frame of the flight.
    void flight_tick() const;
    // C1:96FA  Type $99: the flight, then the generic walker.
    void update_rider() const;
};

}  // namespace enemy
