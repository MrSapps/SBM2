// Thrown bombs (docs/restructure-plan.md): the bomb that flies through the air when a player
// throws it, when a hurt player dies and drops it, and when a belt carries it away.
//
// A thrown bomb is an object of the 28 effect slots that starts from a record of the data,
// holds the bomb it stands for in `bomb` and follows a path from a table of the data.
#pragma once
#include <cstdint>
#include <optional>

#include "objects.hpp"

namespace bombs { class Bomb; }

namespace thrown {

// The tile under the bomb that moved last (one that lands in a flame goes off at once).

// The directions a bomb flies in (the same codes as the thrower's `facing`).
enum Direction : uint16_t { Right = 2, Left = 4, Down = 8, Up = 0x10 };

class Thrown : public Object {
public:
    explicit Thrown(Object o) : Object(o) {}

    // Kicked, and still on its way.
    bool slides() const;
    // It comes to rest: the bomb it stands for lies on its cell again, and the object is gone.
    void land() const;

    // moving_bomb.cpp: what it does in a frame.
    //
    // It flies, rolls or rides a belt while its fuse burns, until it lies on a cell again.
    void update() const;
    // An item that flies, until it lies on a cell.
    void update_debris() const;
    // A pushed block that slides on, until something stops it.
    void slide_block() const;
    // It comes down on players: they are knocked down, or it bounces off the bomb they hold up.
    // Whether it hit one.
    bool hits_players() const;
    // Moved on to the next cell with floor, the way it goes.
    void skip_missing_floor() const;
    // An item `loser` loses flies off; the `count`th at once takes that random word of the frame.
    static std::optional<Thrown> item_from(Object loser, uint16_t picture, uint16_t count);

    // `thrower` throws its bomb: it starts at the thrower's position and
    // flies the way the thrower faces, as far as the first player (battle) or object (stage) in
    // the way, three cells if there is none. `tag` is the caller's object index.
    static std::optional<Thrown> throw_from(Object thrower);
    // A dying player's bomb flies off one cell, in a direction taken from the frame's
    // random number.
    static std::optional<Thrown> scatter_from(Object dying);
    // A bomb on a belt cell leaves its cell as a thrown bomb that slides away; the bomb
    // itself is frozen meanwhile.
    static std::optional<Thrown> slide_from(bombs::Bomb on_belt);
    // A dissolving block on `cell` (graphics index `gfx`) breaks up: its debris flies
    // off in the next direction of the effect's rolling counter and the cell is restored.
    static std::optional<Thrown> debris_of(uint16_t cell, uint16_t gfx);

    // The floor under a bomb changes: it flies off one cell in the next direction of the
    // rolling counter; the bomb itself is frozen meanwhile.
    static std::optional<Thrown> bounce_off(bombs::Bomb bomb);
    // `kicker` kicks the bomb: it rolls off in `direction`, `step` from cell to cell;
    // the bomb itself is frozen meanwhile.
    static std::optional<Thrown> roll_from(bombs::Bomb bomb, Object kicker, uint16_t direction, uint16_t step);
    // Kicked while it rides a belt: from `cell` it rolls off in `direction` instead.
    void roll_off_belt(uint16_t cell, uint16_t direction) const;
    bool rides_belt() const;
    // It starts on `cell` and moves off that way (a kicked bomb, a pushed block).
    void roll_off(Object pusher, uint16_t cell, uint16_t direction, uint16_t step) const;

private:
    static uint16_t spin(uint16_t direction);     // the animation of an item that flies that way
    // A new item stands still, but keeps the fraction of the y speed its slot's last object had (the original
    // clears the whole pixels twice instead).
    void stop_new() const;
    void set_path(uint32_t path) const;
    bool follow_path() const;
    void fall() const;
    bool goes_off() const;
    void clear_item() const;
    void settle_block() const;
    void burn_fuse() const;
    bool somebody_ahead(uint16_t to) const;
    void mind_the_way() const;
    bool stopped_at_belts_end(uint16_t to) const;
    void be_pulled() const;
    void ride_belt() const;
    bool someone_heads_for(uint16_t cell) const;
    bool way_is_clear(uint16_t next) const;
    void turn_back() const;
    void hop_over() const;
    void follow_arrow() const;
    void roll_towards(Direction direction) const;
    void roll() const;
    void turn_at_wall() const;
    void fall_into_pit() const;
    void hop_on() const;
    void face_anywhere() const;
    void bounce() const;
    void jump_again() const;
    void bounce_off_player(Object who) const;
    bool hits_enemy() const;
    bool belt_is_taken() const;
    bool cell_is_taken() const;
    void come_down() const;
    void fly() const;
    void pull_lever() const;
    void start_over(Object thrower);
    void aim(uint16_t direction, uint16_t distance);
    void fly(uint16_t direction, uint16_t distance);
};

}  // namespace thrown
