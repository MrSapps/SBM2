#include "boss_sprites.hpp"

#include <utility>

#include "objects.hpp"
#include "sprites.hpp"
#include "state.hpp"
#include "data.hpp"
#include "wram_names.hpp"

namespace boss_sprites {
namespace {

constexpr uint16_t kBelowScreen = 225;

uint32_t entry(const BossRecord &r, uint8_t picture) { return (r.script & 0xFF0000) | uint16_t(r.script + 1 + uint8_t(4 * picture)); }

struct Piece {
    int8_t x, y;
    uint8_t tile, attributes;
    explicit Piece(uint32_t at)
        : x(int8_t(data::byte(at))), y(int8_t(data::byte(at + 1))), tile(data::byte(at + 2)), attributes(data::byte(at + 3)) {}
    bool large() const { return attributes & 0x20; }
};

constexpr int kSprites = 128;

bool find_free_sprite() {
    GraphicsState &graphics = g_state->graphics;
    while (graphics.sprites[graphics.next_sprite].shown) {
        if (graphics.next_sprite + 1 == kSprites) return false;
        ++graphics.next_sprite;
    }
    return true;
}

void put(const Piece &piece, const BossRecord &of) {
    constexpr uint8_t kPieceAttributes = 0xCF, kSecondTiles = 0x10, kSecondTilesBit = 0x01, kDepths = 0x30, kPalettes = 0x0E;
    constexpr uint16_t kScreenMargin = 0x20;
    GraphicsState &graphics = g_state->graphics;
    const uint16_t x = of.x + piece.x, y = of.y + piece.y;
    const bool on_screen = uint16_t(y + kScreenMargin) < 0x100;
    const uint8_t attributes = (piece.attributes & kPieceAttributes) | (of.depth & kDepths) | (of.layer & kPalettes)
                             | (of.sheet & kSecondTiles ? kSecondTilesBit : 0);
    sprites::put(graphics.sprites[graphics.next_sprite], x, on_screen ? y : kBelowScreen, uint8_t((of.sheet << 4) + piece.tile),
                 attributes, piece.large());
    if (graphics.next_sprite + 1 < kSprites) ++graphics.next_sprite;
}

// True when it was the last picture's last frame (it starts again).
bool step(BossRecord &r) {
    if (--r.picture_frames) return false;
    const bool ended = r.picture + 1 >= r.pictures;
    r.picture = ended ? 0 : r.picture + 1;
    r.picture_frames = data::byte(entry(r, r.picture) + 3);
    return ended;
}

}  // namespace

void start_script(BossRecord &r, uint32_t script) {
    r.script = script;
    r.pictures = data::byte(script);
    r.picture = 0;
    r.picture_frames = data::byte(entry(r, 0) + 3);
}

bool draw(BossRecord &r) {
    const uint32_t pieces = data::place(entry(r, r.picture));
    const int count = data::byte(pieces);
    for (int n = 0; n < count; n++)
        if (find_free_sprite()) put(Piece((pieces & 0xFF0000) | uint16_t(pieces + 1 + 4 * n)), r);
    return step(r);
}

bool draw_around_player(BossRecord &r) {
    constexpr int kBehindPlayer = 64;                  // the first sprite that is
    if (r.y >= g_state->objects.records[0].y) return draw(r);
    const int front = std::exchange(g_state->graphics.next_sprite, kBehindPlayer);
    const bool ended = draw(r);
    g_state->graphics.next_sprite = front;
    return ended;
}

}  // namespace boss_sprites
