// The battle arenas' own machinery, once a frame: tunnels, doors in the walls, the fire that comes out of the
// floor, conveyor belts and their levers. What an arena does to a player is in player_arena.cpp.
//
// Replaces C0:36E6 with its table: C0:3748, 384C-3E8A, 3EB6, 406E-41A0, 4206, 426E, 42D9.
#pragma once
#include <cstdint>

namespace battle_arena {

// CurrentStage in a battle.
enum class Id : uint16_t {
    Pipes = 1, Tunnels = 2, Springs = 3, Doors = 4, FloorFire = 5, PowerSpots = 6, Teleports = 7, SpeedFloor = 8,
    Belts = 9, Holes = 10, Jumping = 11,
};
Id current();

// The four doors, in the order of their counters.
enum class Door { Top, Bottom, Right, Left };

// C0:36E6  Each frame of a battle: the arena's machinery, and what it leaves for the routines after it.
void update_frame();
void update();
// A player goes through: the door's animation starts.
void open(Door door);
// A lever is pulled: the belts turn round, or run at the other speed.
void reverse_belts();
void switch_belt_speed();

// The two tunnels that leave the arena at the bottom and come back at the top. One thing at a time goes through.
class Tunnel {
public:
    struct End { uint16_t mouth, exit, exit_inside, busy_bit; uint32_t traveller; };
    // The end whose mouth `cell` is; nullptr: none.
    static const End *at(uint16_t cell);
    // Something is on its way through one of them, or in the way at the other side.
    static bool is_free(const End &end);
    // `traveller` goes in: nobody else gets through until it is out.
    static void enter(const End &end, uint16_t traveller);
};

// C1:1080  The power spots' glow changes after a number of calls (it is called for each object).
void change_glow();

}  // namespace battle_arena
