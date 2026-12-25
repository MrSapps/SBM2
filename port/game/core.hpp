// The core of the game: the machinery under the gameplay modules (docs/restructure-plan.md,
// "Core module plan"). Components are converted one at a time; this header holds the ones done.
//
// Vram: the copies into video memory. The game moves graphics and maps into VRAM with DMA (a
// channel set to "two registers, word" writing the data port $2118/$2119 from the word address
// in $2116/$2117), or clears it. The uploads of the stage come in during forced blank (stage
// setup); the sprite tiles and the visible map rows go up in every NMI of the play screens.
//
// Replaces C0:1514 / C0:150B (the general copy and its blanking entry), C0:154B (clear all),
// C0:F354 (clear the third layer's map), C0:211A (the sprite tile buffer), C0:207C, C0:F2F5,
// C0:F314, C0:F64D, C0:F8B3 (the stage's uploads), C0:F60E and C1:5888 (the map rows of a frame)
// and C1:581C (the one player's sprite tiles).
#pragma once
#include <cstdint>

namespace core {

// The DMA channels the uploads use (each routine has its own).
enum class DmaChannel : uint8_t {
    Map = 2,        // the map rows of a frame (C0:F60E)
    Sprites = 3,    // the sprite tile buffer, and the clear of all VRAM (C0:211A, C0:154B)
    Scene = 0,      // the scenes' bank uploads (CC:7CC2)
    SpritesLower = 6,   // the second row of the one player's tiles (C1:581C)
    Upload = 7,     // the general copy (C0:1514)
};

// A copy into VRAM: `bytes` from the 24-bit `source` to the VRAM word address `vram`.
struct VramCopy {
    uint16_t vram;
    uint32_t source;
    uint16_t bytes;
};

class Vram {
public:
    // C0:1514  The general copy (channel 7). The screen is left as it is.
    static void copy(const VramCopy &c);
    // C0:150B  Turns the screen off (forced blank), then the general copy.
    static void copy_blanked(const VramCopy &c);
    // The copy asm callers ask C0:1514 for: the word address in $6A, the source in $6D-$6F and
    // the length in $40 (direct page; the stage's uploads fill the same words as they go).
    static VramCopy requested();
    static void request(const VramCopy &c);

    // The VRAM port, for the few cells a routine writes by hand (the status bar): sets the word address
    // ($2116 / $2117), then every word written ($2118 / $2119) goes to the next address.
    static void seek(uint16_t word_address);
    static void write_word(uint8_t low, uint8_t high);
    static void write_word(uint16_t word) { write_word(uint8_t(word), uint8_t(word >> 8)); }
    // The address then steps by one word after each word written (VMAIN, step on the high byte).
    static void set_word_increment();
    // The address steps after each low byte written instead (VMAIN 0): for the loads of single bytes.
    static void set_byte_increment();
    static void write_low_byte(uint8_t low);
    // CC:7CC2  A copy on the scenes' own channel, the data port stepping a word at a time.
    static void copy_for_scene(const VramCopy &c);
    // The same channel, the data port as it is set (CC:E2AF, E3E1).
    static void copy_for_boss(const VramCopy &c);
    // Set while the sprite tile buffer waits to go up ($BB; C0:211A sends it): the NMI has no time left
    // for more.
    static bool sprite_tiles_pending();

    // CC:3E41  A row of the text layer wiped: `bytes` zero bytes (the byte left in $40) go to the low bytes of
    // the words from `word_address` on (a fixed-source DMA; the caller has set the address to step on the
    // low byte).
    static void clear_low_bytes(uint16_t word_address, uint16_t bytes);

    // C0:154B  Clears all of VRAM: a fixed-source DMA of the zero byte left in $40.
    static void clear_all();
    // C0:F354  Clears the third layer's map ($5800, 2048 words) through the data port.
    static void clear_layer3_map();
    // C0:211A  When the sprite tiles were rebuilt (SpriteTilesDirty), sends the buffer up and
    // clears the flag. Returns whether it did.
    static bool upload_sprite_tiles();
    // C0:F60E  The map rows of the screen, each frame, unless the game mode holds the map
    // (GameModeFlags bit 11). Returns whether it sent them.
    static bool upload_map_rows();

    // C1:581C  In a stage: the first two half rows of the sprite tiles (the one player's), when they were
    // rebuilt.
    static void upload_player_tiles();
    // C1:5888  In a stage: the map rows the camera sees, unless the game mode holds the map.
    static void upload_visible_map_rows();

    // The stage's uploads, each a blanked general copy of a fixed block.
    static void upload_object_tiles();   // C0:207C  $7F6000 -> the sprite tiles at $6000
    static void upload_stage_tiles();    // C0:F2F5  $7F6000 -> the background tiles at $0000
    static void upload_layer3_tiles();   // C0:F314  C9:0000 -> the third layer's tiles at $5000
    static void upload_stage_map();      // C0:F64D  the graphics map $7FA000 -> $4000
    // C0:F8B3  Clears the third layer's map, then puts the status bar rows of the mode in (the
    // normal game, a battle or a team battle).
    static void upload_status_bar();
};

}  // namespace core
