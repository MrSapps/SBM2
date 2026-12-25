// The graphics a scene loads while its screen is off (CC bank): palettes into the palette buffer, the banks
// of compressed tiles into video memory, the picture registers, the plain tile copies of the title and the
// scroll that starts at zero.
//
// Replaces CC:7C1A (the palettes), CC:7C4B (the eight banks, with CC:7CC2 the copy of one), CC:7784 (the
// scroll), CC:7DED (the registers), CC:6105 and CC:613A (the two plain tile copies).
//
// The lists the loaders read are 3-byte pointers the screen leaves in the direct page ($70); the loaders
// step that pointer on as they read, as the originals do, so a screen can chain lists.
#pragma once
#include <cstdint>

namespace scene_graphics {

class Loader {
public:
    static constexpr unsigned kPalettes = 16;
    static constexpr unsigned kBanks = 8;

    // CC:7C1A  16 palettes (the list gives a pointer to each, 16 colours of 2 bytes) into the buffer.
    // (returns the last colour read)
    static uint16_t load_palettes();
    // CC:7C4B  8 banks (the list gives a pointer to each): unpacked and sent to video memory, the first four
    // from word $0000, the others from $6000, $1000 words apart.
    static void load_banks();
    // CC:7CC2  8 KB from `source` to the video word address `vram`.
    static void upload_bank(uint32_t source, uint16_t vram);
    // CC:7784  The four background scroll words back to zero.
    static void clear_scroll();
    // CC:7DED  The picture registers, from the table of register / value pairs.
    // (returns the last register written)
    static uint8_t write_registers();
    // CC:6105  8 KB of nibbles from `source`: every byte becomes two words, its high then its low nibble.
    // (returns the last nibble written)
    static uint8_t unpack_nibbles(uint32_t source);
    // CC:613A  32 rows of 32 bytes from `source` into video memory, a row every 128 words.
    static void copy_rows(uint32_t source);
};

// The registers the originals leave (the screens' next steps and the code generated from the ROM read them).
void leave_palettes(uint16_t last_colour);
void leave_banks();
void leave_bank_upload();
void leave_scroll();
void leave_registers(uint8_t last_register);
void leave_nibbles(uint8_t last_nibble);
void leave_rows();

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
