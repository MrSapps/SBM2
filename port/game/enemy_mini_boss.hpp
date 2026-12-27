// The mini-bosses (0xA4-0xA8). While the stage's intro runs the boss walks out of the
// gate; a lifter (0xA4 / 0xA6, enemy_lifter.cpp) picks up a bomb it stands on and throws it at the
// player, a juggler (0xA5 / 0xA7 / 0xA8, enemy_juggler.cpp) plays with the bombs of the list; both hunt
// the player (enemy_hunt.hpp) or walk about at random.
#pragma once
#include <optional>

#include "enemies.hpp"

namespace enemy {

enum class MiniBossKind {
    Lifter,                             // 0xA4 / 0xA6
    Juggler,                            // 0xA5 / 0xA7 / 0xA8
};

class MiniBoss : public Enemy {
public:
    MiniBoss(uint16_t p, MiniBossKind kind) : Enemy(p), kind_(kind) {}
    // The frame: the intro, else the flame check and the tick, the bombs (lifted
    // or played with), the linger mark, the border look; then (not carrying, not hurt) the hunt
    // while it runs, else the random walk.
    void update() const;
    // While the stage's intro runs: the tile update, the flash tick and the walk in.
    // True: the intro runs.
    bool intro_tick() const;
    // The intro's walk out of the gate, once the gate's cell is open: along the gate's
    // column until the cell towards the middle is open, along the row to the middle, then up to
    // a tile of code 9, where the intro ends.
    void walk_in() const;
    // Its first frame: it and the first player stop flashing, it stands on its cell's
    // centre and notes the quarter of the screen it starts in.
    void start_walk_in() const;
    // Count the frames on one cell; after 0xC0 the cell is marked as in a blast (one mark
    // at a time, gone when it moves on).
    void linger() const;
    // Look 6 px right, left, up and down for the border tile 0xC6; on it: stop on the cell's
    // centre, its hunt fields and its own fields (19 words) cleared.
    void look_for_border() const;

    // The lifter.
    // Carrying, the throw goes on; else on a bomb tile it lifts the first bomb of the
    // list on its cell (with 2 fuse ticks or more, liftable, not exploding or frozen).
    void lift_contact() const;
    // A carrier with a bomb in its hands: once the lift's animation is over it throws;
    // once the throw's is over it walks again, empty-handed.
    void throw_tick() const;
    // The throw's animation is over: the walking animation, nothing carried.
    void finish_throw() const;
    // Look for the player along the row and the column (right, left, up, down; the
    // stage's border stops a look) and throw that way; none: the way it faces, 3 cells.
    void aim_throw() const;
    // Throw what it carries `distance` cells towards `heading`: a new object (a thrown bomb)
    // one row up, on the path of the throw.
    void throw_carried(uint16_t heading, uint16_t distance) const;
    // Pick up the bomb it stands on: on its cell's centre, the lift's animation by its
    // heading; the bomb is held (frozen) and its cell and blast marks cleared.
    void pick_up(uint16_t bomb) const;

    // The juggler.
    // Each bomb of the special thrower that is not going off or held: play_bomb().
    void play_bombs() const;
    // By the world: kick it (world 1), make it walk (world 3) or set it off
    // (world 4).
    void play_bomb(uint16_t bomb) const;
    // World 1: with the player in line within 10 cells and the bomb's next cell that way
    // free, it slides that way.
    void kick_bomb(uint16_t bomb) const;
    // World 4: unless the bomb lies on the boss's cell, the first spawned object in the
    // bomb's reach spares it; the player in its reach sets it off.
    void detonate_bomb(uint16_t bomb) const;
    // The first part: a bomb with 3 fuse ticks or more becomes a new object on its
    // cell's centre; the bomb is held, its cell restored. None: the fuse is low or no slot is free.
    std::optional<Object> bomb_object(uint16_t bomb) const;
    // The object slides `heading` at 2 px a frame.
    static void slide(const Object &o, Heading heading);
    // The second part: the object takes the boss's palette, frame count and per-frame
    // code, and the kind `kind`; the bomb's blast marks are cleared.
    void finish_bomb_object(const Object &o, uint16_t bomb, uint16_t kind) const;

private:
    MiniBossKind kind_;
};

}  // namespace enemy
