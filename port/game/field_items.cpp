// A dead player's things back on the field: see field_items.hpp.
#include "field_items.hpp"

#include <optional>

#include "dead_scratch.h"
#include "objects.hpp"
#include "player.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "wram.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// Items: what a player gets from a skull (by a random number under 16; other lists for a player with a
// heart and for the battle stage without speed), and a dead player's things: the field that counts
// them (0: none, kReturningEnd: no more) and their picture.
constexpr uint8_t kReturningEnd = 0x80;
inline uint8_t returning_field(uint16_t number) { return wram::rom8(0xC5FF7Du + number); }
inline uint16_t returning_picture(uint16_t number) { return wram::rom16(0xC5F205u + number * 2u); }
}  // namespace rom

namespace field_items {
namespace {

namespace addr = wram::addr;

constexpr uint32_t kFreeCells = 0x7FE000;         // cells; the first is negative if there is none
constexpr uint16_t kFreeCellsBytes = 0x100, kPickMask = 0xFE;
constexpr uint32_t kLine = 0x7E3B48;              // what is to come, as the ROM numbers it (rom::returning_field)
constexpr uint16_t kLineEnd = 0xFFFF, kPlaced = 0xFFFE;
constexpr uint16_t kFirstCell = 0x0204, kCellsEnd = 0x0800;

constexpr uint32_t kLastStep = 0x52;              // the step of the last kick or push, which a bomb on a belt takes over
                                                  // (Thrown::slide_from): both routines leave their own word there

constexpr uint16_t kNoItemsStage = 4;             // nothing turns up here
constexpr uint16_t kStageKeepsSpeed = 8;          // no speed here
constexpr uint16_t kSpeedNumber = 4;

constexpr uint16_t kFloorHole = 0x0011, kPitEdgeA = 0x0012, kPitEdgeB = 0x0013;
constexpr uint16_t kFirstCountedFromNone = 0xE4;  // the fields before it count one everybody starts with

// The object that shows an item turning up.
constexpr uint16_t kFirstSlot = 0xF200;
constexpr int kSlots = 14;
constexpr uint16_t kAppearing = 0x9000, kAppearingFlags = 0x0C00, kAppearingAnimation = 4, kPalette = 6;
constexpr uint32_t kAppearRoutine = 0xC22C80;
constexpr uint16_t kPaletteField = 0x06, kPaletteKept = 0x2A;

bool in_the_way(uint16_t tile) {
    return tile == tile::Item || tile == tile::Flame || (tile & (tile::Occupied | tile::Solid));
}

// C0:9712  Lists the free cells, from the top on, over and over until the list is full.
void list_free_cells() {
    wram::u16(kFreeCells) = kLineEnd;
    uint16_t bytes = 0;
    while (true) {
        uint16_t looked_at = 0;                   // (offset in the list)
        for (uint16_t cell = kFirstCell; cell < kCellsEnd; cell += 2) {
            const uint16_t tile = wram::tile(cell);
            looked_at = cell;
            if (in_the_way(tile) || tile == kPitEdgeA || tile == kPitEdgeB || tile == kFloorHole) continue;
            wram::u16(kFreeCells + bytes) = cell;
            looked_at = bytes;
            bytes += 2;
            if (bytes >= kFreeCellsBytes) return;
        }
        // The original means to look at the last entry, but after a cell that is not free it looks that
        // cell's number of bytes into the list, at what the stage setup has left there.
        if (wram::u16(kFreeCells + looked_at) & 0x8000) return;
        if (wram::u16(kFreeCells) == kLineEnd) return;
    }
}

// C0:96B9
void show_appearing(const stage::CellCentre &at) {
    for (int i = 0; i < kSlots; i++) {
        const Object o(uint16_t(kFirstSlot + i * 0x100));
        if (o.u16(Object::State) & 0x8000) continue;
        o.clear();
        o.u16(Object::State) = kAppearing;
        o.u16(Object::Flags) = kAppearingFlags;
        o.u16(Object::X) = at.x;
        o.u16(Object::Y) = at.y;
        o.u16(kPaletteKept) = kPalette;
        o.u16(kPaletteField) = kPalette;
        o.set_ai(kAppearRoutine);
        o.u16(Object::AnimNumber) = kAppearingAnimation;
        return;
    }
}

// C0:963E
void put(uint16_t number) {
    if (number == kSpeedNumber && wram::u16(addr::CurrentStage) == kStageKeepsSpeed) return;
    const uint16_t picture = rom::returning_picture(number);
    wram::u16(kLastStep) = picture;
    const uint16_t cell = wram::u16(kFreeCells + (wram::u16(addr::RandomWord) & kPickMask));
    if (cell >= kCellsEnd || in_the_way(wram::tile(cell))) return;
    wram::tile(cell) = tile::Item;
    wram::blast_map(cell) = 0;
    const stage::CellCentre centre = stage::Map::centre(cell);
    show_appearing(centre);
    wram::tile_gfx(stage::Map::gfx_index_at(centre.x, centre.y)) = picture;
}

}  // namespace

void give_back(const player::Player &p) {
    list_free_cells();
    if (wram::u16(kFreeCells) & 0x8000) return;
    p.uncover_flames();
    wram::u16(kLastStep) = 0;
    for (uint16_t number = 0;; number++) {
        const uint8_t field = rom::returning_field(number);
        if (field == rom::kReturningEnd) return;
        if (!field) continue;
        uint8_t count = p.u8(field);
        if (count && field < kFirstCountedFromNone) count--;
        if (!count) continue;
        uint32_t end = kLine;
        while (wram::u16(end) != kLineEnd) end += 2;
        for (; count; count--, end += 2) wram::u16(end) = number;
        wram::u16(end) = kLineEnd;
    }
}

void put_next() {
    if (wram::u16(addr::CurrentStage) == kNoItemsStage || (wram::u16(kFreeCells) & 0x8000)) return;
    uint32_t next = kLine;
    while (wram::u16(next) == kPlaced) next += 2;
    const uint16_t number = wram::u16(next);
    if (number == kLineEnd) return;
    wram::u16(next) = kPlaced;
    put(number);
}

}  // namespace field_items

// C0:9615; the battle's frame loop takes no registers from it.
extern "C" void FieldItems_PutNext(void) {
    field_items::put_next();
    dead_scratch_poison(DEAD_FIELD_ITEMS);
    SetM8(0);
    Ret_RTL();
}
