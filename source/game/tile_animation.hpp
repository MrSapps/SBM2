// The animated background tiles of a stage: a list of records,
// each a picture that changes every few frames. A change is sent to tile memory, one a frame.
#pragma once
#include <cstdint>
#include <vector>

namespace stage_tables { struct MovingTile; }
struct AnimatedTile;

namespace stage {

class TileAnimation {
public:
    // The next picture due is made ready to send; when none is, the records count down.
    static void update();
    // Every record that is not held counts down; on 0 it reloads, is marked due and steps to its next
    // picture (a loop marker among them sends it back to the first, finishing a fuse record's job).
    static void tick();
    // The first record that is due is made ready to send (its picture's address, the place in tile memory) and
    // no longer due. False when none is.
    static bool prepare_next();
    // The list is emptied.
    static void clear();
    // The list of a stage's world (the boss's level has its own), or of a battle's arena.
    static void load_for_stage();
    static void load_for_battle();
    // One at its first picture.
    static AnimatedTile start(const stage_tables::MovingTile &tile);
    // The picture made ready goes to tile memory, in two parts (0x40 bytes at the place and at
    // 0x100 words on).
    static void send();

private:
    static void load(const std::vector<stage_tables::MovingTile> &tiles);
};

}  // namespace stage
