// The puller ($8C): chases; a player it sees within 4 cells in line is held and pulled towards it. One
// puller at a time holds the player ($7E5D9A / $7E5D9C).
#pragma once
#include "enemies.hpp"

namespace enemy {

class Puller : public Enemy {
public:
    using Enemy::Enemy;
    // C1:844F  The frame: the pull, the hurt check, then the chase (from its second frame on).
    void update() const;
    // C1:84B0  The pull's part of the frame. True: it holds the player (or just took it): nothing more.
    bool pull_tick() const;
    // C1:8520  Look for the player (4 cells, not through walls) from the centre of its cell. True:
    // it took hold.
    bool look_to_pull() const;
    // C1:84F7  Hold on while the player stays in sight, for $140 frames at most. False: it gave up.
    bool keep_pulling() const;
    // C1:8559  Take hold of the player unless another puller has it (then give up). True: it did.
    bool claim_player(uint16_t towards) const;
    // C1:85D5  Stop on the cell's centre, take hold of the player, the pull animation.
    void start_pulling(uint16_t towards) const;
    // C1:861F  Pull the player towards a puller that sees it `towards` (heading bits): the pad
    // direction it is pushed in, the slide along that axis held.
    static void pull_player(uint16_t towards);
    // C1:867B  Let go of the player (the hold's bits of the move flags go).
    void let_go_of_player() const;
    // C1:86A6  Let go and start over: the move, the chase and the counts go, the walking animation.
    void stop_pulling() const;
};

}  // namespace enemy
