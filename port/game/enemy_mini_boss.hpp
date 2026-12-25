// The mini-bosses ($A4-$A8). While the stage's intro runs ($7E5E48 on) the boss walks out of the
// gate; a lifter ($A4 / $A6, enemy_lifter.cpp) picks up a bomb it stands on and throws it at the
// player, a juggler ($A5 / $A7 / $A8, enemy_juggler.cpp) plays with the bombs of the list; both hunt
// the player (enemy_hunt.hpp) or walk about at random.
#pragma once
#include <optional>

#include "enemies.hpp"

namespace enemy {

enum class MiniBossKind {
    Lifter,                             // $A4 / $A6 (C1:6B90)
    Juggler,                            // $A5 / $A7 / $A8 (C1:6D3C)
};

class MiniBoss : public Enemy {
public:
    MiniBoss(uint16_t p, MiniBossKind kind) : Enemy(p), kind_(kind) {}
    // C1:6B90 / 6D3C  The frame: the intro, else the flame check and the tick, the bombs (lifted
    // or played with), the linger mark, the border look; then (not carrying, not hurt) the hunt
    // while it runs, else the random walk.
    void update() const;
    // C1:67FD  While the stage's intro runs: the tile update, the flash tick and the walk in.
    // True: the intro runs.
    bool intro_tick() const;
    // C1:6813  The intro's walk out of the gate, once the gate's cell is open: along the gate's
    // column until the cell towards the middle is open, along the row to the middle, then up to
    // a tile of code 9, where the intro ends.
    void walk_in() const;
    // C1:6AEC  Its first frame: it and the first player stop flashing, it stands on its cell's
    // centre and notes the quarter of the screen it starts in.
    void start_walk_in() const;
    // C1:6CDE  Count the frames on one cell; after $C0 the cell is marked as in a blast (one mark
    // at a time, gone when it moves on).
    void linger() const;
    // C1:6BF4  Look 6 px right, left, up and down for the border tile $C6 (C1:6CBE / 6C9E / 6C5E /
    // 6C7E); on it: stop on the cell's centre, its hunt fields and the 19 words at [$97]+$BA cleared.
    void look_for_border() const;

    // The lifter.
    // C1:6D96  Carrying, the throw goes on; else on a bomb tile it lifts the first bomb of the
    // list on its cell (with 2 fuse ticks or more, liftable, not exploding or frozen).
    void lift_contact() const;
    // C1:6E46  A carrier with a bomb in its hands: once the lift's animation is over it throws;
    // once the throw's is over it walks again, empty-handed.
    void throw_tick() const;
    // C1:6E0E  The throw's animation is over: the walking animation, nothing carried.
    void finish_throw() const;
    // C1:6E72  Look for the player along the row and the column (right, left, up, down; the
    // stage's border stops a look) and throw that way; none: the way it faces, 3 cells.
    void aim_throw() const;
    // C1:7011  Throw what it carries `distance` cells towards `heading`: a new object (type $F1)
    // one row up, on the path of the throw.
    void throw_carried(uint16_t heading, uint16_t distance) const;
    // C1:715A  Pick up the bomb it stands on: on its cell's centre, the lift's animation by its
    // heading; the bomb is held (frozen) and its cell and blast marks cleared.
    void pick_up(uint16_t bomb) const;

    // The juggler.
    // C1:71FA  Each bomb of the special thrower that is not going off or held: play_bomb().
    void play_bombs() const;
    // C1:722A  By the world: kick it (world 1), make it walk (world 3, C1:724E) or set it off
    // (world 4).
    void play_bomb(uint16_t bomb) const;
    // C1:7372  World 1: with the player in line within 10 cells and the bomb's next cell that way
    // free, it slides that way (C1:7473).
    void kick_bomb(uint16_t bomb) const;
    // C1:75E3  World 4: unless the bomb lies on the boss's cell, the first spawned object in the
    // bomb's reach spares it; the player in its reach sets it off.
    void detonate_bomb(uint16_t bomb) const;
    // C1:724E / 7473 (the head)  A bomb with 3 fuse ticks or more becomes a new object on its
    // cell's centre; the bomb is held, its cell restored. None: the fuse is low or no slot is free.
    std::optional<Object> bomb_object(uint16_t bomb) const;
    // C1:755F  The object slides `heading` at 2 px a frame.
    static void slide(const Object &o, Heading heading);
    // C1:724E / 7473 (the tail)  The object takes the boss's palette, frame count and per-frame
    // code, and the kind `kind`; the bomb's blast marks are cleared.
    void finish_bomb_object(const Object &o, uint16_t bomb, uint16_t kind) const;

private:
    MiniBossKind kind_;
};

}  // namespace enemy
