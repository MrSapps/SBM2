// Bosses (docs/enemies.md section 6-8): the AI of the bank $CC bosses. A boss is a 64-byte
// record in $001000-$0017FF (not an Object: its own layout, run by BossEngineTick through the
// code pointer in the record's first three bytes); every frame the record's current state runs.
// The states of one boss are the named phases of its class; the pointer holds the address of the
// ROM routine each phase replaces, so the hook table maps that address to the phase.
#pragma once
#include <cstdint>

#include "wram.hpp"

// One boss record: the fields every boss uses. Fields are accessors; the offsets stay private.
class Boss {
public:
    explicit Boss(uint16_t record) : rec_(record) {}
    uint16_t record() const { return rec_; }

    wram::Ref<uint16_t> x() const { return u16(0x11); }
    wram::Ref<uint16_t> y() const { return u16(0x14); }
    wram::Ref<uint16_t> hit_points() const { return u16(0x20); }
    // Set by the flame / thrown bomb checks (BossFlameSense, BossBombObjHit) when it was hit.
    wram::Ref<uint16_t> hit() const { return u16(0x24); }
    // Frames of the hurt flash left (BossHurtTick2 counts it down).
    wram::Ref<uint16_t> hurt_timer() const { return u16(0x26); }
    // Where the body stood when it started to die.
    wram::Ref<uint16_t> rest_x() const { return u16(0x1A); }
    bool faces_left() const { return u8(0x0F) & 0x80; }
    void turn_around() const { u8(0x0F) ^= 0x80; }

    // C:E73D  Move along the facing by `speed` (8.8 fixed point, 24-bit position at +$10).
    void move_along_facing(uint16_t speed) const;
    // C:E74E  Move right by the signed `speed` (the same fixed point).
    void move_horizontally(uint16_t speed) const;
    // C:E787  Move down by the signed `speed` (the same fixed point, at +$13).
    void move_vertically(uint16_t speed) const;
    // C:E3A1  The draw offsets of the sprites round the body: the scroll registers in $7E5EF9 /
    // $7E5EFF are set to (anchor - position).
    void anchor_sprites(uint16_t anchor_x = 0x30, uint16_t anchor_y = 0x30) const;
    // C:A573  The player's position is inside `box` (4 words x1, x2, y1, y2 relative to the body,
    // offset by $1000) around the body.
    bool box_has_player(uint16_t box) const;
    // C:DF53  The way to the player in sixteenths of the circle, and C:DED6 the heading (+$2F) a step towards it.
    uint8_t direction_to_player() const;
    void turn_towards(uint8_t direction) const;
    // C:A538  Contact with the player: every other frame a marker child is spawned; touching sets
    // BossTouchP1 (the player dies). Returns the box it tested (a marker frame tests another).
    uint32_t touch_player(uint32_t box) const;

    // A record the boss makes beside itself (a spark, an explosion, a marker): C:E655 takes the
    // first free record, gives it the code `state`, the boss's position and `priority` (the order
    // the engine runs the records in) and links it into the list. When all 32 records are taken
    // the child is the (nonexistent) record past the last; the original then scribbles on the
    // memory there and so does this. `next` is the record the child was linked in front of.
    struct Child {
        uint16_t record;
        uint16_t next;
        bool made() const { return record != kNoRecord; }
    };
    static constexpr uint16_t kNoRecord = 0x1800;
    static constexpr uint16_t kNoNext = 1;            // (no record is at an odd place)
    static constexpr uint8_t kDefaultPriority = 0x80;
    Child insert_child(uint32_t state, uint8_t priority) const;
    Child spawn_child(uint32_t state) const { return insert_child(state, kDefaultPriority); }

    // C:9C62  The boss is beaten: P1 keeps its hearts and is invulnerable until the stage ends.
    void defeated() const;
    // C:9C76  The player dies while the boss has no hit points left: it keeps one, so that the
    // stage is not won by a boss that dies together with the player.
    void keep_alive_while_player_dies() const;

