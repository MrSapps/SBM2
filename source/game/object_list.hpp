// The lists of the live objects, made anew each frame: the objects themselves, the cell each stands on,
// and the cell each is heading for (enemies keep out of each other's way with them).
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

// Stage setup: no objects, no sprites, the frame counters start at 0.
void reset();
// Stage setup: the players and whatever else the stage starts with, one slot after another.
void create_stage_objects();
// A stage: objects that are dormant or cannot be met count as standing nowhere.
void rebuild();
// A battle: all slots, without the cells they are heading for.
void rebuild_for_battle();
// The players' cells ahead.
void note_player_headings();
// Everybody's (in a battle).
void note_all_headings();
// Player 1 again, after it moved.
void note_first_player_heading();
// The exit stays shut while an enemy that counts is alive.
void update_exit_blocked();

}  // namespace object_list
