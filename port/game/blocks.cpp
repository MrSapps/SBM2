// The blocks of a stage that change while it is played: see blocks.hpp.
#include "blocks.hpp"

#include "bombs.hpp"
#include "object_list.hpp"
#include "objects.hpp"
#include "player.hpp"
#include "wram.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "thrown.hpp"
#include "tiles.hpp"
#include "shared_constants.hpp"
#include "data.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// Dissolving blocks: the pictures of a type, by byte offset; kDissolved ends them.
constexpr uint16_t kDissolved = 0xFFFF;
inline uint16_t dissolving_block_gfx(uint8_t type, uint8_t offset) {
    const uint32_t types = data::at(data::Name::DissolvingBlockPictures);
    return wram::rom16(data::beside(types, wram::rom16(types + uint8_t(type << 1))) + offset);
}
// The picture of an item lying on the floor.
inline uint16_t item_gfx(uint16_t item) { return wram::rom16(data::at(data::Name::ItemPictures) + uint16_t(item << 1)); }
// Soft blocks that grow back: whether a stage has them, the pictures by byte offset (kGrown: the last
// one was shown), and the frames to the next block by a random even number.
constexpr uint16_t kGrown = 0x8000;
inline bool blocks_grow_back(uint16_t stage) { return wram::rom16(data::at(data::Name::BlocksGrowBack) + uint16_t(stage << 1)); }
inline uint16_t growing_block_gfx(uint16_t offset) { return wram::rom16(data::at(data::Name::BlocksGrowingBlockGfx) + offset); }
inline uint16_t regrowth_delay(uint16_t random) { return wram::rom16(data::at(data::Name::BlocksRegrowthDelay) + random); }
// The closing arena: the order its places are filled in, the pictures of a falling block (kLanded: the
// last one was shown), and the floor cells of arena 3 that change.
constexpr uint8_t kLastPlace = 0xFF, kSecretOnly = 0xFE;
constexpr uint16_t kLanded = 0x8000;
inline uint8_t closing_place(uint16_t i) { return wram::rom8(data::at(data::Name::BlocksClosingPlace) + i); }
inline uint16_t falling_block_gfx(uint16_t i) { return wram::rom16(data::at(data::Name::BlocksFallingBlockGfx) + uint16_t(i << 1)); }
// Every cell of the arena, by byte offset (bit 15 ends the list).
inline uint16_t arena_cell(uint16_t offset) { return wram::rom16(data::at(data::Name::BlocksArenaCell) + offset); }
// Arena 2: which players belong together, by the pairs that touch: four bits a player, 0 alone, 1 or 2 its crowd.
constexpr data::Ref kClosingFloorFrames = data::Name::BlocksClosingFloorFrames;
inline uint16_t closing_floor_cell(uint16_t i) { return wram::rom16(data::at(data::Name::BlocksClosingFloorCell) + i * 2u); }
inline uint16_t closing_floor_gfx(uint16_t i) { return wram::rom16(data::at(data::Name::BlocksClosingFloorGfx) + i * 2u); }
}  // namespace rom

