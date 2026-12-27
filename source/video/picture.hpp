// The picture: what the game sets up, and what draw() makes of it.
//
// It has three layers of tiles, or one plane that can be turned and zoomed, and sprites. Tiles and maps are in one
// memory of 16-bit words:
//   a map cell   bits 0-9 tile, 10-12 palette, 13 in front, 14 / 15 mirrored across / down
//   a tile       8 rows of 8 pixels, a bit of each pixel's colour per plane: a word a row holds two planes, the next
//                two (layer 3 has none) come 8 words later
//   the plane    128 x 128 cells: the low byte of a word is a cell's tile, the high byte a tile's pixel
#pragma once
#include <cstdint>

namespace video {

constexpr int kWidth = 256, kHeight = 224;
constexpr unsigned kWords = 0x8000, kColours = 256, kSprites = 128;

struct Layer {
    int16_t x = 0, y = 0;                  // the layer's point in the picture's top left corner
    uint16_t map = 0, tiles = 0;           // words
    bool big_map = false;                  // 64 x 64 cells, else 32 x 32
    bool big_tiles = false;                // a cell is 16 x 16 pixels: four tiles
};

struct Plane {
    int16_t across_x = 0, down_x = 0;      // how far a pixel to the right or down goes on the plane, in 1/256
    int16_t across_y = 0, down_y = 0;
    int16_t centre_x = 0, centre_y = 0;    // the point it turns about
    bool repeats = true;                   // beyond its edges; else its first tile is there
};

struct Sprite {
    bool shown = false;
    int16_t x = 0;
    uint8_t y = 0;                         // (253 is 3 above the top)
    uint16_t tile = 0;                     // 0-511
    uint8_t palette = 0, priority = 0;     // 0-7, 0-3
    bool mirrored_x = false, mirrored_y = false;
    bool large = false;
};

// The parts of a mix, to be put together.
enum Part : uint8_t { kLayer1 = 0x01, kLayer2 = 0x02, kLayer3 = 0x04, kAllSprites = 0x10, kBackdrop = 0x20 };

// The parts in front are drawn over each other; where the one on top is a blended one, what the parts behind show
// there is blended in. (Of the sprites, only those with the last four palettes blend.)
struct Mix {
    enum How : uint8_t { Add, Average, Subtract };
    uint8_t front = 0, behind = 0, blended = 0;
    How how = Add;
};

struct Picture {
    uint16_t words[kWords] = {};
    uint16_t colours[kColours] = {};       // 5 bits each of red (the lowest), green and blue
    Sprite sprites[kSprites];
    uint16_t sprite_tiles = 0;             // words
    int small_sprite = 8, large_sprite = 16;
    Layer layers[3];
    Plane plane;
    bool shows_plane = false;              // in place of the layers
    Mix mix;
    int layer2_blocks = 1;                 // the side of the blocks of one colour layer 2 is drawn in
    bool framed = false;                   // the top 24 lines and the sides show only layer 3
    int brightness = 0;                    // 0-15
    bool off = true;                       // black
};

// kWidth x kHeight pixels, 0x00RRGGBB.
void draw(const Picture &picture, uint32_t *pixels);

}  // namespace video
