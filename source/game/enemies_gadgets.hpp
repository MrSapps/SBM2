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
    // Ready for the next ride.
    void reset_cart() const;
    // At the end of the track the player walks up off it.
    void let_player_off() const;
    // Take the first side the track goes on to, but not back; none: the ride is over.
    void take_turn(uint16_t track) const;
    // On the centre of a cell where the track does not go straight on: turn.
    void follow_track() const;
    // Its picture and the player's, by its way.
    void face_cart() const;
    // The ride.
    void cart_ride() const;
    // A track cart.
    void update_cart() const;
    // Go that way at its own speed.
    void set_course(Heading heading) const;
    // The way along its lane, and the lane's end as the target.
    void pick_lane() const;
    // At the target cell's centre: it stands there.
    void arrive() const;
    // The player walks onto it / off it.
    void walk_aboard() const;
    void walk_ashore() const;
    // Standing at an end: the player gets on or off.
    void passenger_tick() const;
    // The shuttle platform.
    void update_shuttle() const;
    // The way its track goes on, and the track's end as the target.
    void pick_track() const;
    // Its cell is solid, the one behind it track again.
    void block_track() const;
    // The first player stands right in front of it.
    bool player_in_front() const;
    // It pushes the player on the track in front of it along.
    void push_player() const;
    // The track block.
    void update_track_block() const;
    // The lift-off: once its first animation is over it rises three cells and is gone.
    void update_lift_off() const;
    // The bomb below it is swallowed and comes out as a spat-out bomb object.
    void spit_out(bombs::Bomb bomb) const;
    // The furnace.
    void update_furnace() const;
    // The bomb a furnace spits out: after 16 frames it is the bomb again, about to go off.
    void update_spat_bomb() const;
    // Both cells solid, the floor behind it, the speed towards its side.
    void start_pushing() const;
    // Settled: the hole is filled, or the block stands on its new cell.
    void settle_block() const;
    // A sliding push block.
    void update_push_block() const;
};

}  // namespace enemy
