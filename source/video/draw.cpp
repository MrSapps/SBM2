// Draws the picture, line by line: see picture.hpp.
#include <algorithm>
#include <cstring>
#include <iterator>

#include "picture.hpp"

namespace video {
namespace {

constexpr uint16_t kMask = kWords - 1;
constexpr int kSpriteColours = 128, kFirstBlendedPalette = 4;

// A line of one part: the colour of each pixel (0: nothing there) and its priority.
struct Line {
    uint8_t colour[kWidth], priority[kWidth];
};

// Pixel `x` (0 at the left) of a tile's row, `planes` bits deep.
int tile_pixel(const Picture &p, uint16_t row, int x, int planes) {
    const int bit = 7 - x;
    const uint16_t low = p.words[row & kMask];
    int colour = (low >> bit & 1) | (low >> (bit + 8) & 1) << 1;
    if (planes == 4) {
        const uint16_t high = p.words[(row + 8) & kMask];
        colour |= (high >> bit & 1) << 2 | (high >> (bit + 8) & 1) << 3;
    }
    return colour;
}

void layer_line(const Picture &p, int n, int row, Line &line) {
    const Layer &layer = p.layers[n];
    const int planes = n == 2 ? 2 : 4, side = layer.big_tiles ? 16 : 8;
    const int y = (row + layer.y) & 0x3FF, cell_y = y / side;
    for (int x = 0; x < kWidth;) {
        const int at = (x + layer.x) & 0x3FF, cell_x = at / side;
        unsigned cell = layer.map + unsigned(cell_y & 31) * 32 + unsigned(cell_x & 31);
        if (layer.big_map) cell += (cell_x & 32 ? 0x400 : 0) + (cell_y & 32 ? 0x800 : 0);
        const uint16_t word = p.words[cell & kMask];
        const bool mirrored_x = word & 0x4000, mirrored_y = word & 0x8000;
        const int in_y = mirrored_y ? side - 1 - y % side : y % side;
        const int palette = (word >> 10 & 7) << planes;
        for (int k = at % side; k < side && x < kWidth; k++, x++) {
            const int in_x = mirrored_x ? side - 1 - k : k;
            const int tile = ((word & 0x3FF) + (in_x >> 3) + (in_y >> 3) * 16) & 0x3FF;
            const int colour = tile_pixel(p, uint16_t(layer.tiles + tile * planes * 4 + (in_y & 7)), in_x & 7, planes);
            line.colour[x] = uint8_t(colour ? palette + colour : 0);
            line.priority[x] = word >> 13 & 1;
        }
    }
}

// The plane's numbers have 13 bits, and the distance to its centre 10 and a sign.
int plane_number(int v) { return int16_t(uint16_t(v) << 3) >> 3; }
int plane_distance(int v) { return v & 0x2000 ? v | ~0x3FF : v & 0x3FF; }

void plane_line(const Picture &p, int row, Line &line) {
    const Plane &m = p.plane;
    const int centre_x = plane_number(m.centre_x), centre_y = plane_number(m.centre_y);
    const int from_x = plane_distance(plane_number(p.layers[0].x) - centre_x);
    const int from_y = plane_distance(plane_number(p.layers[0].y - 1) - centre_y);
    const auto whole = [](int v) { return v & ~63; };   // (the products lose their last bits)
    const int down = row + 1;
    int x = whole(m.across_x * from_x) + whole(m.down_x * down) + whole(m.down_x * from_y) + centre_x * 256;
    int y = whole(m.across_y * from_x) + whole(m.down_y * down) + whole(m.down_y * from_y) + centre_y * 256;
    for (int i = 0; i < kWidth; i++, x += m.across_x, y += m.across_y) {
        const int at_x = x >> 8, at_y = y >> 8;
        const bool outside = (at_x | at_y) & ~0x3FF;
        const int tile = outside && !m.repeats ? 0 : p.words[(at_y >> 3 & 127) * 128 + (at_x >> 3 & 127)] & 0xFF;
        line.colour[i] = uint8_t(p.words[tile * 64 + (at_y & 7) * 8 + (at_x & 7)] >> 8);
        line.priority[i] = 0;
    }
}

// Of two sprites, the first in the list is in front, whatever their priorities (those are about the layers).
void sprite_line(const Picture &p, int row, Line &line) {
    for (const Sprite &s : p.sprites) {
        if (!s.shown) continue;
        const int side = s.large ? p.large_sprite : p.small_sprite;
        int y = (row - s.y) & 0xFF;
        if (y >= side) continue;
        if (s.mirrored_y) y = side - 1 - y;
        for (int i = std::max(0, -s.x); i < side && s.x + i < kWidth; i++) {
            const int at = s.x + i;
            if (line.colour[at]) continue;
            const int x = s.mirrored_x ? side - 1 - i : i;
            // (a sprite's tiles are a block of a sheet 16 tiles wide)
            const int tile = (s.tile & 0x100) | (((s.tile & 0xF0) + (y >> 3) * 16) & 0xF0) | ((s.tile + (x >> 3)) & 0x0F);
            const int colour = tile_pixel(p, uint16_t(p.sprite_tiles + tile * 16 + (y & 7)), x & 7, 4);
            if (!colour) continue;
            line.colour[at] = uint8_t(kSpriteColours + s.palette * 16 + colour);
            line.priority[at] = s.priority;
        }
    }
}

struct Lines {
    Line layer[3], sprites;
};

// What is drawn over what, from the back.
struct Slot { Part part; uint8_t priority; };
constexpr Slot kLayersOrder[] = {{kLayer3, 0}, {kAllSprites, 0}, {kAllSprites, 1}, {kLayer2, 0}, {kLayer1, 0},
                                 {kAllSprites, 2}, {kLayer2, 1}, {kLayer1, 1}, {kAllSprites, 3}, {kLayer3, 1}};
constexpr Slot kPlaneOrder[] = {{kAllSprites, 0}, {kLayer1, 0}, {kAllSprites, 1}, {kAllSprites, 2}, {kAllSprites, 3}};

// The front pixel of some of the parts: its colour, and which part it is of.
struct Mixed {
    uint8_t colour[kWidth], part[kWidth];
};

void put(const Line &line, const Slot &slot, int from, int to, Mixed &out) {
    for (int x = from; x < to; x++)
        if (line.colour[x] && line.priority[x] == slot.priority) out.colour[x] = line.colour[x], out.part[x] = slot.part;
}

void mix(const Picture &p, const Lines &lines, uint8_t parts, int row, Mixed &out) {
    constexpr int kFrameTop = 24, kFrameSide = 1;
    std::memset(out.colour, 0, sizeof out.colour);
    std::memset(out.part, kBackdrop, sizeof out.part);
    const Slot *slot = p.shows_plane ? kPlaneOrder : kLayersOrder;
    const Slot *const end = p.shows_plane ? std::end(kPlaneOrder) : std::end(kLayersOrder);
    for (; slot != end; slot++) {
        if (!(parts & slot->part)) continue;
        const Line &line = slot->part == kAllSprites ? lines.sprites : lines.layer[slot->part >> 1];
        const bool framed = p.framed && slot->part != kLayer3;
        if (framed && row < kFrameTop) continue;
        put(line, *slot, framed ? kFrameSide : 0, framed ? kWidth - kFrameSide : kWidth, out);
    }
}

uint16_t blend(uint16_t front, uint16_t behind, Mix::How how) {
    uint16_t out = 0;
    for (int shift = 0; shift < 15; shift += 5) {
        const int a = front >> shift & 31, b = behind >> shift & 31;
        const int v = how == Mix::Subtract ? std::max(a - b, 0) : how == Mix::Average ? (a + b) >> 1 : std::min(a + b, 31);
        out = uint16_t(out | v << shift);
    }
    return out;
}

uint32_t to_rgb(uint16_t colour, int brightness) {
    uint32_t out = 0;
    for (int shift = 0; shift < 15; shift += 5) {   // red first, and red ends highest
        const uint32_t v = uint32_t((colour >> shift & 31) * brightness / 15);
        out = out << 8 | v << 3 | v >> 2;
    }
    return out;
}

bool blends(const Picture &p, const Mixed &front, int x) {
    if (!(p.mix.blended & front.part[x])) return false;
    return front.part[x] != kAllSprites || (front.colour[x] - kSpriteColours) / 16 >= kFirstBlendedPalette;
}

void draw_line(const Picture &p, int row, uint32_t *pixels) {
    const uint8_t used = p.mix.front | p.mix.behind;
    Lines lines;
    std::memset(&lines, 0, sizeof lines);
    if (p.shows_plane) {
        if (used & kLayer1) plane_line(p, row, lines.layer[0]);
    } else {
        for (int n = 0; n < 3; n++) {
            if (!(used & 1 << n)) continue;
            const int blocks = n == 1 ? p.layer2_blocks : 1;
            Line &line = lines.layer[n];
            layer_line(p, n, row - row % blocks, line);
            for (int x = 0; blocks > 1 && x < kWidth; x++) {
                line.colour[x] = line.colour[x - x % blocks];
                line.priority[x] = line.priority[x - x % blocks];
            }
        }
    }
    if (used & kAllSprites) sprite_line(p, row, lines.sprites);

    Mixed front, behind;
    mix(p, lines, p.mix.front, row, front);
    if (p.mix.blended) mix(p, lines, p.mix.behind, row, behind);
    for (int x = 0; x < kWidth; x++) {
        uint16_t colour = p.colours[front.colour[x]];
        if (blends(p, front, x) && behind.part[x] != kBackdrop) colour = blend(colour, p.colours[behind.colour[x]], p.mix.how);
        pixels[x] = to_rgb(colour, p.brightness);
    }
}

}  // namespace

void draw(const Picture &picture, uint32_t *pixels) {
    if (picture.off) {
        std::fill(pixels, pixels + kWidth * kHeight, 0);
        return;
    }
    for (int row = 0; row < kHeight; row++) draw_line(picture, row, pixels + row * kWidth);
}

}  // namespace video
