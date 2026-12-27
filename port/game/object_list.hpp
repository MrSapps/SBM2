// The lists of the live objects, made anew each frame: the objects themselves, the cell each stands on,
// and the cell each is heading for (enemies keep out of each other's way with them).
//
// Replaces C1:540F, C0:28F6, C1:0592, C1:05F7, C1:0652, C0:1EB1 with 1ED5, C0:1D91 with 2460 / 2153, and C1:531D.
#pragma once

#include "objects.hpp"

namespace object_list {

// An object with what the lists say of it.
class Listed : public Object {
public:
    explicit Listed(int place) : Object(g_state->objects.list[place]), place_(place) {}
    uint16_t &cell() const { return g_state->objects.cells[place_]; }
    uint16_t &target() const { return g_state->objects.targets[place_]; }

private:
    int place_;
};

// The listed objects from a place in the list on.
class from {
public:
    struct End {};
    struct Iterator {
        int place;
        Listed operator*() const { return Listed(place); }
        Iterator &operator++() { ++place; return *this; }
        bool operator!=(End) const { return g_state->objects.list[place] != 0xFFFF; }
    };
    explicit from(int first) : first_(first) {}
    Iterator begin() const { return {first_}; }
    End end() const { return {}; }

private:
    int first_;
};
inline from all() { return from(0); }

// C0:1EB1  Stage setup: no objects, no sprites, the frame counters start at 0.
void reset();
// C0:1D91  Stage setup: the players and whatever else the stage starts with, one slot after another.
void create_stage_objects();
// C1:540F  A stage: objects that are dormant or cannot be met count as standing nowhere.
void rebuild();
// C0:28F6  A battle: all slots, without the cells they are heading for.
void rebuild_for_battle();
// C1:0592  The players' cells ahead.
void note_player_headings();
// C1:05F7  Everybody's (in a battle).
void note_all_headings();
// C1:0652  Player 1 again, after it moved.
void note_first_player_heading();
// C1:531D  The exit stays shut while an enemy that counts is alive.
void update_exit_blocked();

}  // namespace object_list
