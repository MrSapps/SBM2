// Drawing the objects: see sprites.hpp.
#include "sprites.hpp"

#include <initializer_list>

#include "dead_scratch.h"
#include "tiles.hpp"
#include "wram.hpp"

namespace sprites {
namespace {

namespace addr = wram::addr;

constexpr int kBufferSlots = 128;
constexpr uint32_t kSlotTaken = 0x7E2000;             // a word a slot
constexpr uint32_t kObjectList = 0x7E2620;            // the live objects, kListEnd-ended
constexpr uint32_t kDrawList = 0x7E2A70;              // object | y on the screen, kListEnd-ended
constexpr uint16_t kListEnd = 0xFFFF;
constexpr uint32_t kTileBuffer = 0x7E7800;            // the players' tiles, sent up in the NMI ...
constexpr uint32_t kTilesDirty = 0xBB;                // ... when this is kDirty
constexpr uint8_t kDirty = 0x80;
constexpr uint32_t kTileSource = 0xC50000;
constexpr uint32_t kFirstSlots = 0xC5D862;            // of an enemy, by its slot group

// Object fields.
constexpr uint16_t kPalette = 0x06;                   // negative: the pieces' own
constexpr uint16_t kSlotGroup = 0x08;
constexpr uint16_t kPictureFlags = 0x0E;
constexpr uint16_t kFace = 0x42;
constexpr uint16_t kPicture = 0x79;                   // 24-bit pointer: a count, then the pieces
constexpr uint16_t kPiecesLeft = 0x7C;
// The piece drawn last.
constexpr uint16_t kSlot = 0x80, kPieceX = 0x82, kPieceY = 0x84, kPieceAttributes = 0x86, kPieceTile = 0x87;
constexpr uint16_t kBaseTile = 0x88;                  // enemies: added to tile and attributes
constexpr uint16_t kTileList = 0x88;                  // players: a word a piece, negative after the last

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
constexpr uint32_t kFaceTiles = 0xC5FC17, kFixedTiles = 0xC5FC07;
constexpr uint16_t kFixedTileMask = 0x0F, kFixedLowerRow = 0x0020;
constexpr uint8_t kLowerRowTiles = 0x40;

constexpr uint16_t kFirstEffect = 0x8400;             // the objects before it are the players
constexpr uint16_t kPlayerFirstSlot = 0x14, kEffectFirstSlot = 0x20, kEffectFirstSlotBattle = 0x50;
constexpr uint16_t kBattleFirstSlot = 0x30, kSlotsPerPlayer = 8;
constexpr int kPlayers = 4;

bool in_battle() { return wram::u16(addr::GameModeFlags) & game_mode::Battle; }
bool in_world_4() { return (wram::u16(addr::CurrentStage) & 0xF0) == 0x40; }
bool on_boss_stage() { return (wram::u16(addr::CurrentStage) & 0x0F) == 7; }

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

// Goes through the pieces of an object's picture; the object counts the ones left.
class Picture {
public:
    explicit Picture(const Object &o) : object_(o), at_(wram::ptr24(o.base() + kPicture)) {
        object_.u16(kPiecesLeft) = wram::rom8(at_);
        at_ = next(at_, 1);
    }
    int count() const { return object_.u16(kPiecesLeft); }
    template <class Draw>
    void for_each(Draw draw) {
        for (;;) {
            draw(Piece(at_));
            at_ = next(at_, Piece::kBytes);
            const uint16_t left = object_.u16(kPiecesLeft) - 1;
            if (!left) return;
            object_.u16(kPiecesLeft) = left;
        }
    }

    // The tile list of a new picture.
    void list_tiles() const {
        uint32_t at = at_;
        uint16_t entry = kTileList;
        for (int n = count(); n > 0; n--, at = next(at, Piece::kBytes), entry += 2) {
            const Piece piece(at);
            object_.u16(entry) = uint16_t((piece.flags & 0x7F) << 8 | piece.tile);
        }
        object_.u16(entry) = kListEnd;
    }

private:
    static uint32_t next(uint32_t at, uint16_t bytes) { return (at & 0xFF0000) | uint16_t(at + bytes); }

