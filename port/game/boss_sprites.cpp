#include "boss_sprites.hpp"

#include "objects.hpp"
#include "wram.hpp"
#include "wram_names.hpp"

namespace rom {
namespace {
// By a sprite's place in its group of four and its two high bits: what to keep and what to set of the group's byte.
inline uint8_t oam_high_keep(uint16_t index) { return wram::rom8(0xCC75CBu + index); }
inline uint8_t oam_high_set(uint16_t index) { return wram::rom8(0xCC75DBu + index); }
}  // namespace
}  // namespace rom

namespace boss_sprites {
namespace {

// Where the next sprite goes: 24 bits.
constexpr uint32_t kCursor = 0x001C8A;
constexpr uint16_t kBufferEnd = 0x2400, kSpriteBytes = 4;
constexpr uint32_t kHighBits = 0x7E2400;
constexpr uint16_t kFreeSprite = 0xE0FF;
constexpr uint8_t kBelowScreen = 0xE0;

// A record's fields.
struct Sprite {
    uint32_t at;
    explicit Sprite(uint16_t record) : at(record) {}
    uint16_t state() const { return wram::u16(at); }
    wram::Ref<uint16_t> script() const { return wram::u16(at + 0x08); }
    wram::Ref<uint8_t> script_bank() const { return wram::u8(at + 0x0A); }
    wram::Ref<uint8_t> frames() const { return wram::u8(at + 0x0B); }
    wram::Ref<uint8_t> frame() const { return wram::u8(at + 0x0C); }
    wram::Ref<uint8_t> delay() const { return wram::u8(at + 0x0D); }
    uint8_t depth() const { return wram::u8(at + 0x0E) & 0x30; }
    uint16_t x() const { return wram::u16(at + 0x11); }
    uint16_t y() const { return wram::u16(at + 0x14); }
    uint8_t sheet() const { return wram::u8(at + 0x1D); }               // ($10: the second half of the tiles)
    uint8_t palette() const { return wram::u8(at + 0x1E) & 0x0E; }

    uint32_t frame_entry(uint8_t n) const { return uint32_t(script_bank()) << 16 | uint16_t(script() + uint8_t(4 * n)); }
    bool step() const;
};

struct Piece {
    int8_t x, y;
    uint8_t tile, attributes;
    explicit Piece(uint32_t at)
        : x(int8_t(wram::rom8(at))), y(int8_t(wram::rom8(at + 1))), tile(wram::rom8(at + 2)), attributes(wram::rom8(at + 3)) {}
    bool large() const { return attributes & 0x20; }
};

bool advance_cursor() {
    const uint16_t next = wram::u16(kCursor) + kSpriteBytes;
    if (next >= kBufferEnd) return false;
    wram::u16(kCursor) = next;
    return true;
}

bool find_free_sprite() {
    while (wram::u16(wram::ptr24(kCursor)) != kFreeSprite)
        if (!advance_cursor()) return false;
    return true;
}

void set_high_bits(uint16_t bits) {
    const uint16_t cursor = wram::u16(kCursor), index = (cursor & 0x0C) + bits;
    auto group = wram::u8(kHighBits + ((cursor & 0x01F0) >> 4));
    group = (group & rom::oam_high_keep(index)) | rom::oam_high_set(index);
}

void put(const Piece &piece, const Sprite &of) {
    constexpr uint8_t kPieceAttributes = 0xCF, kSecondTiles = 0x10, kSecondTilesBit = 0x01;
    constexpr uint16_t kLarge = 2, kScreenMargin = 0x20;
    const uint32_t to = wram::ptr24(kCursor);
    const uint16_t x = of.x() + piece.x, y = of.y() + piece.y;
    const bool on_screen = uint16_t(y + kScreenMargin) < 0x100;
    wram::u8(to) = uint8_t(x);
    wram::u8(to + 1) = on_screen ? uint8_t(y) : kBelowScreen;
    wram::u8(to + 2) = uint8_t((of.sheet() << 4) + piece.tile);
    wram::u8(to + 3) = (piece.attributes & kPieceAttributes) | of.depth() | of.palette()
                     | (of.sheet() & kSecondTiles ? kSecondTilesBit : 0);
    set_high_bits((x >> 8 & 1) + (piece.large() ? kLarge : 0));
    advance_cursor();
}

bool Sprite::step() const {
    if (--delay()) return false;
    const uint8_t next = frame() + 1;
    const bool ended = next >= frames();
    frame() = ended ? 0 : next;
    delay() = wram::rom8(frame_entry(frame()) + 3);
    return ended;
}

}  // namespace

void start_script(uint16_t record, uint32_t script) {
    const Sprite sprite(record);
    sprite.frames() = wram::rom8(script);
    sprite.script() = uint16_t(script + 1);
    sprite.script_bank() = uint8_t(script >> 16);
    sprite.frame() = 0;
    sprite.delay() = wram::rom8(sprite.frame_entry(0) + 3);
}

bool draw(uint16_t record) {
    const Sprite sprite(record);
    const uint32_t pieces = wram::rom24(sprite.frame_entry(sprite.frame()));
    const int count = wram::rom8(pieces);
    for (int n = 0; n < count; n++)
        if (find_free_sprite()) put(Piece((pieces & 0xFF0000) | uint16_t(pieces + 1 + 4 * n)), sprite);
    return sprite.step();
}

bool draw_around_player(uint16_t record) {
    constexpr uint16_t kBallBlinks = 0xD813, kHandedOver = 0x30;
    constexpr uint32_t kBehindPlayer = 0x7E2300;
    const Sprite sprite(record);
    const uint16_t player_y = wram::u16(wram::addr::Player1 + Object::Y);
    const bool always_front = sprite.state() == kBallBlinks && wram::u16(record + kHandedOver);
    if (always_front || sprite.y() >= player_y) return draw(record);
    const uint32_t front = wram::ptr24(kCursor);
    const auto point_to = [](uint32_t at) {
        wram::u16(kCursor) = uint16_t(at);
        wram::u8(kCursor + 2) = uint8_t(at >> 16);
    };
    point_to(kBehindPlayer);
    const bool ended = draw(record);
    point_to(front);
    return ended;
}

}  // namespace boss_sprites
