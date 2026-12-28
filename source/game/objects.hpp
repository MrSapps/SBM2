// Game objects: the records of the players, enemies, carried things and effects in
// the object table.
#pragma once
#include <cstdint>
#include <optional>

#include "state.hpp"

// The directions held or headed for (`heading`, `pad`, Object::heading).
namespace heading {
constexpr uint16_t Right = 0x0100, Left = 0x0200, Down = 0x0400, Up = 0x0800, Any = 0x0F00;
}

class Object {
public:
    // Bits of `state`: the slot is in use; which way it runs, all that says how it moves.
    static constexpr uint16_t Live = 0x8000;
    static constexpr uint16_t RunsLeft = 0x0001, RunsUp = 0x0002, Runs = RunsLeft | RunsUp;
    static constexpr uint16_t Motion = 0x000F;
    // ... of `animation_flags`: the animation was started.
    static constexpr uint16_t AnimationRuns = 0x8000;

    explicit Object(uint16_t id) : r_(&g_state->objects.record(id)), id_(id) {}
    uint16_t ptr() const { return id_; }
    ObjectRecord *operator->() const { return r_; }
    ObjectRecord &operator*() const { return *r_; }
    uint16_t &operator->*(ObjectRecord::Word field) const { return r_->*field; }
    uint8_t &operator->*(ObjectRecord::Byte field) const { return r_->*field; }

    // The first free slot of the 27 spawned-object slots, the last of the object table.
    static std::optional<Object> allocate();
    // The first free slot of the 28 slots that effects and thrown things use
    // (the slots of allocate() are the last 27 of them).
    static std::optional<Object> spawn_slot();
    // Take a free slot and fill it from a 14-byte record in the data: state, flags,
    // x, y, kind, palette, animation number. The record's animation starts (start_animation).
    static std::optional<Object> spawn_from(uint32_t record);
    // The same for a slot the caller has.
    void start_from(uint32_t record) const;
    // Start the animation `animation` names: the frame pointer for the animation
    // set in `animation_set` (the next set when `pad` has a direction bit) goes to `script`.
    void start_animation() const;

    // object_motion.cpp: what every object does in a frame.
    //
    // The speeds are added to the position.
    void move() const;
    // An object that stands on the map goes with it when the stage scrolls.
    void drift() const;
    // After a hit: it blinks between its own palette and white until the time is up.
    void flash() const;
    // The position wraps round the stage; an object that leaves the screen is hidden or, when
    // it is not to be kept, gone.
    void wrap() const;
    // The same on a screen that does not scroll.
    void wrap_on_screen() const;
    // Where it is heading: the direction it moves in, or the one held (Heading bits).
    uint16_t heading() const;
    // The graphics cell and the cell under it, the tile on that.
    void update_cell() const;

    // The animation of a player, which follows the direction held.
    //
    // Notes a new direction, and which way the speeds run.
    void track_direction() const;
    // Starts the animation of a new direction, or of standing still.
    void choose_animation() const;
    // A frame of the animation.
    void animate() const;

    // The animation of an enemy or an effect: AnimNumber in its own list (`animations` + 3 * Anim).
    //
    // Starts it when AnimFlags ask for that.
    void restart_own_animation() const;
    // A frame of it; a finished walking animation starts again.
    void animate_own() const;

    // Zero the record.
    void clear() const;
    // Idle defaults: no speed, no timers, the default per-frame code.
    void init_fields() const;
    // The per-frame code every fresh object starts with.
    void use_default_animation() const;
    // The per-frame code of this object (a 24-bit address in the data).
    void set_animation(uint32_t script) const;

    // Stop dead along one axis: the speed and the speed's acceleration words (`x_acceleration`,
    // `y_acceleration` and their fractions, which also serve as a second speed pair) go to zero.
    void stop_x() const;
    void stop_y() const;
    // Add the acceleration (`x_acceleration` and `y_acceleration`, with their fractions) to the speed; State bits 2 / 3
    // say it brakes: a speed that would turn negative stops, turns round and speeds up from there.
    void accelerate() const;
    // State bits 6 / 7: at its limit (`x_limit`, `y_limit`) the x / y speed starts braking.
    void limit_speed() const;
    // Both fractions of the position go to zero.
    void clear_fractions() const;
    // Stop on the middle of the cell it stands in: position = cell centre, no speed.
    void stop_at_cell_centre() const;
    // Within `tolerance` pixels of the middle of its cell, in both axes.
    bool near_cell_centre(uint16_t tolerance) const;
    // Work out the cell the object's position lies in and the tile on it; the cell it
    // was on before is kept in PreviousCell. Returns the cell.
    uint16_t update_tile() const;

protected:
    ObjectRecord *r_;

private:
    void run_script() const;
    void head(uint16_t direction, uint16_t right, uint16_t left, uint16_t runs_back) const;
    void wrap(uint16_t x_mask, uint16_t y_mask) const;

    uint16_t id_;
};