    // The hurt flash is a palette script (records of a destination and a source, 16 colours each,
    // ended by a zero word). `by_hit_points` is a table of 4-byte entries (hit points, script
    // pointer) from which the flash picks the script of the first entry that has at least as
    // many hit points as the boss; `repeat` is the script run on the frame after.
    struct HurtFlash {
        uint32_t by_hit_points;
        uint32_t repeat;
    };
    // What a hurt tick did: nothing, counted a flash down, started one (the body was hit), or
    // started one and made the child that carries the fight on (`SplitLost`: the list was full).
    enum class Hurt : uint8_t { None, Flashing, Struck, Split, SplitLost };
    // C:A6E9  Counts the flash down (the boss loses a hit point when it ends) or, when the body
    // was hit, starts one.
    Hurt hurt_tick(HurtFlash flash) const;
    // C:A5BC  The same for the bosses that change at some hit points (a child carries on).
    Hurt hurt_tick_splitting(HurtFlash flash) const;

    // C:A266  Looks at the map under each of the points (x, y offsets from the body, ended by
    // $8000): a flame on one hurts the boss, and a lit bomb is eaten.
    bool sense_flames(uint32_t points) const;   // true when the last point ate a lit bomb
    // One point of the list (offsets from the body). True when it ate a lit bomb.
    bool sense_flame_at(uint16_t dx, uint16_t dy) const;
    // C:96D9  A bomb that has been thrown into `box` hurts the boss (and is gone).
    uint16_t sense_thrown_bombs(uint32_t box) const;   // the object that was hit, or 0
    // What became of one object of the list that function walks (a pointer into $7E).
    enum class Thrown : uint8_t { NotABomb, NotFlying, LeftOfBox, RightOfBox, AboveBox, BelowBox, Hit };
    Thrown sense_thrown_bomb(uint16_t object, uint32_t box) const;
    // Which edge of a box a point is outside of (tested in this order), or inside it.
    enum class BoxTest : uint8_t { LeftOf, RightOf, Above, Below, Inside };
    BoxTest test_box(uint32_t box, uint16_t px, uint16_t py) const;

protected:
    bool player_in_box(uint32_t box) const;
    // The sprite layer and sheet the record's animation draws on.
    void set_sprites(uint8_t layer, uint8_t sheet) const;
    // C:E49E  Start an animation script (bank $CA unless said).
    void start_animation(uint16_t script, uint8_t bank = 0xCA) const;
    // C:E4BE  Draw the current animation frame; true when the animation has run out.
    bool draw() const;
    // C:DCA5  The same, behind the player when the record stands above it.
    bool draw_around_player() const;
    // C:E70A  The record is done: out of the list.
    void remove() const;
    // C:9F44  Take the position of the boss controller (the first record, the body).
    void follow_controller() const;
    // The death every boss shares. `explosion_area` is the table the blasts of the dying body
    // are scattered by (see Explosion); the body stays where it died ($1A), the player is frozen.
    void begin_dying(uint16_t explosion_area, uint16_t frames) const;
    // While it dies the body stays at its rest position; `blink_below` frames before the end it
    // starts to blink off screen, a sound goes at that moment.
    void dying_blink(uint16_t blink_below) const;
    // The countdown is over: the score, the white-out child, the screen is cleared, the body gone.
    void vanish(uint16_t flash_child, uint16_t fade_frames) const;
    // The fade-out is over: the stage ends.
    void end_stage() const;
    // C:E2F3  The animated picture in the scene buffer: `script` (records of a map and its frames)
    // is played through `words`. The step and the frames left of it are in the record.
    void animate_scene(uint32_t script, uint32_t words) const;
    wram::Ref<uint16_t> scene_step() const { return u16(0x16); }
    wram::Ref<uint16_t> scene_delay() const { return u16(0x18); }
    wram::Ref<uint16_t> countdown() const { return u16(0x3A); }
    wram::Ref<uint16_t> u16(uint16_t o) const { return wram::u16(uint32_t(rec_) + o); }
    wram::Ref<uint8_t> u8(uint16_t o) const { return wram::u8(uint32_t(rec_) + o); }
    // The state routine the record runs next frame: a 24-bit ROM pointer in +0..+2, and the one
    // a hurt phase goes back to in +3..+5.
    uint16_t state_address() const { return u16(0); }
    void set_state_address(uint16_t a) const;
    void save_state() const;
    void restore_state() const;

private:
    void move_axis(uint8_t fraction_at, int16_t step) const;
    void flash_palette(HurtFlash flash) const;
    bool eat_bomb(uint16_t cell, uint16_t tile) const;

    uint16_t rec_;
};
