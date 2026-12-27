// A dead player's things back on the field: see field_items.hpp.
#include "field_items.hpp"

#include <optional>

#include "objects.hpp"
#include "player.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "wram.hpp"
#include "data.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// Items: what a player gets from a skull (by a random number under 16; other lists for a player with a
// heart and for the battle stage without speed), and a dead player's things: the field that counts
// them (0: none, kReturningEnd: no more) and their picture.
constexpr uint8_t kReturningEnd = 0x80;
inline uint8_t returning_field(uint16_t number) { return wram::rom8(data::at(data::Name::ItemReturningField) + number); }
inline uint16_t returning_picture(uint16_t number) { return wram::rom16(data::at(data::Name::ItemPictures) + number * 2u); }
}  // namespace rom

namespace field_items {
namespace {

constexpr uint16_t kLineEnd = 0xFFFF, kPlaced = 0xFFFE;
constexpr uint16_t kFirstCell = 0x0204, kCellsEnd = 0x0800;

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
constexpr data::Ref kAppearAnimation = data::Name::EffectAnimations;

bool in_the_way(uint16_t tile) {
    return tile == tile::Item || tile == tile::Flame || (tile & (tile::Occupied | tile::Solid));
}

// C0:9712  Lists the free cells, from the top on, over and over until the list is full.
void list_free_cells() {
    auto &list = g_state->field.free_cells;
    list[0] = kLineEnd;                           // (what it is if there are none)
    int count = 0;
    do {
        for (uint16_t cell = kFirstCell; cell < kCellsEnd; cell += 2) {
            const uint16_t tile = cells::tile(cell);
            if (in_the_way(tile) || tile == kPitEdgeA || tile == kPitEdgeB || tile == kFloorHole) continue;
            list[count++] = cell;
            if (count == FieldState::kListed) return;
        }
    } while (count);
}

// C0:96B9
void show_appearing(const stage::CellCentre &at) {
    for (int i = 0; i < kSlots; i++) {
        const Object o(uint16_t(kFirstSlot + i * 0x100));
        if (o->state & 0x8000) continue;
        o.clear();
        o->state = kAppearing;
        o->flags = kAppearingFlags;
        o->x = at.x;
        o->y = at.y;
        o->own_palette = kPalette;
        o->palette = kPalette;
        o.set_animation(kAppearAnimation);
        o->animation_number = kAppearingAnimation;
        return;
    }
}

// C0:963E
void put(uint16_t number) {
    if (number == kSpeedNumber && g_state->stage.number == kStageKeepsSpeed) return;
    const uint16_t picture = rom::returning_picture(number);
    g_state->objects.last_step = picture;
    const uint16_t cell = g_state->field.free_cells[g_state->random.numbers[0] / 2 % FieldState::kListed];
    if (cell >= kCellsEnd || in_the_way(cells::tile(cell))) return;
    cells::tile(cell) = tile::Item;
    cells::blast(cell) = 0;
    const stage::CellCentre centre = stage::Map::centre(cell);
    show_appearing(centre);
    cells::picture(stage::Map::gfx_index_at(centre.x, centre.y)) = picture;
}

}  // namespace

void give_back(const player::Player &p) {
    list_free_cells();
    if (g_state->field.free_cells[0] & 0x8000) return;
    p.uncover_flames();
    g_state->objects.last_step = 0;
    for (uint16_t number = 0;; number++) {
        const uint8_t field = rom::returning_field(number);
        if (field == rom::kReturningEnd) return;
        if (!field) continue;
        uint8_t count = p->kit.numbered(field);
        if (count && field < kFirstCountedFromNone) count--;
        if (!count) continue;
        uint16_t *end = g_state->field.returning;
        while (*end != kLineEnd) end++;
        for (; count; count--) *end++ = number;
        *end = kLineEnd;
    }
}

void put_next() {
    if (g_state->stage.number == kNoItemsStage || (g_state->field.free_cells[0] & 0x8000)) return;
    uint16_t *next = g_state->field.returning;
    while (*next == kPlaced) next++;
    const uint16_t number = *next;
    if (number == kLineEnd) return;
    *next = kPlaced;
    put(number);
}

}  // namespace field_items

// C0:9615; the battle's frame loop takes no registers from it.
