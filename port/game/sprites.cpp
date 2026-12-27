// Drawing the objects: see sprites.hpp.
#include "sprites.hpp"

#include <algorithm>
#include <utility>
#include <vector>

#include "object_list.hpp"
#include "picture.hpp"
#include "tiles.hpp"
#include "wram.hpp"
#include "shared_constants.hpp"
#include "data.hpp"

namespace sprites {
namespace {

constexpr int kSlots = 128;
constexpr data::Ref kTileSource = data::Name::PlayerTiles;
constexpr data::Ref kFirstSlots = data::Name::SpritesFirstSlots;            // of an enemy, by its slot group

// Object fields.

// Bits of the fields.
constexpr uint16_t kLive = 0x8000, kOffScreen = 0x2000;              // Object::State
constexpr uint16_t kHidden = 0x0040, kDormant = 0x8000;              // Object::Flags
constexpr uint16_t kNewPicture = 0x0001;                             // kPictureFlags
constexpr uint16_t kLocked = 0x0001, kInFront = 0x0010, kSinking = 0x0100, kSunk = 0x1000;   // Object::Status

// Sprite attributes.
constexpr uint8_t kHighTiles = 0x01, kPaletteBits = 0x0E, kPriorityBits = 0x30;

// The tile list: which picture tile a piece shows, and which of the buffer's tiles it was copied to.
constexpr uint16_t kPictureTile = 0x03FF;
constexpr uint16_t kFirstFixedTile = 0x03C0;          // from here on the tile is always in VRAM (the faces)
constexpr uint16_t kFirstPlainFixedTile = 0x03CA;     // the ones before it depend on the player's face
constexpr uint16_t kSecondTile = 0x0800;
constexpr int kBufferTileShift = 10;
constexpr data::Ref kFaceTiles = data::Name::SpritesFaceTiles, kFixedTiles = data::Name::SpritesFixedTiles;
constexpr uint16_t kFixedTileMask = 0x0F, kFixedLowerRow = 0x0020;
constexpr uint8_t kLowerRowTiles = 0x40;

constexpr uint16_t kFirstEffect = 0x8400;             // the objects before it are the players
constexpr uint16_t kPlayerFirstSlot = 0x14, kEffectFirstSlot = 0x20, kEffectFirstSlotBattle = 0x50;
constexpr uint16_t kBattleFirstSlot = 0x30, kSlotsPerPlayer = 8;

bool in_battle() { return g_state->mode.flags & game_mode::Battle; }
bool in_world_4() { return (g_state->stage.number & 0xF0) == 0x40; }
bool on_boss_stage() { return (g_state->stage.number & 0x0F) == 7; }

// One piece of a picture, 5 bytes in ROM.
struct Piece {
    int8_t dx, dy;
    uint8_t attributes, flags, tile;

    static constexpr uint16_t kBytes = 5;
    static constexpr uint8_t kLarge = 0x80;           // flags
    explicit Piece(uint32_t at)
        : dx(int8_t(wram::rom8(at))), dy(int8_t(wram::rom8(at + 1))), attributes(wram::rom8(at + 2)),
          flags(wram::rom8(at + 3)), tile(wram::rom8(at + 4)) {}
    uint16_t picture_tile() const { return uint16_t((flags & 0x0F) << 8 | tile); }
};

// The pieces of an object's picture.
class Picture {
public:
    explicit Picture(const Object &o) : object_(o), at_(o->picture), count_(wram::rom8(at_)) {
        at_ = next(at_, 1);
    }
    template <class Draw>
    void for_each(Draw draw) const {
        uint32_t at = at_;
        int left = count_;
        do {                               // (there is always one)
            draw(Piece(at));
            at = next(at, Piece::kBytes);
        } while (--left);
    }

    // The tile list of a new picture.
    void list_tiles() const {
        uint32_t at = at_;
        uint16_t *entry = object_->picture_tiles;
        for (int n = count_; n > 0; n--, at = next(at, Piece::kBytes)) {
            const Piece piece(at);
            *entry++ = uint16_t((piece.flags & 0x7F) << 8 | piece.tile);
        }
        *entry = kListEnd;
    }

private:
    static uint32_t next(uint32_t at, uint16_t bytes) { return (at & 0xFF0000) | uint16_t(at + bytes); }

