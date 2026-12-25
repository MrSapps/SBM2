// The blocks of a stage that change while it is played: see blocks.hpp.
#include "blocks.hpp"

#include "bombs.hpp"
#include "dead_scratch.h"
#include "objects.hpp"
#include "player.hpp"
#include "wram.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "thrown.hpp"
#include "tiles.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// Dissolving blocks: the pictures of a type, by byte offset; kDissolved ends them.
constexpr uint16_t kDissolved = 0xFFFF;
inline uint16_t dissolving_block_gfx(uint8_t type, uint8_t offset) {
    return wram::rom16(0xC50000u + wram::rom16(0xC5F3EDu + uint8_t(type << 1)) + offset);
}
// The picture of an item lying on the floor.
inline uint16_t item_gfx(uint16_t item) { return wram::rom16(0xC5F205u + uint16_t(item << 1)); }
// Soft blocks that grow back: whether a stage has them, the pictures by byte offset (kGrown: the last
// one was shown), and the frames to the next block by a random even number.
constexpr uint16_t kGrown = 0x8000;
inline bool blocks_grow_back(uint16_t stage) { return wram::rom16(0xC5E2A6u + uint16_t(stage << 1)); }
inline uint16_t growing_block_gfx(uint16_t offset) { return wram::rom16(0xC5E386u + offset); }
inline uint16_t regrowth_delay(uint16_t random) { return wram::rom16(0xC5E366u + random); }
// The closing arena: the order its places are filled in, the pictures of a falling block (kLanded: the
// last one was shown), and the floor cells of arena 3 that change.
constexpr uint8_t kLastPlace = 0xFF, kSecretOnly = 0xFE;
constexpr uint16_t kLanded = 0x8000;
inline uint8_t closing_place(uint16_t i) { return wram::rom8(0xC5E1C9u + i); }
inline uint16_t falling_block_gfx(uint16_t i) { return wram::rom16(0xC5E25Au + uint16_t(i << 1)); }
// Every cell of the arena, by byte offset (bit 15 ends the list).
inline uint16_t arena_cell(uint16_t offset) { return wram::rom16(0xC5D46Au + offset); }
// Arena 2: which players belong together, by the pairs that touch: four bits a player, 0 alone, 1 or 2 its crowd.
constexpr uint32_t kClosingFloorFrames = 0xC5E264;
inline uint16_t closing_floor_cell(uint16_t i) { return wram::rom16(0xC5E286u + i * 2u); }
inline uint16_t closing_floor_gfx(uint16_t i) { return wram::rom16(0xC5E296u + i * 2u); }
}  // namespace rom

namespace addr = wram::addr;

