// The 2-8 boss: a head that travels and throws bombs out of its mouth; the bombs, their markers and puffs, its face.
#pragma once
#include <cstdint>

#include "boss.hpp"
#include "boss_shared.hpp"

// The 2-8 boss: a head that floats between spots on the screen and, every time it settles, lets
// its mouth play a picture animation in which it throws bombs to the four sides. The bombs rise
// out of sight and come down again beside the player, ready to go off.
class BombDropper : public Boss {
public:
    using Boss::Boss;

    // C:A9EE  The fight starts: like the sun's, the setup spans frames while the tile blocks
    // go to the video memory.
    static constexpr unsigned kTileBlocks = 6;
    void prepare() const;
    static boss_shared::TileBlock tile_block(unsigned i);
    void begin() const;

    void intro() const;             // flickers in while the player is frozen
    void travel() const;            // floats towards the next spot
    void drop() const;              // the mouth animation; throws a bomb at four of its frames
    void hurt() const;              // the hurt flash
    void dying() const;             // blinks and throws blasts
    void fading() const;            // gone: waits for the stage to end

private:
    // Velocity (8.8 pixels per frame), frames left of the move, the mouth animation (step and
    // frames left of it).

    void pick_spot() const;
    bool checks() const;
    void animate_mouth() const;
    void throw_bomb() const;
};

// A bomb the head throws: rises off the screen, waits there, comes down on a cell round the
// player (a marker shows where) and goes off at once.
class DroppedBomb : public Boss {
public:
    using Boss::Boss;
    void launch() const;
    void rise() const;
    void climb() const;
    void wait() const;
    void fall() const;

private:
    // The wait before it comes down and the cell it picks (index into the offsets round the
    // player), both given by the head.
    void pick_cell() const;
    void land() const;
};

// The marker where a dropped bomb will land, blinking until it has.
class DropMarker : public Boss {
public:
    using Boss::Boss;
    void appear() const;
    void blink() const;
};

// The puff where a bomb is thrown from.
class LaunchPuff : public Boss {
public:
    using Boss::Boss;
    void appear() const;
    void burn() const;
};

// The part of the head's picture that follows the controller.
class DropperFace : public Boss {
public:
    using Boss::Boss;
    void appear() const;
    void follow() const;
};
