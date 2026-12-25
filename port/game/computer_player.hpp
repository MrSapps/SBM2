// The players of a battle that the game plays itself.
//
// Such a player follows a route: a list of steps, each a direction and a number of cells. A new one is made
// when it has none: to a soft block, to an item, towards a rival, or anywhere; and in the reach of a bomb the
// way out comes before everything. Its level says how fast it thinks and how far it sees.
//
// Replaces C0:C54B-D51F, C1:06D8 and C1:7CA9-7F62 (the ways out).
#pragma once
#include "player.hpp"

namespace player {

class ComputerPlayer : public Player {
public:
    explicit ComputerPlayer(Player p) : Player(p) {}

    // C0:C54B  A frame of thought: the pad for this frame. (Nothing for a player somebody holds a pad for.)
    void think() const;

private:
    struct WayOut;
    class Route;

    Route route() const;
    void begin(uint16_t plan) const;
    void drop_plan() const;
    void press_jump() const;
    void press_bomb() const;
    uint16_t cell_ahead() const;
    bool in_danger() const;

    void give_up_if_stuck() const;
    void make_plan() const;
    void go_for(uint16_t tile) const;
    void choose_rival() const;
    void go_for_rival() const;
    void wander() const;

    void look_out() const;
    void flee() const;
    WayOut way_out(uint16_t direction) const;
    void wait_or_jump() const;
    void doubt_route() const;
    void bomb_block_ahead() const;
    void follow_route() const;
    void stop_before_danger(int step) const;

    void use_bombs() const;
    void throw_bomb() const;
    void aim_at_rivals() const;
    void jump_at_walls() const;
};

}  // namespace player
