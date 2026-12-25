// Thrown bombs (docs/restructure-plan.md): the bomb that flies through the air when a player
// throws it, when a hurt player dies and drops it, and when a belt carries it away.
//
// A thrown bomb is an object of the 28 effect slots ($7E8400 on) that starts from the record at
// C2:0151, holds the bomb it stands for in +$40 and follows a path from a ROM table. Replaces
// the asm routines C0:2CAF (the throw), C0:A743 (a dying player's bomb), C0:DF87 (a bomb on a
// belt) and the landing searches C0:2DCF-2ECD and C1:2015-210B.
#pragma once
#include <cstdint>
#include <optional>

#include "objects.hpp"

namespace bombs { class Bomb; }

namespace thrown {

// The tile under the bomb that moved last (one that lands in a flame goes off at once).
constexpr uint32_t kTileUnderMovingBomb = 0x7E5C7E;

// The directions a bomb flies in (the same codes as the thrower's facing, +$5E).
enum Direction : uint16_t { Right = 2, Left = 4, Down = 8, Up = 0x10 };

class Thrown : public Object {
public:
    // Field offsets (on top of Object's); the thrower has the same facing and bomb kind.
    static constexpr uint16_t Mode = 0x02;
    static constexpr uint16_t Owner = 0x06;
    static constexpr uint16_t Timer = 0x08;
    static constexpr uint16_t DebrisCode = 0x4A;  // (debris only)
    static constexpr uint16_t Bomb = 0x40;        // the bomb it stands for
    static constexpr uint16_t BombKind = 0x42;    // byte: the bomb's animation set
    static constexpr uint16_t Path = 0x43;        // 24-bit pointer to the flight path (ROM)
    static constexpr uint16_t Distance = 0x48;    // cells the throw covers
    static constexpr uint16_t Facing = 0x5E;      // a Direction
    static constexpr uint16_t Sprite = 0x6A;

    explicit Thrown(Object o) : Object(o) {}

    // Kicked, and still on its way.
    bool slides() const;
    // C0:8BDA  It comes to rest: the bomb it stands for lies on its cell again, and the object is gone.
    void land() const;

    // moving_bomb.cpp: what it does in a frame.
    //
    // C0:8974  It flies, rolls or rides a belt while its fuse burns, until it lies on a cell again.
    void update() const;
    // C0:93F6  An item that flies, until it lies on a cell.
    void update_debris() const;
    // C0:94B4  A pushed block that slides on, until something stops it.
    void slide_block() const;
    // C0:8D6A  It comes down on players: they are knocked down, or it bounces off the bomb they hold up.
    // Whether it hit one.
    bool hits_players() const;
    // C1:2F6C  Moved on to the next cell with floor, the way it goes.
    void skip_missing_floor() const;
    // C0:9231  An item `loser` loses flies off; the `count`th at once takes that random word of the frame.
    static std::optional<Thrown> item_from(Object loser, uint16_t picture, uint16_t count);

    // C0:2CAF (second half)  `thrower` throws its bomb: it starts at the thrower's position and
    // flies the way the thrower faces, as far as the first player (battle) or object (stage) in
    // the way, three cells if there is none. `tag` is the caller's object index.
    static std::optional<Thrown> throw_from(Object thrower, uint16_t tag);
    // C0:A743  A dying player's bomb flies off one cell, in a direction taken from the frame's
    // random number.
    static std::optional<Thrown> scatter_from(Object dying, uint16_t tag);
    // C0:DF87  A bomb on a belt cell leaves its cell as a thrown bomb that slides away; the bomb
    // itself is frozen meanwhile.
    static std::optional<Thrown> slide_from(bombs::Bomb on_belt, uint16_t tag);
    // C0:EE71  A dissolving block on `cell` (graphics index `gfx`) breaks up: its debris flies
    // off in the next direction of the effect's rolling counter and the cell is restored.
    static std::optional<Thrown> debris_of(uint16_t cell, uint16_t gfx, uint16_t tag);

    // C0:DBA0  The floor under a bomb changes: it flies off one cell in the next direction of the
    // rolling counter; the bomb itself is frozen meanwhile.
    static std::optional<Thrown> bounce_off(bombs::Bomb bomb, uint16_t tag);
    // C0:AFAF (second half)  `kicker` kicks the bomb: it rolls off in `direction`, `step` from cell to cell;
    // the bomb itself is frozen meanwhile.
    static std::optional<Thrown> roll_from(bombs::Bomb bomb, Object kicker, uint16_t direction, uint16_t step, uint16_t tag);
    // C0:6482  Kicked while it rides a belt: from `cell` it rolls off in `direction` instead.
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

// Hook-table adapter (game.c): C0:A743 with the dying player in [$6A].
extern "C" void Thrown_Scatter(void);
// C0:8974, C0:93F6 and C1:2F6C with the object in [$6A].
extern "C" void Thrown_Update(void);
extern "C" void Thrown_UpdateDebris(void);
extern "C" void Thrown_SkipMissingFloor(void);
// C0:EE71 with the cell in $7E5C0E, its graphics index in $7E5C10 and the caller's object index in $1C.
extern "C" void Thrown_Debris(void);
