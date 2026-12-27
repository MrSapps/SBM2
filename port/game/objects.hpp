// Game objects: the 256-byte records of the players, enemies, carried things and effects in
// $7E8000 + $100 * n (docs/restructure-plan.md). Only what the converted modules need so far.
#pragma once
#include <cstdint>
#include <optional>

#include "wram.hpp"

// The directions held or headed for (+$6C, +$6E, Object::heading).
namespace heading {
constexpr uint16_t Right = 0x0100, Left = 0x0200, Down = 0x0400, Up = 0x0800, Any = 0x0F00;
}

class Object {
public:
    // Bits of `state`: which way it runs.
    static constexpr uint16_t RunsLeft = 0x0001;
    static constexpr uint16_t RunsUp = 0x0002;

    explicit Object(uint16_t id) : r_(&g_state->objects.record(id)), id_(id) {}
    uint16_t ptr() const { return id_; }
    ObjectRecord *operator->() const { return r_; }
    ObjectRecord &operator*() const { return *r_; }
    uint16_t &operator->*(ObjectRecord::Word field) const { return r_->*field; }
    uint8_t &operator->*(ObjectRecord::Byte field) const { return r_->*field; }

    // The first free slot of the 27 spawned-object slots ($7E8500 on), as C1:2EC4 finds it.
    static std::optional<Object> allocate();
    // The first free slot of the 28 slots from $7E8400 that effects and thrown things use
    // (C0:2F1B; the slots of allocate() are the last 27 of them).
    static std::optional<Object> spawn_slot();
    // C0:2F1B + C0:2196  Take a free slot and fill it from a 14-byte record in ROM: state, flags,
    // x, y, kind, palette, animation number. `tag` goes to +$0A (the caller's
    // object index). The record's animation starts (start_animation).
    static std::optional<Object> spawn_from(uint32_t record);
    // C0:2196  The same for a slot the caller has.
    void start_from(uint32_t record) const;
    // C0:21B0 + C0:21DC  Start the animation +$50 names: the frame pointer for the animation
    // set in +$6A (the next set when +$6E has a direction bit) goes to +$70..+$72.
    void start_animation() const;

    // object_motion.cpp: what every object does in a frame.
    //
    // C0:A380  The speeds are added to the position.
    void move() const;
    // C1:5643  An object that stands on the map goes with it when the stage scrolls.
    void drift() const;
    // C0:A570  After a hit: it blinks between its own palette and white until the time is up.
    void flash() const;
    // C0:A146  The position wraps round the stage; an object that leaves the screen is hidden or, when
    // it is not to be kept, gone.
    void wrap() const;
    // C1:3F90  The same on a screen that does not scroll.
    void wrap_on_screen() const;
    // C0:A8D3  Where it is heading: the direction it moves in, or the one held (Heading bits).
    uint16_t heading() const;
    // C0:A4F7  The graphics cell and the cell under it, the tile on that.
    void update_cell() const;

    // The animation of a player, which follows the direction held.
    //
    // C0:22E2  Notes a new direction, and which way the speeds run.
    void track_direction() const;
    // C0:224A  Starts the animation of a new direction, or of standing still.
    void choose_animation() const;
    // C0:A120  A frame of the animation.
    void animate() const;

    // The animation of an enemy or an effect: AnimNumber in its own list (+$90 + 3 * Anim).
    //
    // C1:4E82  Starts it when AnimFlags ask for that.
    void restart_own_animation() const;
    // C1:53D4  A frame of it; a finished walking animation starts again.
    void animate_own() const;

    // C1:7009  Zero the record.
    void clear() const;
    // C1:AA39  Idle defaults: no speed, no timers, the default per-frame code.
    void init_fields() const;
    // The per-frame code every fresh object starts with (C2:2A00).
    void use_default_animation() const;
    // The per-frame code of this object (a 24-bit ROM address).
    void set_animation(uint32_t script) const;

    // C0:8D3A, C0:8D52  Stop dead along one axis: the speed and the speed's extra words (+$24/+$26,
    // +$2C/+$2E, a second speed pair the object keeps for its other uses) go to zero.
    void stop_x() const;
    void stop_y() const;
    // C0:A2B8  Add the acceleration (+$24-$27 along x, +$2C-$2F along y) to the speed; State bits 2 / 3
    // say it brakes: a speed that would turn negative stops, turns round and speeds up from there.
    void accelerate() const;
    // C0:A228  State bits 6 / 7: at its limit (+$34-$37, +$3C-$3F) the x / y speed starts braking.
    void limit_speed() const;
    // C1:63E8  Both fractions of the position go to zero.
    void clear_fractions() const;
    // Stop on the middle of the cell it stands in (C1:8074): position = cell centre, no speed.
    void stop_at_cell_centre() const;
    // C1:9BFB  Within `tolerance` pixels of the middle of its cell, in both axes.
    bool near_cell_centre(uint16_t tolerance) const;
    // C0:BEA6  Work out the cell the object's position lies in and the tile on it; the cell it
    // was on before is kept in PreviousCell. Returns the cell.
    uint16_t update_tile() const;

protected:
    ObjectRecord *r_;

private:
    void run_script() const;          // C0:249D
    void head(uint16_t direction, uint16_t right, uint16_t left, uint16_t runs_back) const;
    void wrap(uint16_t x_mask, uint16_t y_mask) const;

    uint16_t id_;
};
