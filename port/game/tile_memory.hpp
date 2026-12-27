// The memory of the picture's tiles and maps (video/picture.hpp), and what a stage or battle puts there.
#pragma once
#include <cstdint>

namespace core {

// `bytes` from `source` to the words from `to` on.
struct TileCopy {
    uint16_t to;
    uint32_t source;
    uint16_t bytes;
};

class TileMemory {
public:
    static void copy(const TileCopy &c);
    // The picture is off until its brightness is next set, and the copy is made.
    static void copy_blanked(const TileCopy &c);
    static void copy(uint16_t to, const uint16_t *from, int words);
    static void copy_blanked(uint16_t to, const uint16_t *from, int words);

    // Words written one after the other, from `word` on.
    static void seek(uint16_t word);
    static void put(uint16_t value);
    static void put(uint8_t low, uint8_t high) { put(uint16_t(low | high << 8)); }
    // Only the low byte of a word (a cell of the plane), then on to the next.
    static void put_low(uint8_t low);

    static void clear_all();
    static void clear_low_bytes(uint16_t word, uint16_t count);
    static void clear_layer3_map();

    // The sprites' tiles were rebuilt and wait to be sent: there is no time for much else in this frame.
    static bool sprite_tiles_pending();
    // What a battle's frame sends: the sprites' tiles, if they were rebuilt, and the map's rows, unless the game holds
    // the map.
    static void send_sprite_tiles();
    static void send_map_rows();
    // The same in a stage: one player's tiles, and the rows the camera sees.
    static void send_player_tiles();
    static void send_visible_map_rows();

    // What a stage or battle starts with.
    static void load_object_tiles();
    static void load_stage_tiles();
    static void load_layer3_tiles();
    static void load_stage_map();
    static void load_status_bar();
};

}  // namespace core
