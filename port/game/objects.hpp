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
    // Field offsets.
    static constexpr uint16_t State = 0x00;       // bit 15 = in use
    static constexpr uint16_t Flags = 0x04;
    static constexpr uint16_t X = 0x10;
    static constexpr uint16_t Y = 0x18;
    static constexpr uint16_t Kind = 0x7E;        // low byte: type code; bit 8 of the word: grabbable
    static constexpr uint16_t Cell = 0xA8;
    static constexpr uint16_t Anim = 0x50;        // animation number
    static constexpr uint16_t Status = 0x52;      // bit 5: can be caught by a magnet
    static constexpr uint16_t AiRoutine = 0x90;   // 24-bit pointer to the per-frame code
    // Motion: a position is a whole word and a 16-bit fraction; a speed likewise, a magnitude with
    // its sign in State (bit 0: x runs left, bit 1: y runs up). The x fields follow each other,
    // and the y fields the same way, so ObjMove can add them as 32-bit numbers.
    static constexpr uint16_t Timer = 0x0C;       // animation timer; $0FFF = the animation is over
    static constexpr uint16_t XFrac = 0x12;
    static constexpr uint16_t XSpeed = 0x14;
    static constexpr uint16_t XSpeedFrac = 0x16;
    static constexpr uint16_t YFrac = 0x1A;
    static constexpr uint16_t YSpeed = 0x1C;
    static constexpr uint16_t YSpeedFrac = 0x1E;
    static constexpr uint16_t AnimFlags = 0x68;   // bit 15: restart the animation; bit 1: dying; bit 0: hurt
    static constexpr uint16_t AnimNumber = 0x6A;  // animation number (an enemy's walking animation)
    // State bits: the speeds' signs.
    static constexpr uint16_t RunsLeft = 0x0001;
    static constexpr uint16_t RunsUp = 0x0002;
    static constexpr uint16_t Tile = 0xB4;        // tile code under the object (low byte)
    static constexpr uint16_t PreviousCell = 0x3A;
    static constexpr uint16_t SoftBlockOpened = 0xFB;   // byte: soft blocks under it count as floor

    explicit Object(uint16_t p) : p_(p) {}
    uint16_t ptr() const { return p_; }
    uint32_t base() const { return 0x7E0000u | p_; }
    wram::Ref<uint16_t> u16(uint16_t o) const { return wram::u16(base() + o); }
    wram::Ref<uint8_t> u8(uint16_t o) const { return wram::u8(base() + o); }

    // The first free slot of the 27 spawned-object slots ($7E8500 on), as C1:2EC4 finds it.
    static std::optional<Object> allocate();
    // The first free slot of the 28 slots from $7E8400 that effects and thrown things use
    // (C0:2F1B; the slots of allocate() are the last 27 of them).
    static std::optional<Object> spawn_slot();
    // C0:2F1B + C0:2196  Take a free slot and fill it from a 14-byte record in ROM: state, flags,
    // x, y, kind, palette, animation number. `tag` goes to +$0A (the caller's
    // object index). The record's animation starts (start_animation).
    static std::optional<Object> spawn_from(uint32_t record, uint16_t tag);
    // C0:2196  The same for a slot the caller has.
    void start_from(uint32_t record, uint16_t tag) const;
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
    void use_default_ai() const;
    // The per-frame code of this object (a 24-bit ROM address).
    void set_ai(uint32_t code) const;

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

private:
    void run_script() const;          // C0:249D
    void head(uint16_t direction, uint16_t right, uint16_t left, uint16_t runs_back) const;
    void wrap(uint16_t x_mask, uint16_t y_mask) const;

    uint16_t p_;
};

// The registers C0:BEA6 leaves for its asm callers: A = X = the cell, Y = the Cell offset, carry =
// the cell did not go back, no overflow, 16-bit accumulator. `before` is the cell it was on.
void leave_tile_update_registers(uint16_t before, uint16_t cell);
// The registers C1:9BFB leaves: A = the distance from the centre on the axis that decided it
// (x, then y), Y = that axis' position offset, N/Z from its compare with the tolerance, carry =
// near, V from the subtraction; X stays.
void leave_near_centre_registers(const Object &o, uint16_t tolerance);

// Hook-table adapters (game.c): C0:BEA6, C0:8D3A, C0:8D52 with the object in [$6A].
extern "C" void Object_TileUpdate(void);
extern "C" void Object_StopX(void);
extern "C" void Object_StopY(void);

// Hook adapter (game.c): C1:9BFB with the object in [$6A] and the tolerance in [$52]; carry set when
// it is near the middle of its cell.
extern "C" void Object_NearCellCentre(void);
extern "C" void Object_SnapToCell(void);
extern "C" void Object_StopOnCell(void);
