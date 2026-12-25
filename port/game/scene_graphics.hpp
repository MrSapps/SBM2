// The graphics a scene loads while its screen is off (CC bank): palettes into the palette buffer, the banks
// of compressed tiles into video memory, the picture registers, the plain tile copies of the title and the
// scroll that starts at zero.
//
// Replaces CC:7C1A (the palettes), CC:7C4B (the eight banks, with CC:7CC2 the copy of one), CC:7784 (the
// scroll), CC:7DED (the registers), CC:6105 and CC:613A (the two plain tile copies).
//
// The lists the loaders read are 3-byte pointers.
#pragma once
#include <cstdint>

namespace scene_graphics {

class Loader {
public:
    static constexpr unsigned kPalettes = 16;
    static constexpr unsigned kBanks = 8;

    // CC:7C1A  16 palettes (the list gives a pointer to each, 16 colours of 2 bytes) into the buffer.
    static void load_palettes(uint32_t list);
    // CC:7C4B  8 banks (the list gives a pointer to each): unpacked and sent to video memory, the first four
    // from word $0000, the others from $6000, $1000 words apart.
    static void load_banks(uint32_t list);
    // CC:7CC2  8 KB from `source` to the video word address `vram`.
    static void upload_bank(uint32_t source, uint16_t vram);
    // CC:7784  The four background scroll words back to zero.
    static void clear_scroll();
    // CC:7DED  The picture registers, from the table of register / value pairs.
    static void write_registers();
    // CC:6105  8 KB of nibbles from `source`: every byte becomes two words, its high then its low nibble.
    static void unpack_nibbles(uint32_t source);
    // CC:613A  32 rows of 32 bytes from `source` into video memory, a row every 128 words.
    static void copy_rows(uint32_t source);
    // CC:7D95  Run-length data at `source` unpacked to $7F2000 (8 KB, a bank's tiles or a map).
    static void unpack_runs(uint32_t source);
    // CC:7D41  2 KB from `source` to the video word address `vram` in the next frame's blanking: the routine waits for
    // that frame, so a step that calls this is entered again at `returns` once the wait is over. False while it
    // waits (the step ends there).
    static bool upload_block(uint32_t source, uint16_t vram, uint32_t returns);
};

}  // namespace scene_graphics

extern "C" {
void SceneGraphics_LoadPalettes(void);    // CC:7C1A
void SceneGraphics_LoadBanks(void);       // CC:7C4B
void SceneGraphics_UploadBank(void);      // CC:7CC2  (source $6A, word address $40)
void SceneGraphics_ClearScroll(void);     // CC:7784
void SceneGraphics_WriteRegisters(void);  // CC:7DED
void SceneGraphics_UnpackNibbles(void);   // CC:6105  (source $6A)
void SceneGraphics_UploadBlock(void);     // CC:7D41  2 KB in the next frame's blanking (source $6A, word address $40)
void SceneGraphics_CopyRows(void);        // CC:613A  (source $6A)
}