namespace blocks {
namespace {

constexpr uint16_t kRecordSize = 0x10;
constexpr uint16_t kListEnd = 0xFFFF;
constexpr uint16_t kSolidBlock = 0xC1;          // tile and floor code of a block nothing breaks
// The cell looked at last. Not just a temporary: a bomb thrown off its cell takes this word along in its
// record (thrown.cpp, kSlidingWord).
constexpr uint32_t kCellLookedAt = 0x52;

bool odd_frame() { return wram::u16(addr::NmiFrames) & 1; }
uint16_t stage_number() { return wram::u16(addr::CurrentStage); }
bool in_battle() { return wram::u16(addr::GameModeFlags) & game_mode::Battle; }

// The first live object `matches` accepts.
template <class Matches>
std::optional<Object> find_object(Matches matches) {
    for (uint32_t entry = addr::ObjectList;; entry += 2) {
        const uint16_t p = wram::u16(entry);
        if (p == kListEnd) return std::nullopt;
        if (matches(Object(p))) return Object(p);
    }
}

void centre_on(const Object &o, uint16_t cell) {
    const stage::CellCentre at = stage::Map::centre(cell);
    o.u16(Object::X) = at.x;
    o.u16(Object::Y) = at.y;
}

// C0:D7F3, C1:03D2  A bomb that lies on `cell` disappears without going off, and its owner may place
// another one.
void swallow_bomb(uint16_t cell) {
    if (wram::tile(cell) != tile::BombTicking) return;
    for (int i = 0; auto bomb = bombs::listed(i); i++) {
        if (bomb->cell() != cell) continue;
        if (!bomb->ticking()) return;
        bomb->state() = 0;
        player::Player::numbered(bomb->owner()).bomb_went_off();
        return;
    }
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// Dissolving blocks

namespace {
constexpr uint32_t kDissolving = 0x7F0000;
constexpr int kMaxDissolving = 32;
constexpr uint8_t kPassableType = 4;            // this type can be walked on while it dissolves
constexpr uint16_t kPassableTile = 0x41;

// What the blocks hide. A stage has {cell, item} pairs, a battle just the pictures of the items to come.
constexpr uint32_t kHiddenItems = 0x7E3C48;
constexpr uint16_t kItemTaken = 0x4000;
constexpr uint16_t kNoBattleItem = 0x8000;
constexpr uint16_t kHidesNothing = 0x0100;      // graphics bit of a battle's block

constexpr uint16_t kHiddenUnder = 0x38;         // an object's field: the cell of the block it waits under
constexpr uint16_t kWaitsHidden = 0x4000, kFlashes = 0x0020, kKeptFlags = 0x1FFF;
constexpr uint16_t kFlashTime = 0xB9;
constexpr uint8_t kComesOut = 0x80;             // frames it flashes
}  // namespace

bool DissolvingBlock::on(uint16_t cell) {
    for (uint32_t at = kDissolving;; at += 0x10) {
        const DissolvingBlock block(at);
        if (!block.live()) return false;          // (a free record ends the search)
        if (block.cell() == cell) return true;
    }
}

// (It steps by half a record, so it may take the second half of one for a free record.)
std::optional<DissolvingBlock> DissolvingBlock::start(uint16_t on_cell, uint16_t gfx_index, uint16_t looked_at, uint8_t of_type) {
    constexpr uint16_t kStep = 8;                 // (half a record: the original looks in between them too)
    constexpr uint8_t kDelay = 3;
    for (int i = 0; i < kMaxDissolving; i++) {
        const DissolvingBlock record(kDissolving + uint32_t(i * kStep));
        if (!record.live()) {
            record.gfx() = gfx_index;
            record.cell() = on_cell;
            record.type() = of_type;
            record.frame() = 0;
            record.delay() = kDelay;
            record.wait() = 0;
            return record;
        }
        if (record.gfx() == looked_at) return std::nullopt;
    }
    return std::nullopt;
}

void DissolvingBlock::start_pushed(uint16_t cell, uint16_t gfx, uint16_t looked_at) {
    constexpr uint8_t kSoftBlockType = 2;
    start(cell, gfx, looked_at, kSoftBlockType);
}

void DissolvingBlock::start_trap(uint16_t cell, uint16_t gfx, uint16_t looked_at, int number) {
    constexpr uint8_t kTrapType = 4;
    constexpr int kPaletteStep = 4;
    if (const auto trap = start(cell, gfx, looked_at, kTrapType)) trap->attributes() = uint16_t((number + 1) * kPaletteStep);
}

int DissolvingBlock::update_all() {
    if (!odd_frame()) return 0;
    int count = 0;
    for (int i = 0; i < kMaxDissolving; i++) {
        const DissolvingBlock block(kDissolving + i * kRecordSize);
        if (!block.live()) continue;
        block.update();
        count++;
    }
    return count;
}

void DissolvingBlock::update() const {
    wram::tile(cell()) = type() == kPassableType ? kPassableTile : tile::SoftBlock;
    if (wram::cell_item(cell()) == kSolidBlock) { gone(); return; }
    if (wait() > 1) { --wait(); return; }
    wait() = delay();
    const uint16_t picture = rom::dissolving_block_gfx(type(), frame());
    frame() += 2;
    if (picture == rom::kDissolved) { gone(); return; }
    const uint16_t attr = attributes();
    wram::tile_gfx(gfx()) = uint16_t(picture | attr << 8 | attr >> 8);
}

void DissolvingBlock::gone() const {
    if (in_battle()) {
        if (!show_battle_item()) stage::Map::restore(cell(), gfx());
        free();
        return;
    }
    show_hidden_item();
    free();
    let_hidden_object_out();
}

bool DissolvingBlock::show_battle_item() const {
    if (wram::tile_gfx(gfx()) & kHidesNothing) return false;
    uint32_t entry = kHiddenItems;
    while (wram::u16(entry) == 0) entry += 2;
    const uint16_t picture = wram::u16(entry);
    if (picture == kListEnd) return false;
    wram::u16(entry) = 0;
    if (picture & kNoBattleItem) return false;
    wram::tile_gfx(gfx()) = picture;
    wram::tile(cell()) = tile::Item;
    return true;
}

void DissolvingBlock::show_hidden_item() const {
    uint32_t entry = kHiddenItems;
    while (!(wram::u16(entry) & 0x8000) && wram::u16(entry) != cell()) entry += 4;
    const bool found = !(wram::u16(entry) & 0x8000);
    if (found) wram::u16(kCellLookedAt) = cell();
    const uint16_t item = wram::u16(entry + 2);
    if (!found || (item & kItemTaken)) {
        stage::Map::restore(cell(), gfx());
        return;
    }
    wram::u16(entry + 2) = item | kItemTaken;
    wram::tile(cell()) = tile::Item;
    const stage::CellCentre at = stage::Map::centre(cell());
    wram::tile_gfx(stage::Map::gfx_index_at(at.x, at.y)) = rom::item_gfx(item);
}

void DissolvingBlock::let_hidden_object_out() const {
    const uint16_t under = cell();
    auto hidden = find_object([under](Object o) {
        return o.u16(kHiddenUnder) == under && (o.u16(Object::Flags) & kWaitsHidden);
    });
    if (!hidden) return;
    hidden->u16(Object::Flags) = uint16_t((hidden->u16(Object::Flags) & kKeptFlags) | kFlashes);
    hidden->u8(kFlashTime) = kComesOut;
    centre_on(*hidden, under);
}

// ---------------------------------------------------------------------------------------------
// Animated cells

namespace {
constexpr uint32_t kAnimatedCells = 0x7E3D88;
constexpr int kMaxAnimatedCells = 16;
constexpr uint16_t kLoops = 0x4000;
constexpr uint16_t kBombSwallowingStage = 2;    // 1-3: its cells swallow a bomb, elsewhere they throw it off
constexpr uint16_t kPictureMask = 0x03FF, kBreakableItem = 0x020A;
}  // namespace

int AnimatedCell::update_all() {
    // (A record that ends still counts: the objects its successors make are numbered by position.)
    uint16_t live[kMaxAnimatedCells];
    int count = 0;
    for (int i = 0; i < kMaxAnimatedCells; i++)
        if (AnimatedCell(kAnimatedCells + i * kRecordSize).live()) live[count++] = uint16_t(i);
    for (int n = 0; n < count; n++)
        AnimatedCell(kAnimatedCells + live[n] * kRecordSize).update(uint16_t(n * 2));
    return count;
}

std::optional<AnimatedCell> AnimatedCell::allocate() {
    for (int i = 0; i < kMaxAnimatedCells; i++) {
        const AnimatedCell record(kAnimatedCells + i * kRecordSize);
        if (!record.live()) return record;
    }
    return std::nullopt;
}

bool AnimatedCell::start_over(uint16_t on_cell) {
    for (int i = 0; i < kMaxAnimatedCells; i++) {
        const AnimatedCell record(kAnimatedCells + i * kRecordSize);
        if (!record.live() || record.cell() != on_cell) continue;
        record.wait() = 0;
        record.frame() = 0;
        return true;
    }
    return false;
}

void AnimatedCell::start(uint16_t on_cell, uint16_t gfx_index, uint32_t frames) const {
    state() = 0;
    gfx() = gfx_index;
    cell() = on_cell;
    wait() = 0;
    frame() = 0;
    for (int i = 0; i < 3; i++) wram::u8(base_ + 10 + i) = uint8_t(frames >> (8 * i));
}

void AnimatedCell::update(uint16_t tag) const {
    if (!odd_frame()) return;
    if (stage_number() != kBombSwallowingStage && wram::cell_item(cell()) == kSolidBlock) { free(); return; }
    const uint8_t left = uint8_t(wait());
    if (left > 1) { wait() = uint16_t(left - 1); return; }

    const auto next = next_frame();
    if (!next) { free(); return; }
    clear_the_cell(tag);
    wram::tile_gfx(gfx()) = next->gfx;
    wram::tile_gfx_saved(gfx()) = next->gfx;
    wram::tile(cell()) = next->tile;
    wram::cell_item(cell()) = next->tile;
    wait() = next->time;
    ++frame();
}

// The picture that is due, if there is one; at the end a looping animation starts again.
std::optional<AnimatedCell::Frame> AnimatedCell::next_frame() const {
    constexpr int kFrameSize = 8;
    for (;;) {
        const uint32_t at = table() + uint16_t(frame() * kFrameSize);
        const uint16_t picture = wram::rom16(at);
        if (picture != kListEnd) return Frame{picture, wram::rom16(at + 2), wram::rom16(at + 4)};
        if (!(state() & kLoops)) return std::nullopt;
        wait() = 0;
        frame() = 0;
    }
}

void AnimatedCell::clear_the_cell(uint16_t tag) const {
    if (stage_number() == kBombSwallowingStage) { swallow_bomb(cell()); return; }
    uint16_t code = wram::tile(cell());
    if (code == tile::Item) {
        const uint16_t picture = wram::tile_gfx(gfx()) & kPictureMask;
        if (picture == kBreakableItem) { thrown::Thrown::debris_of(cell(), gfx(), tag); return; }
        code = picture;    // (as in the original, which compares the item's picture with a tile code)
    }
    if (code != tile::BombTicking) return;
    for (int i = 0; i < bombs::kSlots; i++) {
        const bombs::Bomb bomb = bombs::Bomb::slot(i);
        if (!bomb.live() || !bomb.ticking() || bomb.cell() != cell()) continue;
        thrown::Thrown::bounce_off(bomb, tag);
        return;
    }
}

// ---------------------------------------------------------------------------------------------
// Blocks that grow back

namespace regrowth {
namespace {
// The lists of the places and their graphics indices ($0000 ends the first), 2048 words each.
constexpr uint32_t kPlaces = 0x7F0300, kPlaceGfx = 0x7F0700;
constexpr int kPlaceWords = 0x800;

// The block that grows: its graphics index (0: none), cell, offset into the pictures, and the
// frames a picture stays / has left.
constexpr uint32_t kGrowingGfx = 0x7F0B00, kGrowingCell = 0x7F0B02, kPicture = 0x7F0B04;
constexpr uint32_t kDelay = 0x7F0B06, kWait = 0x7F0B07;
constexpr uint8_t kPictureFrames = 4;

constexpr uint32_t kFramesToNext = 0x7E5D0A;
constexpr uint32_t kPlace = 0x7E5D0C;           // offset of the place looked at last
constexpr uint32_t kRush = 0x7E5D7E;            // bit 15: the next block grows at once
constexpr uint16_t kRushing = 0x8000;
constexpr uint16_t kRushPause = 0x140;          // frames between two rushes

constexpr uint32_t kRandomDelay = 0x0400, kRandomStride = 0x0402;   // two of this frame's random words
constexpr uint16_t kRandomMask = 0x1E;

bool grows_here() { return rom::blocks_grow_back(stage_number()); }
bool grows_in_rushes() { return (stage_number() & 0xF0) == 0x20; }   // world 3

// C0:D9F0  Whether something stands on `cell` or right beside it.
bool occupied(uint16_t cell) {
    return find_object([cell](Object o) {
        const uint16_t at = o.u16(Object::Cell);
        for (uint16_t step : {0x0000, 0x0002, 0xFFFE, 0x0080, 0xFF80})
            if (uint16_t(at + step) == cell) return true;
        return false;
    }).has_value();
}

bool can_grow_on(uint16_t cell) {
    wram::u16(kCellLookedAt) = cell;
    return wram::tile(cell) == tile::Empty && !occupied(cell);
}

void start_growing() {
    const uint16_t place = wram::u16(kPlace);
    wram::u16(kGrowingGfx) = wram::u16(kPlaceGfx + place);
    wram::u16(kGrowingCell) = wram::u16(kPlaces + place);
    wram::u16(kPicture) = 0;
    wram::u8(kDelay) = kPictureFrames;
    wram::u8(kWait) = 0;
}

// C0:D88F
void grow() {
    if (wram::u8(kWait) > 1) { --wram::u8(kWait); return; }
    wram::u8(kWait) = wram::u8(kDelay);
    const uint16_t picture = rom::growing_block_gfx(wram::u16(kPicture));
    wram::u16(kPicture) += 2;
    if (picture & rom::kGrown) { wram::u16(kGrowingGfx) = 0; return; }
    wram::tile_gfx(wram::u16(kGrowingGfx)) = picture;
    wram::tile(wram::u16(kGrowingCell)) = tile::SoftBlock;
    wram::blast_map(wram::u16(kGrowingCell)) = 0;
}

// C0:D98D  A rush: the first place that is free grows, the next one right after it, until none is left.
void rush() {
    wram::u16(kFramesToNext) = kRushPause;
    for (uint16_t place = 0;; place = uint16_t(place + 2)) {
        wram::u16(kPlace) = place;
        const uint16_t cell = wram::u16(kPlaces + place);
        if (!cell) { wram::u16(kRush) = 0; return; }
        if (!can_grow_on(cell)) continue;
        wram::u16(kRush) = kRushing;
        start_growing();
        return;
    }
}

// A place a random stride further on in the list; past its end the search starts over.
void grow_at_random() {
    wram::u16(kPlace) += wram::u16(kRandomStride) & kRandomMask;
    const uint16_t cell = wram::u16(kPlaces + wram::u16(kPlace));
    if (!cell) {
        wram::u16(kFramesToNext) = 0;
        wram::u16(kPlace) = 0;
        return;
    }
    if (!can_grow_on(cell)) return;
    wram::u16(kFramesToNext) = rom::regrowth_delay(wram::u16(kRandomDelay) & kRandomMask);
    start_growing();
}
}  // namespace

void list_blocks() {
    if (!grows_here()) return;
    for (int i = 0; i < kPlaceWords; i++) wram::u16(kPlaces + i * 2u) = 0;
    uint32_t count = 0;
    constexpr uint16_t kMapSize = 0x200, kCellSize = 0x10;      // pixels
    for (uint16_t y = 0; y < kMapSize; y += kCellSize)
        for (uint16_t x = 0; x < kMapSize; x += kCellSize) {
            const uint16_t cell = stage::Map::tile_under(x, y).cell;
            if (wram::tile(cell) != tile::SoftBlock || wram::cell_item(cell) != tile::Empty) continue;
            wram::u16(kPlaces + count * 2) = cell;
            wram::u16(kPlaceGfx + count * 2) = stage::Map::gfx_index_at(x, y);
            count++;
        }
}

void update() {
    if (!grows_here()) return;
    if (wram::u16(kGrowingGfx)) { grow(); return; }
    if (!(wram::u16(kRush) & kRushing) && wram::u16(kFramesToNext) > 1) { --wram::u16(kFramesToNext); return; }
    if (grows_in_rushes()) rush();
    else grow_at_random();
}

void stop_on(uint16_t cell) {
    if (wram::tile(cell) == tile::SoftBlock && wram::u16(kGrowingGfx) && wram::u16(kGrowingCell) == cell)
        wram::u16(kGrowingGfx) = 0;
}

}  // namespace regrowth

// ---------------------------------------------------------------------------------------------
// The closing arena

namespace closing_arena {
namespace {
constexpr uint32_t kState = 0x7E5D0E;
constexpr uint16_t kRunning = 0x0001, kFinished = 0x0002, kBlockFalls = 0x0004;
constexpr uint32_t kWait = 0x7E5D10;
constexpr uint32_t kNextPlace = 0x7E5D12;       // position in the order of the places
constexpr uint32_t kPicture = 0x7E5D14;         // number of the falling block's next picture
constexpr uint32_t kCell = 0x7E5D16, kGfx = 0x7E5D18;   // where it falls
constexpr uint16_t kPictureFrames = 3;

constexpr uint32_t kPlaceCells = 0x7F0B10, kPlaceGfx = 0x7F0D10;    // by the number of a place
constexpr uint16_t kNeverFilled = 0x4C;         // a tile no block falls on

constexpr uint32_t kTimeLimit = 0x7E5C54;
constexpr uint16_t kNoTimeLimit = 4;
constexpr uint32_t kTensOfSeconds = 0x7E5E06, kSeconds = 0x7E5E08;
constexpr uint32_t kSecretFound = 0x1C68;        // (password_screen.cpp) the secret password was entered

constexpr uint16_t kFloorStage = 2;             // the arena whose floor changes too
constexpr uint32_t kFloorState = 0x7E5E3C;
constexpr uint16_t kFloorChanged = 0x8000;
constexpr int kFloorCells = 8;

constexpr uint16_t kLit = 0xFFFF;
constexpr uint16_t kRight = 2, kLeft = 0xFFFE, kDown = 0x80, kUp = 0xFF80;

constexpr uint16_t kDust = 0xF100;              // the object that shows the dust
constexpr uint16_t kNewObject = 0x9000, kDustFlags = 0x0C00, kDustPalette = 6, kDustAnim = 2;
constexpr uint32_t kDustAnimations = 0xC22C80;
constexpr uint16_t kPalette = 0x06, kOwnPalette = 0x2A, kFrameCount = 0x88;

// C0:D52B
void change_floor() {
    if (stage_number() != kFloorStage || (wram::u16(kFloorState) & kFloorChanged)) return;
    wram::u16(kFloorState) |= kFloorChanged;
    for (int i = 0; i < kFloorCells; i++) {
        const auto record = AnimatedCell::allocate();
        if (!record) return;
        record->start(rom::closing_floor_cell(i), rom::closing_floor_gfx(i), rom::kClosingFloorFrames);
    }
}

// C0:D6A8  At the corners of the two outer rings the whole side ahead counts as burning, which drives
// the computer's players off it.
void light_side(uint16_t corner) {
    struct Side { uint16_t corner; int cells; uint16_t step; };
    static constexpr Side kSides[] = {
        {0x0204, 13, kRight}, {0x021C, 11, kDown}, {0x071C, 13, kLeft}, {0x0704, 10, kUp},
        {0x0286, 11, kRight}, {0x029A, 9, kDown},  {0x069A, 11, kLeft},
        {0x1E06, 8, kUp},     // (never lit: the corner is $0686)
    };
    for (const Side &side : kSides) {
        if (side.corner != corner) continue;
        wram::blast_map(corner) = kLit;
        // (The original loads the mark once and then works the next cell out in the same register, so
        // the others are marked with their own offset. Any mark but 0 counts as lit.)
        for (int i = 1; i < side.cells; i++) {
            const uint16_t cell = uint16_t(corner + i * side.step);
            wram::blast_map(cell) = cell;
        }
        return;
    }
}

// C1:0761
void raise_dust(uint16_t cell) {
    const Object dust(kDust);
    dust.clear();
    dust.u16(Object::State) = kNewObject;
    dust.u16(Object::Flags) = kDustFlags;
    centre_on(dust, cell);
    dust.u16(kPalette) = kDustPalette;
    dust.u16(kOwnPalette) = kDustPalette;
    dust.u16(kFrameCount) = 0;
    for (int i = 0; i < 3; i++) dust.u8(uint16_t(Object::AiRoutine + i)) = uint8_t(kDustAnimations >> (8 * i));
    dust.u16(Object::AnimNumber) = kDustAnim;
}

// Picks the next place; false when there is none left.
bool pick_place() {
    for (;;) {
        const uint8_t place = rom::closing_place(wram::u16(kNextPlace));
        ++wram::u16(kNextPlace);
        if (place == rom::kLastPlace) return false;
        if (place == rom::kSecretOnly) {       // the arena closes further only with the secret password
            if (!wram::u16(kSecretFound)) return false;
            continue;
        }
        wram::u16(kCell) = wram::u16(kPlaceCells + place * 2u);
        wram::u16(kGfx) = wram::u16(kPlaceGfx + place * 2u);
        return true;
    }
}

// C0:D5BB
void drop_blocks() {
    change_floor();
    if (wram::u16(kWait) > 1) { --wram::u16(kWait); return; }
    wram::u16(kWait) = kPictureFrames;

    if (!(wram::u16(kState) & kBlockFalls)) {
        wram::u16(kState) |= kBlockFalls;
        if (!pick_place()) { wram::u16(kState) |= kFinished; return; }
    }
    const uint16_t picture = rom::falling_block_gfx(wram::u16(kPicture));
    if (picture & rom::kLanded) {
        wram::u16(kPicture) = 0;
        wram::u16(kState) &= uint16_t(~kBlockFalls);
        return;
    }
    const uint16_t cell = wram::u16(kCell), gfx = wram::u16(kGfx);
    swallow_bomb(cell);
    regrowth::stop_on(cell);
    if (wram::tile(cell) != kNeverFilled) {
        wram::tile(cell) = kSolidBlock;
        wram::cell_item(cell) = kSolidBlock;
        wram::blast_map(cell) = 0;
        wram::tile_gfx(gfx) = picture;
        wram::tile_gfx_saved(gfx) = picture;
        light_side(cell);
        if (wram::u16(kPicture) == 0) sound::play(sound::Effect::BlockFalls);
        raise_dust(cell);
    }
    ++wram::u16(kPicture);
}

bool time_to_start() {
    return wram::u16(kTimeLimit) != kNoTimeLimit && wram::u16(addr::TimerDigitVals) == 0 &&
           wram::u16(kTensOfSeconds) == 3 && wram::u16(kSeconds) == 3;
}
}  // namespace

void list_places() {
    if (!in_battle()) return;
    constexpr int kRows = 11, kColumns = 13;
    constexpr uint16_t kLeftEdge = 0x20, kTopEdge = 0x30, kCellSize = 0x10;     // pixels
    for (int place = 0; place < kRows * kColumns; place++) {
        const uint16_t x = uint16_t(kLeftEdge + place % kColumns * kCellSize);
        const uint16_t y = uint16_t(kTopEdge + place / kColumns * kCellSize);
        wram::u16(kPlaceCells + place * 2) = stage::Map::tile_under(x, y).cell;
        wram::u16(kPlaceGfx + place * 2) = stage::Map::gfx_index_at(x, y);
    }
}

void sweep_blast_marks() {
    constexpr uint32_t kSweepOffset = 0x7E5DDC;
    if (bombs::listed(0)) return;
    const uint16_t cell = rom::arena_cell(wram::u16(kSweepOffset));
    if (cell & 0x8000) { wram::u16(kSweepOffset) = 0; return; }
    wram::blast_map(cell) = 0;
    wram::u16(kSweepOffset) += 2;
}

void update() {
    const uint16_t mode = wram::u16(addr::GameModeFlags);
    if (!(mode & game_mode::Battle) || (mode & game_mode::BombsWait)) return;
    if (wram::u16(kState) & kRunning) {
        if (!(wram::u16(kState) & kFinished)) drop_blocks();
    } else if (time_to_start()) {
        wram::u16(kState) |= kRunning;
    }
}

}  // namespace closing_arena

namespace {
constexpr uint32_t kListIndex = 0x1C;           // twice the records gone through: the tag of what is made next
constexpr uint32_t kRecordBank = 0x6C;
}  // namespace

void update_dissolving() {
    if (!odd_frame()) return;
    wram::u16(kListIndex) = uint16_t(2 * DissolvingBlock::update_all());
    wram::u8(kRecordBank) = 0x7F;
}

void update_animated_cells() {
    wram::u16(kListIndex) = uint16_t(2 * AnimatedCell::update_all());
    wram::u8(kRecordBank) = 0x7E;
}

}  // namespace blocks

// ---------------------------------------------------------------------------------------------
// The hook adapters (game.c): the frame loops call them and read no registers.

namespace {
void leave() {
    dead_scratch_poison(DEAD_BLOCKS);
    SetM8(0);
    Ret_RTL();
}
}  // namespace

extern "C" void Blocks_UpdateDissolving(void) {
    blocks::update_dissolving();
    leave();
}
extern "C" void Blocks_UpdateAnimatedCells(void) {
    blocks::update_animated_cells();
    leave();
}
extern "C" void Blocks_ListForRegrowth(void) { blocks::regrowth::list_blocks(); leave(); }
extern "C" void Blocks_UpdateRegrowth(void) { blocks::regrowth::update(); leave(); }
extern "C" void Blocks_UpdateClosingArena(void) { blocks::closing_arena::update(); leave(); }
extern "C" void Blocks_ListArena(void) { blocks::closing_arena::list_places(); leave(); }
extern "C" void Blocks_SweepArena(void) { blocks::closing_arena::sweep_blast_marks(); leave(); }