namespace blocks {
namespace {

constexpr uint16_t kSolidBlock = 0xC1;          // tile and floor code of a block nothing breaks
// The cell looked at last. Not just a temporary: a bomb thrown off its cell takes this word along in its
// record (thrown.cpp, kSlidingWord).

bool odd_frame() { return g_state->frame.shown & 1; }
uint16_t stage_number() { return g_state->stage.number; }
bool in_battle() { return g_state->mode.flags & game_mode::Battle; }

// The first live object `matches` accepts.
template <class Matches>
std::optional<Object> find_object(Matches matches) {
    for (const Object &o : object_list::all())
        if (matches(o)) return o;
    return std::nullopt;
}

void centre_on(const Object &o, uint16_t cell) {
    const stage::CellCentre at = stage::Map::centre(cell);
    o->x = at.x;
    o->y = at.y;
}

// C0:D7F3, C1:03D2  A bomb that lies on `cell` disappears without going off, and its owner may place
// another one.
void swallow_bomb(uint16_t cell) {
    if (cells::tile(cell) != tile::BombTicking) return;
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
constexpr uint8_t kPassableType = 4;            // this type can be walked on while it dissolves
constexpr uint16_t kPassableTile = 0x41;

// What the blocks hide. A stage has {cell, item} pairs, a battle just the pictures of the items to come.
constexpr uint16_t kItemTaken = 0x4000;
constexpr uint16_t kNoBattleItem = 0x8000;
constexpr uint16_t kHidesNothing = 0x0100;      // graphics bit of a battle's block

constexpr uint16_t kWaitsHidden = 0x4000, kFlashes = 0x0020, kKeptFlags = 0x1FFF;
constexpr uint8_t kComesOut = 0x80;             // frames it flashes
}  // namespace

bool DissolvingBlock::on(uint16_t cell) {
    for (const DissolvingCell &record : g_state->field.dissolving) {
        if (!record.live()) return false;         // (a free record ends the search)
        if (record.cell == cell) return true;
    }
    return false;
}

namespace {
// Finds a record for a block. The original looks at half a record at a time, and takes the attributes of one that is in
// use for the start of a free one, unless they have been set: then the block doesn't dissolve, and all that comes of it
// is that the other one's attributes change. `Attributes`, if given, go where they would lie.
void start(uint16_t cell, uint16_t gfx, uint16_t looked_at, uint8_t type, const uint16_t *attributes = nullptr) {
    constexpr uint8_t kDelay = 3;
    constexpr int kLookedAt = 16;
    auto &records = g_state->field.dissolving;
    for (int i = 0; i < kLookedAt; i++) {
        DissolvingCell &r = records[i];
        if (!r.live()) {
            const uint16_t kept = attributes ? *attributes : r.attributes;
            r = {gfx, cell, type, 0, kDelay, 0, kept};
            return;
        }
        if (r.picture == looked_at) return;
        if (r.attributes & 0x8000) {
            r.attributes = gfx;
            if (attributes) records[i + 1].picture = *attributes;
            return;
        }
        if (r.attributes == looked_at) return;
    }
}
}  // namespace

void DissolvingBlock::start_pushed(uint16_t cell, uint16_t gfx, uint16_t looked_at) {
    constexpr uint8_t kSoftBlockType = 2;
    start(cell, gfx, looked_at, kSoftBlockType);
}

void DissolvingBlock::start_trap(uint16_t cell, uint16_t gfx, uint16_t looked_at, int number) {
    constexpr uint8_t kTrapType = 4;
    constexpr int kPaletteStep = 4;
    const uint16_t attributes = uint16_t((number + 1) * kPaletteStep);
    start(cell, gfx, looked_at, kTrapType, &attributes);
}

void DissolvingBlock::burn(uint16_t type, uint16_t cell, uint16_t gfx, uint16_t attributes) {
    constexpr uint8_t kDelay = 3;
    for (DissolvingCell &r : g_state->field.dissolving) {
        if (!r.live()) {
            r = {gfx, cell, uint8_t(type), 0, kDelay, 0, attributes};
            return;
        }
        if (r.picture == gfx) return;             // already burning
    }
}

void DissolvingBlock::update_all() {
    for (DissolvingCell &record : g_state->field.dissolving) {
        if (record.live()) DissolvingBlock(record).update();
    }
}

void DissolvingBlock::update() const {
    cells::tile(r_.cell) = r_.type == kPassableType ? kPassableTile : tile::SoftBlock;
    if (cells::under(r_.cell) == kSolidBlock) { gone(); return; }
    if (r_.wait > 1) { --r_.wait; return; }
    r_.wait = r_.delay;
    const uint16_t picture = rom::dissolving_block_gfx(r_.type, r_.frame);
    r_.frame += 2;
    if (picture == rom::kDissolved) { gone(); return; }
    const uint16_t attr = r_.attributes;
    cells::picture(r_.picture) = uint16_t(picture | attr << 8 | attr >> 8);
}

void DissolvingBlock::gone() const {
    if (in_battle()) {
        if (!show_battle_item()) stage::Map::restore(r_.cell, r_.picture);
        r_.picture = 0xFFFF;
        return;
    }
    show_hidden_item();
    r_.picture = 0xFFFF;
    let_hidden_object_out();
}

bool DissolvingBlock::show_battle_item() const {
    if (cells::picture(r_.picture) & kHidesNothing) return false;
    uint16_t *next = g_state->field.hidden;
    while (*next == 0) next++;
    const uint16_t picture = *next;
    if (picture == kListEnd) return false;
    *next = 0;
    if (picture & kNoBattleItem) return false;
    cells::picture(r_.picture) = picture;
    cells::tile(r_.cell) = tile::Item;
    return true;
}

void DissolvingBlock::show_hidden_item() const {
    uint16_t *entry = g_state->field.hidden;       // {cell, item}
    while (!(entry[0] & 0x8000) && entry[0] != r_.cell) entry += 2;
    const bool found = !(entry[0] & 0x8000);
    if (found) g_state->objects.last_step = r_.cell;
    const uint16_t item = entry[1];
    if (!found || (item & kItemTaken)) {
        stage::Map::restore(r_.cell, r_.picture);
        return;
    }
    entry[1] = item | kItemTaken;
    cells::tile(r_.cell) = tile::Item;
    const stage::CellCentre at = stage::Map::centre(r_.cell);
    cells::picture(stage::Map::gfx_index_at(at.x, at.y)) = rom::item_gfx(item);
}

void DissolvingBlock::let_hidden_object_out() const {
    const uint16_t under = r_.cell;
    auto hidden = find_object([under](Object o) {
        return o->home_cell == under && (o->flags & kWaitsHidden);
    });
    if (!hidden) return;
    (*hidden)->flags = uint16_t(((*hidden)->flags & kKeptFlags) | kFlashes);
    (*hidden)->flash_time = kComesOut;
    centre_on(*hidden, under);
}

// ---------------------------------------------------------------------------------------------
// Animated cells

namespace {
constexpr int kMaxAnimatedCells = 16;
constexpr uint16_t kLoops = 0x4000;
constexpr uint16_t kBombSwallowingStage = 2;    // 1-3: its cells swallow a bomb, elsewhere they throw it off
constexpr uint16_t kPictureMask = 0x03FF, kBreakableItem = 0x020A;
}  // namespace

void AnimatedCell::update_all() {
    // (What one leaves behind starts in the next frame.)
    uint16_t live[kMaxAnimatedCells];
    int count = 0;
    for (int i = 0; i < kMaxAnimatedCells; i++)
        if (g_state->field.animated[i].live()) live[count++] = uint16_t(i);
    for (int n = 0; n < count; n++)
        AnimatedCell(g_state->field.animated[live[n]]).update();
}

std::optional<AnimatedCell> AnimatedCell::allocate() {
    for (AnimatedFloor &record : g_state->field.animated)
        if (!record.live()) return AnimatedCell(record);
    return std::nullopt;
}

bool AnimatedCell::start_over(uint16_t on_cell) {
    for (AnimatedFloor &record : g_state->field.animated) {
        if (!record.live() || record.cell != on_cell) continue;
        record.wait = 0;
        record.frame = 0;
        return true;
    }
    return false;
}

void AnimatedCell::start(uint16_t on_cell, uint16_t gfx_index, uint32_t frames) const {
    r_ = {0, gfx_index, on_cell, 0, 0, frames};
}

void AnimatedCell::update() const {
    if (!odd_frame()) return;
    if (stage_number() != kBombSwallowingStage && cells::under(r_.cell) == kSolidBlock) { free(); return; }
    const uint8_t left = uint8_t(r_.wait);
    if (left > 1) { r_.wait = uint16_t(left - 1); return; }

    const auto next = next_frame();
    if (!next) { free(); return; }
    clear_the_cell();
    cells::picture(r_.picture) = next->gfx;
    cells::first_picture(r_.picture) = next->gfx;
    cells::tile(r_.cell) = next->tile;
    cells::under(r_.cell) = next->tile;
    r_.wait = next->time;
    ++r_.frame;
}

// The picture that is due, if there is one; at the end a looping animation starts again.
std::optional<AnimatedCell::Frame> AnimatedCell::next_frame() const {
    constexpr int kFrameSize = 8;
    for (;;) {
        const uint32_t at = r_.frames + uint16_t(r_.frame * kFrameSize);
        const uint16_t picture = wram::rom16(at);
        if (picture != kListEnd) return Frame{picture, wram::rom16(at + 2), wram::rom16(at + 4)};
        if (!(r_.state & kLoops)) return std::nullopt;
        r_.wait = 0;
        r_.frame = 0;
    }
}

void AnimatedCell::clear_the_cell() const {
    if (stage_number() == kBombSwallowingStage) { swallow_bomb(r_.cell); return; }
    uint16_t code = cells::tile(r_.cell);
    if (code == tile::Item) {
        const uint16_t picture = cells::picture(r_.picture) & kPictureMask;
        if (picture == kBreakableItem) { thrown::Thrown::debris_of(r_.cell, r_.picture); return; }
        code = picture;    // (as in the original, which compares the item's picture with a tile code)
    }
    if (code != tile::BombTicking) return;
    for (int i = 0; i < bombs::kSlots; i++) {
        const bombs::Bomb bomb = bombs::Bomb::slot(i);
        if (!bomb.live() || !bomb.ticking() || bomb.cell() != r_.cell) continue;
        thrown::Thrown::bounce_off(bomb);
        return;
    }
}

// ---------------------------------------------------------------------------------------------
// Blocks that grow back

namespace regrowth {
namespace {
constexpr uint8_t kPictureFrames = 4;

constexpr uint16_t kRushing = 0x8000;
constexpr uint16_t kRushPause = 0x140;          // frames between two rushes

constexpr uint16_t kRandomMask = 0x1E;

bool grows_here() { return rom::blocks_grow_back(stage_number()); }
bool grows_in_rushes() { return (stage_number() & 0xF0) == 0x20; }   // world 3

// C0:D9F0  Whether something stands on `cell` or right beside it.
bool occupied(uint16_t cell) {
    return find_object([cell](Object o) {
        const uint16_t at = o->cell;
        for (uint16_t step : {0x0000, 0x0002, 0xFFFE, 0x0080, 0xFF80})
            if (uint16_t(at + step) == cell) return true;
        return false;
    }).has_value();
}

bool can_grow_on(uint16_t cell) {
    g_state->objects.last_step = cell;
    return cells::tile(cell) == tile::Empty && !occupied(cell);
}

void start_growing() {
    const CellPlace &place = g_state->field.grow_places[g_state->blocks.place / 2];
    g_state->field.growing = {place.picture, place.cell, 0, kPictureFrames, 0};
}

// C0:D88F
void grow() {
    auto &growing = g_state->field.growing;
    if (growing.wait > 1) { --growing.wait; return; }
    growing.wait = growing.delay;
    const uint16_t picture = rom::growing_block_gfx(growing.frame);
    growing.frame += 2;
    if (picture & rom::kGrown) { growing.picture = 0; return; }
    cells::picture(growing.picture) = picture;
    cells::tile(growing.cell) = tile::SoftBlock;
    cells::blast(growing.cell) = 0;
}

// C0:D98D  A rush: the first place that is free grows, the next one right after it, until none is left.
void rush() {
    g_state->blocks.frames_to_next = kRushPause;
    for (uint16_t place = 0;; place = uint16_t(place + 2)) {
        g_state->blocks.place = place;
        const uint16_t cell = g_state->field.grow_places[place / 2].cell;
        if (!cell) { g_state->blocks.rush = 0; return; }
        if (!can_grow_on(cell)) continue;
        g_state->blocks.rush = kRushing;
        start_growing();
        return;
    }
}

// A place a random stride further on in the list; past its end the search starts over.
void grow_at_random() {
    g_state->blocks.place += g_state->random.numbers[1] & kRandomMask;
    const uint16_t cell = g_state->field.grow_places[g_state->blocks.place / 2].cell;
    if (!cell) {
        g_state->blocks.frames_to_next = 0;
        g_state->blocks.place = 0;
        return;
    }
    if (!can_grow_on(cell)) return;
    g_state->blocks.frames_to_next = rom::regrowth_delay(g_state->random.numbers[0] & kRandomMask);
    start_growing();
}
}  // namespace

void list_blocks() {
    if (!grows_here()) return;
    auto &places = g_state->field.grow_places;
    for (CellPlace &place : places) place = {};
    int count = 0;
    constexpr uint16_t kMapSize = 0x200, kCellSize = 0x10;      // pixels
    for (uint16_t y = 0; y < kMapSize; y += kCellSize)
        for (uint16_t x = 0; x < kMapSize; x += kCellSize) {
            const uint16_t cell = stage::Map::tile_under(x, y).cell;
            if (cells::tile(cell) != tile::SoftBlock || cells::under(cell) != tile::Empty) continue;
            places[count++] = {cell, stage::Map::gfx_index_at(x, y)};
        }
}

void update() {
    if (!grows_here()) return;
    if (g_state->field.growing.picture) { grow(); return; }
    if (!(g_state->blocks.rush & kRushing) && g_state->blocks.frames_to_next > 1) { --g_state->blocks.frames_to_next; return; }
    if (grows_in_rushes()) rush();
    else grow_at_random();
}

void stop_on(uint16_t cell) {
    auto &growing = g_state->field.growing;
    if (cells::tile(cell) == tile::SoftBlock && growing.picture && growing.cell == cell)
        growing.picture = 0;
}

}  // namespace regrowth

// ---------------------------------------------------------------------------------------------
// The closing arena

namespace closing_arena {
namespace {
constexpr uint16_t kRunning = 0x0001, kFinished = 0x0002, kBlockFalls = 0x0004;
constexpr uint16_t kPictureFrames = 3;

constexpr uint16_t kNeverFilled = 0x4C;         // a tile no block falls on

constexpr uint16_t kNoTimeLimit = 4;

constexpr uint16_t kFloorStage = 2;             // the arena whose floor changes too
constexpr uint16_t kFloorChanged = 0x8000;
constexpr int kFloorCells = 8;

constexpr uint16_t kLit = 0xFFFF;
constexpr uint16_t kRight = 2, kLeft = 0xFFFE, kDown = 0x80, kUp = 0xFF80;

constexpr uint16_t kDust = 0xF100;              // the object that shows the dust
constexpr uint16_t kNewObject = 0x9000, kDustFlags = 0x0C00, kDustPalette = 6, kDustAnim = 2;
constexpr data::Ref kDustAnimations = data::Name::EffectAnimations;

// C0:D52B
void change_floor() {
    if (stage_number() != kFloorStage || (g_state->blocks.floor_state & kFloorChanged)) return;
    g_state->blocks.floor_state |= kFloorChanged;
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
        cells::blast(corner) = kLit;
        // (The original loads the mark once and then works the next cell out in the same register, so
        // the others are marked with their own offset. Any mark but 0 counts as lit.)
        for (int i = 1; i < side.cells; i++) {
            const uint16_t cell = uint16_t(corner + i * side.step);
            cells::blast(cell) = cell;
        }
        return;
    }
}

// C1:0761
void raise_dust(uint16_t cell) {
    const Object dust(kDust);
    dust.clear();
    dust->state = kNewObject;
    dust->flags = kDustFlags;
    centre_on(dust, cell);
    dust->palette = kDustPalette;
    dust->own_palette = kDustPalette;
    dust->base_tile = 0;
    dust->animations[0] = kDustAnimations;
    dust->animation_number = kDustAnim;
}

// Picks the next place; false when there is none left.
bool pick_place() {
    for (;;) {
        const uint8_t place = rom::closing_place(g_state->blocks.next_place);
        ++g_state->blocks.next_place;
        if (place == rom::kLastPlace) return false;
        if (place == rom::kSecretOnly) {       // the arena closes further only with the secret password
            if (!g_state->password.secret_found) return false;
            continue;
        }
        const CellPlace &next = g_state->field.arena_places[place];
        g_state->blocks.cell = next.cell;
        g_state->blocks.gfx = next.picture;
        return true;
    }
}

// C0:D5BB
void drop_blocks() {
    change_floor();
    if (g_state->blocks.fall_wait > 1) { --g_state->blocks.fall_wait; return; }
    g_state->blocks.fall_wait = kPictureFrames;

    if (!(g_state->blocks.state & kBlockFalls)) {
        g_state->blocks.state |= kBlockFalls;
        if (!pick_place()) { g_state->blocks.state |= kFinished; return; }
    }
    const uint16_t picture = rom::falling_block_gfx(g_state->blocks.picture);
    if (picture & rom::kLanded) {
        g_state->blocks.picture = 0;
        g_state->blocks.state &= uint16_t(~kBlockFalls);
        return;
    }
    const uint16_t cell = g_state->blocks.cell, gfx = g_state->blocks.gfx;
    swallow_bomb(cell);
    regrowth::stop_on(cell);
    if (cells::tile(cell) != kNeverFilled) {
        cells::tile(cell) = kSolidBlock;
        cells::under(cell) = kSolidBlock;
        cells::blast(cell) = 0;
        cells::picture(gfx) = picture;
        cells::first_picture(gfx) = picture;
        light_side(cell);
        if (g_state->blocks.picture == 0) sound::play(sound::Effect::BlockFalls);
        raise_dust(cell);
    }
    ++g_state->blocks.picture;
}

bool time_to_start() {
    return g_state->battle.options.time_limit != kNoTimeLimit && g_state->clock.minute_digit == 0 &&
           g_state->clock.ten_digit == 3 && g_state->clock.second_digit == 3;
}
}  // namespace

void list_places() {
    if (!in_battle()) return;
    constexpr int kRows = 11, kColumns = 13;
    constexpr uint16_t kLeftEdge = 0x20, kTopEdge = 0x30, kCellSize = 0x10;     // pixels
    for (int place = 0; place < kRows * kColumns; place++) {
        const uint16_t x = uint16_t(kLeftEdge + place % kColumns * kCellSize);
        const uint16_t y = uint16_t(kTopEdge + place / kColumns * kCellSize);
        g_state->field.arena_places[place] = {stage::Map::tile_under(x, y).cell, stage::Map::gfx_index_at(x, y)};
    }
}

void sweep_blast_marks() {
    if (bombs::listed(0)) return;
    const uint16_t cell = rom::arena_cell(g_state->blocks.sweep_offset);
    if (cell & 0x8000) { g_state->blocks.sweep_offset = 0; return; }
    cells::blast(cell) = 0;
    g_state->blocks.sweep_offset += 2;
}

void update() {
    const uint16_t mode = g_state->mode.flags;
    if (!(mode & game_mode::Battle) || (mode & game_mode::BombsWait)) return;
    if (g_state->blocks.state & kRunning) {
        if (!(g_state->blocks.state & kFinished)) drop_blocks();
    } else if (time_to_start()) {
        g_state->blocks.state |= kRunning;
    }
}

}  // namespace closing_arena

void update_dissolving() {
    if (!odd_frame()) return;
    DissolvingBlock::update_all();
}

void update_animated_cells() {
    AnimatedCell::update_all();
}

}  // namespace blocks
