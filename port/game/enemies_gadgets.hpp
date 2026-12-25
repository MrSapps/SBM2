// The machines of the stages: the track carts, the shuttles, the track blocks, the lift-off, the furnace and the
// push blocks.
#pragma once
#include <optional>

#include "enemies.hpp"

namespace enemy {

class Machine : public Enemy {
public:
    using Enemy::Enemy;

    // The machines (enemies_gadgets.cpp).
    // C1:9C2C  Ready for the next ride.
    void reset_cart() const;
    // C1:991F  At the end of the track the player walks up off it.
    void let_player_off() const;
    // C1:9A81  Take the first side the track goes on to, but not back; none: the ride is over.
    void take_turn(uint16_t track) const;
    // C1:9A2E  On the centre of a cell where the track does not go straight on: turn.
    void follow_track() const;
    // C1:99E5  Its picture and the player's, by its way.
    void face_cart() const;
    // C1:9954  The ride.
    void cart_ride() const;
    // C1:989E  Types $9A / $9B.
    void update_cart() const;
    // C1:A0F4 / A151 / A189 / A1C1  Go that way at its own speed.
    void set_course(Heading heading) const;
    // C1:A08F  The way along its lane, and the lane's end as the target.
    void pick_lane() const;
    // C1:9FA2  At the target cell's centre: it stands there.
    void arrive() const;
    // C1:9DBC / 9EDD  The player walks onto it / off it.
    void walk_aboard() const;
    void walk_ashore() const;
    // C1:9CDE  Standing at an end: the player gets on or off.
    void passenger_tick() const;
    // C1:9C66  Types $9C / $DC.
    void update_shuttle() const;
    // C1:A388  The way its track goes on, and the track's end as the target.
    void pick_track() const;
    // C1:A233  Its cell is solid, the one behind it track again.
    void block_track() const;
    // C1:A2B2  The first player stands right in front of it.
    bool player_in_front() const;
    // C1:A279  It pushes the player on the track in front of it along.
    void push_player() const;
    // C1:A1ED  Types $9D / $DD.
    void update_track_block() const;
    // C1:A43F  Types $9E / $DE: once its first animation is over it rises three cells and is gone.
    void update_lift_off() const;
    // C1:A93F  The bomb below it is swallowed and comes out as a $E3 object.
    void spit_out(bombs::Bomb bomb) const;
    // C1:A8CE  Types $9F / $DF.
    void update_furnace() const;
    // C1:AAC0  Types $A3 / $E3: after 16 frames it is the bomb again, about to go off.
    void update_spat_bomb() const;
    // C1:A810  Both cells solid, the floor behind it, the speed towards its side.
    void start_pushing() const;
    // C1:A72F  Settled: the hole is filled, or the block stands on its new cell.
    void settle_block() const;
    // C1:A6F3  Types $A2 / $E2.
    void update_push_block() const;
};

}  // namespace enemy
