// The stages, arenas and worlds as the asset files describe them (docs/assets.md): read once, before the game starts.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace stage_tables {

// What a field is made of: places of maps and tiles in the data.
struct Scenery {
    uint32_t field_map, third_layer_map;
    std::array<uint32_t, 5> background_tiles;
    std::vector<uint32_t> object_tiles;
};

// A background tile that goes through some pictures.
struct MovingTile {
    uint8_t flags, place, period;       // as in AnimatedTile
    std::vector<uint8_t> pictures;
};

// The part of a stage that is shown, in pixels.
struct Window {
    uint16_t origin_x, origin_y;        // where the view starts
    uint16_t left, top, width, height;
};

// A stage of the story.
struct Stage {
    Scenery scenery;
    uint16_t start_x, start_y;          // the corner of the player's first cell, in pixels
    Window window;
    uint16_t minutes;                   // on the clock
    bool blocks_grow_back;
    std::vector<uint16_t> items;        // that its blocks hide, by item number
    std::vector<uint32_t> start_objects;    // records of what is there besides the enemies, the player first
    struct {
        uint32_t animations;
        uint16_t number;                // of the one it plays
    } intro;                            // the picture before the stage
    uint16_t second_shuttle_cell;       // world 4: where it appears
};

// A battle arena.
struct Arena {
    Scenery scenery;
    std::vector<MovingTile> moving_tiles;
    std::vector<uint32_t> start_objects;
    std::vector<uint16_t> item_counts;  // how many its blocks hide, by item number
    uint16_t blocks_to_remove;          // before the battle starts
    bool blocks_grow_back;
    uint16_t music;                     // counted from the title's
};

struct World {
    uint32_t upper_tiles, lower_tiles;  // in the place of some of the common ones
    std::vector<MovingTile> moving_tiles;
    uint16_t music;                     // counted from the title's
    uint16_t entrance_frames;           // that the player waits before the boss's stage lets it go
};

struct Place {
    uint16_t picture, cell;             // in the map of pictures and in that of cells
};

constexpr int kStageNumbers = 0x60, kArenas = 12, kWorlds = 6, kItems = 16;

struct Tables {
    std::array<Stage, kStageNumbers> stages;    // by GameState's number: 16 a world, 8 of them used
    std::array<Arena, kArenas> arenas;
    std::array<World, kWorlds> worlds;          // (the first is none)
    Window still_window;                        // of a stage that is just one screen
    std::vector<MovingTile> boss_moving_tiles;  // of the bosses' stages

    std::array<uint16_t, kItems> item_pictures;
    std::vector<uint8_t> returning_fields;      // what of a player's kit counts an item, by item number; 0: nothing

    // Blocks: the pictures of one that is blown up, by its kind, and of one that grows back.
    std::array<std::vector<uint16_t>, 5> dissolving_pictures;
    std::vector<uint16_t> growing_pictures;
    std::array<uint16_t, 16> regrowth_delays;   // frames, one is picked by chance

    // The end of a battle: the order the arena's places are filled in, and those that only a password adds; the
    // pictures of a block that falls; the places of arena 3's floor that change as well.
    std::vector<uint8_t> closing_order, secret_closing_order;
    std::vector<uint16_t> falling_pictures;
    std::array<Place, 8> closing_floor;
    std::vector<uint16_t> arena_cells;
};

// Takes them from the loaded data. False if something in there makes no sense: `why` says what.
bool read(std::string &why);
const Tables &all();

// By GameState's number of the stage. (After the last stage the number is past the end for a moment: an empty one.)
const Stage &stage(uint16_t number);
inline const Arena &arena(uint16_t number) { return all().arenas.at(number); }
inline const World &world_of(uint16_t stage_number) { return all().worlds.at((stage_number & 0xF0) >> 4); }

// Lists of moving tiles, for the arenas' machines too. False if it makes no sense.
bool read_moving_tiles(std::vector<MovingTile> &out, uint32_t list);

}  // namespace stage_tables
