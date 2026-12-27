// The graphics a scene loads while its screen is off: palettes into the palette buffer, the banks
// of compressed tiles into tile memory, the picture settings, the plain tile copies of the title and the
// scroll that starts at zero.
//
// The lists the loaders read are 3-byte pointers.
#pragma once
#include <cstdint>

namespace scene_graphics {

class Loader {
public:
    static constexpr unsigned kPalettes = 16;
    static constexpr unsigned kBanks = 8;

    // 16 palettes (the list gives a pointer to each, 16 colours of 2 bytes) into the buffer.
    static void load_palettes(uint32_t list);
    // 8 banks (the list gives a pointer to each): unpacked and sent to tile memory, the first four
    // from word 0x0000, the others from 0x6000, 0x1000 words apart.
    static void load_banks(uint32_t list);
    // The four background scroll words back to zero.
    static void clear_scroll();
    // 8 KB of nibbles from `source`: every byte becomes two words, its high then its low nibble.
    static void unpack_nibbles(uint32_t source);
    // 32 rows of 32 bytes from `source` into tile memory, a row every 128 words.
    static void copy_rows(uint32_t source);
    // Run-length data at `source` unpacked to GraphicsState::scene_tiles (the tiles of a bank or a map).
    static void unpack_runs(uint32_t source);
    // 1024 words of them, by their number, to the tile memory at the end of the frame: this waits for it.
    static void upload_block(int block, uint16_t to);
    static void send_block(int block, uint16_t to);
};

}  // namespace scene_graphics
