// Bosses (docs/enemies.md section 6-8). A boss is not an Object: it has a record of its own kind, and so has
// each thing it makes. In every frame the engine (boss_engine.hpp) runs what the record's `state` names.
#pragma once
#include <cstdint>

#include "boss_record.hpp"
#include "wram.hpp"

class Boss {
public:
    explicit Boss(uint16_t place) : r_(&g_state->boss.records[place]), place_(place) {}
    uint16_t place() const { return place_; }
    BossRecord *operator->() const { return r_; }

    // A member function of a kind of boss as what a record does: state<&SunBoss::walk>.
    template <auto what> static const BossRecord::State state;
    bool does(BossRecord::State what) const { return r_->state == what; }

    bool faces_left() const { return r_->facing & boss_facing::Left; }
    void turn_around() const { r_->facing ^= boss_facing::Left; }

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
    bool box_has_player(uint32_t box) const;
    // C:DF53  The way to the player in sixteenths of the circle, and C:DED6 the heading (+$2F) a step towards it.
    uint8_t direction_to_player() const;
    void turn_towards(uint8_t direction) const;
    // C:A538  Contact with the player: touching sets
    // `boss.touches_player` (the player dies).
    void touch_player(uint32_t box) const;

    // A record the boss makes beside itself (a spark, an explosion), where it is itself: it does `state` and runs
    // after all of the same `priority`. When every record is taken it is one that nothing comes of.
    static constexpr uint8_t kDefaultPriority = 0x80;
    BossRecord &insert_child(BossRecord::State state, uint8_t priority) const;
    BossRecord &spawn_child(BossRecord::State state) const { return insert_child(state, kDefaultPriority); }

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
    // What a hurt tick did: nothing, counted a flash down, or started one (the body was hit).
    enum class Hurt : uint8_t { None, Flashing, Struck };
    // C:A6E9  Counts the flash down (the boss loses a hit point when it ends) or, when the body
    // was hit, starts one.
    Hurt hurt_tick(HurtFlash flash) const;
    // C:A5BC  The same for the final boss: an explosion follows it when it has lost a part.
    void hurt_tick_splitting(HurtFlash flash) const;

    // C:A266  Looks at the map under each of the points (x, y offsets from the body, ended by
    // $8000): a flame on one hurts the boss, and a lit bomb is eaten.
    void sense_flames(uint32_t points) const;
    // One point of the list (offsets from the body).
    void sense_flame_at(uint16_t dx, uint16_t dy) const;
    // C:96D9  A bomb that has been thrown into `box` hurts the boss (and is gone).
    void sense_thrown_bombs(uint32_t box) const;
    // Whether a point is in a box.
    bool inside(uint32_t box, uint16_t px, uint16_t py) const;

protected:
    bool player_in_box(uint32_t box) const;
    // The sprite layer and sheet the record's animation draws on.
    void set_sprites(uint8_t layer, uint8_t sheet) const;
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
    void begin_dying(uint32_t explosion_area, uint16_t frames) const;
    // While it dies the body stays at its rest position; `blink_below` frames before the end it
    // starts to blink off screen, a sound goes at that moment.
    void dying_blink(uint16_t blink_below) const;
    // The countdown is over: the score, the white-out, the screen is cleared, the body gone.
    void vanish(const DeathFlashLook &look, uint16_t fade_frames) const;
    // The fade-out is over: the stage ends.
    void end_stage() const;
    // C:E2F3  The animated picture in the scene buffer: `script` (records of a map and its frames)
    // is played through `words`. The step and the frames left of it are in the record.
    void animate_scene(uint32_t script, uint32_t words) const;
    void enter(BossRecord::State state) const { r_->state = state; }
    // For a while it does something else (it is hurt), then it goes on.
    void save_state() const { r_->interrupted = r_->state; }
    void restore_state() const { r_->state = r_->interrupted; }
    void start_animation(uint32_t script) const;
    bool plays(uint32_t script) const { return r_->script == script; }

    BossRecord *r_;

private:
    template <auto what> static void run(uint16_t place) { run_member(what, place); }
    template <class B> static void run_member(void (B::*what)() const, uint16_t place) { (B(place).*what)(); }

    void flash_palette(HurtFlash flash) const;
    void eat_bomb(uint16_t cell, uint16_t tile) const;

    uint16_t place_;
};

template <auto what> constexpr BossRecord::State Boss::state = &Boss::run<what>;