    const Object &object_;
    uint32_t at_;
};

// The slot after the object's current one that no object took this frame.
void take_free_slot(const Object &o) {
    auto slot = o.u16(kSlot);
    while (wram::u16(kSlotTaken + uint16_t(slot * 2))) ++slot;
    wram::u16(kSlotTaken + uint16_t(slot * 2)) = 0xFFFF;
}

// C0:A077
void place(const Object &o, const Piece &piece) {
    o.u16(kPieceX) = uint16_t(o.u16(Object::X) + piece.dx);
    o.u16(kPieceY) = uint16_t(o.u16(Object::Y) + piece.dy);
}

// C0:A056  The object's palette instead of the piece's own.
void set_palette(const Object &o) {
    const uint16_t palette = o.u16(kPalette);
    if (palette & 0x8000) return;
    auto attributes = o.u8(kPieceAttributes);
    attributes = uint8_t((attributes & ~kPaletteBits) | palette << 1);
}

// C0:A02D with 9FFB  Attributes and tile as the piece gives them.
void set_own_tile(const Object &o, const Piece &piece) {
    uint8_t attributes = piece.attributes | (piece.flags & kHighTiles);
    const bool in_front = on_boss_stage() && (o.u16(Object::Status) & kInFront);
    if (!in_battle() && (in_world_4() || in_front)) attributes |= kPriorityBits;
    o.u8(kPieceAttributes) = attributes;
    o.u8(kPieceTile) = piece.tile;
    set_palette(o);
}

// C0:9DBB  Where a tile that is always in VRAM lies.
uint8_t fixed_tile(const Object &o, uint16_t listed) {
    const bool face = (listed & kPictureTile) < kFirstPlainFixedTile;
    const uint16_t tile = face ? wram::rom16(kFaceTiles + uint8_t(o.u8(kFace) << 1)) : listed;
    const uint8_t at = wram::rom8(kFixedTiles + (tile & kFixedTileMask));
    return listed & kFixedLowerRow ? uint8_t((at & 0x0F) | kLowerRowTiles) : at;
}

// C0:9E15  Attributes, and the tile the piece's picture tile was copied to.
void set_copied_tile(const Object &o, const Piece &piece) {
    uint8_t attributes = piece.attributes & uint8_t(~kHighTiles);
    if (in_world_4() && !on_boss_stage()) attributes |= kPriorityBits;
    o.u8(kPieceAttributes) = attributes;

    uint16_t entry = kTileList;
    while ((o.u16(entry) & kPictureTile) != piece.picture_tile()) entry += 2;
    const uint16_t listed = o.u16(entry);
    const bool fixed = (listed & kPictureTile) >= kFirstFixedTile;
    o.u8(kPieceTile) = fixed ? fixed_tile(o, listed) : uint8_t(listed >> kBufferTileShift);
    set_palette(o);
}

// C0:A0B8  The slot's two bits in the buffer's high table: x bit 8 and the size.
void set_high_bits(const Object &o, const Piece &piece) {
    const uint16_t slot = o.u16(kSlot);
    const int shift = 2 * (slot & 3);
    const int bits = ((o.u16(kPieceX) >> 8) & 1) | (piece.flags & Piece::kLarge ? 2 : 0);
    auto high = wram::u8(addr::OamHigh + (slot & 0xFF) / 4);
    high = uint8_t((high & ~(3 << shift)) | bits << shift);
}

struct BufferEntry {
    uint32_t at;
    explicit BufferEntry(const Object &o) : at(addr::OamBuffer + uint16_t(o.u16(kSlot) * 4)) {}
    void write(const Object &o) const {
        wram::u8(at) = uint8_t(o.u8(kPieceX));
        wram::u8(at + 1) = uint8_t(o.u8(kPieceY));
        wram::u8(at + 2) = uint8_t(o.u8(kPieceTile));
        wram::u8(at + 3) = uint8_t(o.u8(kPieceAttributes));
    }
    wram::Ref<uint8_t> attributes() const { return wram::u8(at + 3); }
};

bool is_hidden(const Object &o) { return o.u16(Object::Flags) & kHidden; }

// C0:9F9A
void write_to_buffer(const Object &o) {
    if (is_hidden(o)) return;
    const BufferEntry entry(o);
    entry.write(o);
    const uint16_t status = o.u16(Object::Status);
    const bool behind = (status & kLocked) && (status & kSinking) && !(status & kSunk);
    if (behind) entry.attributes() &= uint8_t(~kPriorityBits);
}

// C0:9E05
void draw_copied_piece(const Object &o, const Piece &piece) {
    place(o, piece);
    set_copied_tile(o, piece);
    set_high_bits(o, piece);
    write_to_buffer(o);
}

// C0:9F8E
void draw_own_piece(const Object &o, const Piece &piece) {
    place(o, piece);
    set_own_tile(o, piece);
    set_high_bits(o, piece);
    write_to_buffer(o);
}

// C1:4E1E  The tile and the attributes (its ninth bit) count from the enemy's base tile.
void draw_enemy_piece(const Object &o, const Piece &piece) {
    place(o, piece);
    set_own_tile(o, piece);
    set_high_bits(o, piece);
    if (is_hidden(o)) return;
    const uint16_t tile = uint16_t((o.u8(kPieceAttributes) << 8 | o.u8(kPieceTile)) + o.u16(kBaseTile));
    o.u8(kPieceTile) = uint8_t(tile);
    o.u8(kPieceAttributes) = uint8_t(tile >> 8);
    BufferEntry(o).write(o);
}

// C0:9F2F  Each player has room for two large tiles: its first copied one, and the others.
void assign_buffer_tiles(const Object &o) {
    const uint16_t player = uint16_t((o.ptr() & 0x7FFF) << 4);
    uint16_t place = 0;
    for (uint16_t entry = kTileList; !(o.u16(entry) & 0x8000); entry += 2) {
        if (o.u16(entry) >= kFirstFixedTile) continue;
        o.u16(entry) |= uint16_t(player | place);
        place = kSecondTile;
    }
}

// C0:9E7D, 9EA0, 9EDA  A large tile is two rows of two tiles, 16 tiles apart.
void copy_tiles(const Object &o) {
    constexpr uint16_t kTileBytes = 0x20, kRow = 16 * kTileBytes, kRowBytes = 2 * kTileBytes;
    for (uint16_t entry = kTileList; !(o.u16(entry) & 0x8000); entry += 2) {
        const uint16_t listed = o.u16(entry), tile = listed & kPictureTile;
        if (tile >= kFirstFixedTile) continue;
        const uint32_t from = kTileSource + tile * kTileBytes;
        const uint32_t to = kTileBuffer + (listed >> kBufferTileShift) * kTileBytes;
        for (uint16_t row : {uint16_t(0), kRow})
            for (uint16_t i = 0; i < kRowBytes; i++) wram::u8(to + row + i) = wram::rom8(from + row + i);
    }
    wram::u8(kTilesDirty) = kDirty;
}

void draw_effect(const Object &o) {
    Picture picture(o);
    o.u16(kSlot) = o.u16(kSlotGroup) ? 0 : in_battle() ? kEffectFirstSlotBattle : kEffectFirstSlot;
    picture.for_each([&](const Piece &piece) {
        take_free_slot(o);
        draw_own_piece(o, piece);
    });
}

}  // namespace

void clear() {
    for (int slot = 0; slot < kBufferSlots; slot++) {
        wram::u16(addr::OamBuffer + slot * 4) = 0xE0FF;   // x $FF, y $E0: below the screen
        wram::u16(kSlotTaken + slot * 4) = 0;
        wram::u16(kSlotTaken + slot * 4 + 2) = 0;
    }
}

void upload() {
    constexpr uint16_t kSpriteAddress = 0x2102, kDmaChannel4 = 0x4340, kDmaStart = 0x420B;
    constexpr uint8_t kToOneRegister = 0x00, kSpritePort = 0x04, kChannel4 = 0x10;
    constexpr uint16_t kBytes = kBufferSlots * 4 + kBufferSlots / 4;   // (the last ones: x bit 8 and the size)
    const auto reg = [](uint16_t r, uint8_t v) { WriteLong8(uint32_t(g_cpu->db) << 16 | r, v); };
    reg(kSpriteAddress, 0);
    reg(kSpriteAddress + 1, 0);
    reg(kDmaChannel4 + 0, kToOneRegister);
    reg(kDmaChannel4 + 1, kSpritePort);
    reg(kDmaChannel4 + 2, uint8_t(addr::OamBuffer));
    reg(kDmaChannel4 + 3, uint8_t(addr::OamBuffer >> 8));
    reg(kDmaChannel4 + 4, uint8_t(addr::OamBuffer >> 16));
    reg(kDmaChannel4 + 5, uint8_t(kBytes));
    reg(kDmaChannel4 + 6, uint8_t(kBytes >> 8));
    reg(kDmaStart, kChannel4);
}

void draw_player(const Object &o) {
    const uint16_t state = o.u16(Object::State);
    if (!(state & kLive) || (state & kOffScreen)) return;
    if (o.ptr() >= kFirstEffect) return draw_effect(o);

    if (o.u16(kPictureFlags) & kNewPicture) {
        o.u16(kPictureFlags) &= uint16_t(~kNewPicture);
        Picture(o).list_tiles();
        assign_buffer_tiles(o);
        copy_tiles(o);
    }
    Picture picture(o);
    if (in_battle()) {
        o.u16(kSlot) = o.u16(kSlotGroup);                 // its block: share_out_player_slots
        picture.for_each([&](const Piece &piece) {
            draw_copied_piece(o, piece);
            ++o.u16(kSlot);
        });
    } else {
        o.u16(kSlot) = kPlayerFirstSlot;
        picture.for_each([&](const Piece &piece) {
            take_free_slot(o);
            draw_copied_piece(o, piece);
        });
    }
}

void draw_enemy(const Object &o) {
    const uint16_t state = o.u16(Object::State);
    if (!(state & kLive) || (state & kOffScreen)) return;
    Picture picture(o);
    o.u16(kSlot) = wram::rom16(kFirstSlots + uint16_t(o.u16(kSlotGroup) * 2));
    picture.for_each([&](const Piece &piece) {
        take_free_slot(o);
        draw_enemy_piece(o, piece);
    });
}

void sort_draw_list() {
    auto entry = [](int i) { return wram::u16(kDrawList + 2 * i); };
    for (int i = 0; entry(i) != kListEnd; i++)
        for (int j = i + 1; entry(j) != kListEnd; j++) {
            const uint16_t front = entry(i), other = entry(j);
            if ((other & 0xFF) <= (front & 0xFF)) continue;
            entry(i) = other;
            entry(j) = front;
        }
}

void draw_all() {
    int n = 0;
    for (;; n++) {
        const uint16_t p = wram::u16(kObjectList + 2 * n);
        wram::u16(kDrawList + 2 * n) = p == kListEnd ? kListEnd : uint16_t(p | (Object(p).u16(Object::Y) & 0xFF));
        if (p == kListEnd) break;
    }
    sort_draw_list();
    for (int i = 0; i < n; i++) {
        const Object o(wram::u16(kDrawList + 2 * i) & 0xFF00);
        const bool enemy = o.u16(Object::Kind) & 0xF0;
        if (!enemy) draw_player(o);
        else if (!(o.u16(Object::Flags) & kDormant)) draw_enemy(o);
    }
}

void share_out_player_slots() {
    for (int n = 0; n < kPlayers; n++) {
        const Object o(uint16_t(addr::Player1 + n * 0x100));
        wram::u16(kDrawList + 2 * n) = uint16_t(o.ptr() | (o.u16(Object::Y) & 0xFF));
    }
    wram::u16(kDrawList + 2 * kPlayers) = kListEnd;
    sort_draw_list();
    for (int i = 0; i < kPlayers; i++) {
        const Object o(wram::u16(kDrawList + 2 * i) & 0xFF00);
        o.u16(kSlotGroup) = uint16_t(kBattleFirstSlot + i * kSlotsPerPlayer);
    }
}

}  // namespace sprites

// ---- hook adapters: the callers load their own registers next ----

namespace {
void leave() {
    dead_scratch_poison(DEAD_SPRITES);
    SetM8(0);
    Ret_RTL();
}
Object current_object() { return Object(wram::u16(0x6A)); }
}  // namespace

extern "C" void Sprites_Clear(void) { sprites::clear(); SetM8(0); Ret_RTL(); }                  // C0:20FA
extern "C" void Sprites_DrawAll(void) { sprites::draw_all(); dead_scratch_poison(DEAD_DRAW_ORDER); leave(); }                       // C1:0F10
extern "C" void Sprites_DrawPlayer(void) { sprites::draw_player(current_object()); leave(); }   // C0:9C7B
extern "C" void Sprites_DrawEnemy(void) { sprites::draw_enemy(current_object()); leave(); }     // C1:4DBB
extern "C" void Sprites_ShareOutPlayerSlots(void) { sprites::share_out_player_slots(); dead_scratch_poison(DEAD_DRAW_ORDER); SetM8(0); Ret_RTL(); }   // C0:2821
extern "C" void Sprites_SortDrawList(void) { sprites::sort_draw_list(); SetM8(0); Ret_RTL(); }  // C0:28A7