    const Object &object_;
    uint32_t at_;
    int count_;
};

// The next slot from this one on that no object took this frame.
int take_free_slot(int slot) {
    bool *const taken = g_state->graphics.taken;
    while (slot < kSlots && taken[slot]) ++slot;
    if (slot < kSlots) taken[slot] = true;
    return slot;
}

// C0:A056  The object's palette instead of the piece's own.
uint8_t with_palette(const Object &o, uint8_t attributes) {
    const uint16_t palette = o->palette;
    return palette & 0x8000 ? attributes : uint8_t((attributes & ~kPaletteBits) | palette << 1);
}

// C0:A02D with 9FFB  The attributes as the piece gives them.
uint8_t own_attributes(const Object &o, const Piece &piece) {
    uint8_t attributes = piece.attributes | (piece.flags & kHighTiles);
    const bool in_front = on_boss_stage() && (o->status & kInFront);
    if (!in_battle() && (in_world_4() || in_front)) attributes |= kPriorityBits;
    return with_palette(o, attributes);
}

// C0:9DBB  Where a tile that is always in VRAM lies.
uint8_t fixed_tile(const Object &o, uint16_t listed) {
    const bool face = (listed & kPictureTile) < kFirstPlainFixedTile;
    const uint16_t tile = face ? wram::rom16(kFaceTiles + uint8_t(o->bomb_kind << 1)) : listed;
    const uint8_t at = wram::rom8(kFixedTiles + (tile & kFixedTileMask));
    return listed & kFixedLowerRow ? uint8_t((at & 0x0F) | kLowerRowTiles) : at;
}

// C0:9E15
uint8_t copied_attributes(const Object &o, const Piece &piece) {
    uint8_t attributes = piece.attributes & uint8_t(~kHighTiles);
    if (in_world_4() && !on_boss_stage()) attributes |= kPriorityBits;
    return with_palette(o, attributes);
}

// The tile the piece's picture tile was copied to.
uint8_t copied_tile(const Object &o, const Piece &piece) {
    const uint16_t *entry = o->picture_tiles;
    while ((*entry & kPictureTile) != piece.picture_tile()) entry++;
    const uint16_t listed = *entry;
    const bool fixed = (listed & kPictureTile) >= kFirstFixedTile;
    return fixed ? fixed_tile(o, listed) : uint8_t(listed >> kBufferTileShift);
}

bool is_hidden(const Object &o) { return o->flags & kHidden; }

// C0:A077, A0B8
void put_piece(const Object &o, int slot, const Piece &piece, uint8_t tile, uint8_t attributes) {
    if (is_hidden(o) || slot >= kSlots) return;
    put(g_state->graphics.sprites[slot], uint16_t(o->x + piece.dx), uint16_t(o->y + piece.dy), tile,
        attributes, piece.flags & Piece::kLarge);
}

// C0:9F9A  A player that falls is behind everything.
uint8_t behind_if_falling(const Object &o, uint8_t attributes) {
    const uint16_t status = o->status;
    const bool behind = (status & kLocked) && (status & kSinking) && !(status & kSunk);
    return behind ? attributes & uint8_t(~kPriorityBits) : attributes;
}

// C0:9E05
void draw_copied_piece(const Object &o, int slot, const Piece &piece) {
    put_piece(o, slot, piece, copied_tile(o, piece), behind_if_falling(o, copied_attributes(o, piece)));
}

// C0:9F8E
void draw_own_piece(const Object &o, int slot, const Piece &piece) {
    put_piece(o, slot, piece, piece.tile, behind_if_falling(o, own_attributes(o, piece)));
}

// C1:4E1E  The tile and the attributes (its ninth bit) count from the enemy's base tile.
void draw_enemy_piece(const Object &o, int slot, const Piece &piece) {
    const uint16_t tile = uint16_t((own_attributes(o, piece) << 8 | piece.tile) + o->base_tile);
    put_piece(o, slot, piece, uint8_t(tile), uint8_t(tile >> 8));
}

// C0:9F2F  Each player has room for two large tiles: its first copied one, and the others.
void assign_buffer_tiles(const Object &o) {
    const uint16_t player = uint16_t((o.ptr() & 0x7FFF) << 4);
    uint16_t place = 0;
    for (uint16_t *entry = o->picture_tiles; !(*entry & 0x8000); entry++) {
        if (*entry >= kFirstFixedTile) continue;
        *entry |= uint16_t(player | place);
        place = kSecondTile;
    }
}

// C0:9E7D, 9EA0, 9EDA  A large tile is two rows of two tiles, 16 tiles apart.
void copy_tiles(const Object &o) {
    constexpr int kTileBytes = 0x20;
    for (uint16_t *entry = o->picture_tiles; !(*entry & 0x8000); entry++) {
        const uint16_t listed = *entry, tile = listed & kPictureTile;
        if (tile >= kFirstFixedTile) continue;
        const uint32_t from = kTileSource + tile * kTileBytes;
        uint16_t *const to = g_state->graphics.players_tiles + (listed >> kBufferTileShift) * GraphicsState::kTileWords;
        for (int row : {0, 16})
            for (int i = 0; i < 2 * GraphicsState::kTileWords; i++)
                to[row * GraphicsState::kTileWords + i] = wram::rom16(from + row * kTileBytes + 2 * i);
    }
    g_state->graphics.players_tiles_changed = true;
}

void draw_effect(const Object &o) {
    int slot = o->slot_group ? 0 : in_battle() ? kEffectFirstSlotBattle : kEffectFirstSlot;
    Picture(o).for_each([&](const Piece &piece) {
        slot = take_free_slot(slot);
        draw_own_piece(o, slot, piece);
    });
}

}  // namespace

void clear() {
    for (video::Sprite &sprite : g_state->graphics.sprites) sprite.shown = false;
    for (bool &taken : g_state->graphics.taken) taken = false;
}

void put(video::Sprite &sprite, uint16_t x, uint16_t y, uint8_t tile, uint8_t attributes, bool large) {
    sprite.shown = true;
    sprite.x = int16_t((x & 0xFF) - (x & 0x100));
    sprite.y = uint8_t(y - 1);
    sprite.tile = uint16_t(tile | (attributes & 1) << 8);
    sprite.palette = attributes >> 1 & 7;
    sprite.priority = attributes >> 4 & 3;
    sprite.mirrored_x = attributes & 0x40;
    sprite.mirrored_y = attributes & 0x80;
    sprite.large = large;
}

void send() { std::copy_n(g_state->graphics.sprites, kSlots, core::picture().sprites); }

void draw_player(const Object &o) {
    const uint16_t state = o->state;
    if (!(state & kLive) || (state & kOffScreen)) return;
    if (o.ptr() >= kFirstEffect) return draw_effect(o);

    if (o->picture_flags & kNewPicture) {
        o->picture_flags &= uint16_t(~kNewPicture);
        Picture(o).list_tiles();
        assign_buffer_tiles(o);
        copy_tiles(o);
    }
    const Picture picture(o);
    if (in_battle()) {
        int slot = o->slot_group;                     // its block: share_out_player_slots
        picture.for_each([&](const Piece &piece) { draw_copied_piece(o, slot++, piece); });
    } else {
        int slot = kPlayerFirstSlot;
        picture.for_each([&](const Piece &piece) {
            slot = take_free_slot(slot);
            draw_copied_piece(o, slot, piece);
        });
    }
}

void draw_enemy(const Object &o) {
    const uint16_t state = o->state;
    if (!(state & kLive) || (state & kOffScreen)) return;
    int slot = wram::rom16(kFirstSlots + uint16_t(o->slot_group * 2));
    Picture(o).for_each([&](const Piece &piece) {
        slot = take_free_slot(slot);
        draw_enemy_piece(o, slot, piece);
    });
}

void sort_by_low_byte(uint16_t *list) {
    for (int i = 0; list[i] != kListEnd; i++)
        for (int j = i + 1; list[j] != kListEnd; j++)
            if ((list[j] & 0xFF) > (list[i] & 0xFF)) std::swap(list[i], list[j]);
}

namespace {
// An object in the order they are drawn in: by its y.
uint16_t in_order(const Object &o) { return uint16_t(o.ptr() | (o->y & 0xFF)); }
Object ordered(uint16_t entry) { return Object(entry & 0xFF00); }
}  // namespace

void draw_all() {
    std::vector<uint16_t> order;
    for (const Object &o : object_list::all()) order.push_back(in_order(o));
    order.push_back(kListEnd);
    sort_by_low_byte(order.data());
    order.pop_back();
    for (uint16_t entry : order) {
        const Object o = ordered(entry);
        const bool enemy = o->kind & 0xF0;
        if (!enemy) draw_player(o);
        else if (!(o->flags & kDormant)) draw_enemy(o);
    }
}

void share_out_player_slots() {
    uint16_t order[kPlayers + 1];
    for (int n = 0; n < kPlayers; n++) order[n] = in_order(Object(uint16_t((0x80 + n) << 8)));
    order[kPlayers] = kListEnd;
    sort_by_low_byte(order);
    for (int i = 0; i < kPlayers; i++) ordered(order[i])->slot_group = uint16_t(kBattleFirstSlot + i * kSlotsPerPlayer);
}

}  // namespace sprites
