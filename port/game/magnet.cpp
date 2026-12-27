#include "magnet.hpp"

#include <algorithm>
#include <iterator>

#include "object_list.hpp"
#include "rom.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "wram.hpp"
#include "data.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// Magnets: for each facing (0, 2, 4, 6 = word index) the gfx index, the tile ($5C) and the cell
// step of the scan.
inline uint16_t magnet_gfx(uint16_t facing) { return wram::rom16(data::at(data::Name::MagnetGfx) + facing); }
inline uint16_t magnet_tile(uint16_t facing) { return wram::rom16(data::at(data::Name::MagnetTile) + facing); }
inline uint16_t magnet_scan_step(uint16_t facing) { return wram::rom16(data::at(data::Name::MagnetScanStep) + facing); }
}  // namespace rom

namespace {

constexpr uint16_t kFirstScannedObject = 5;            // the first five entries are the players
constexpr int kScanCells = 4;                             // how far a magnet sees
constexpr uint16_t kCarrierKind = 0xE9;                   // the "carried by a magnet" object kind
constexpr uint16_t kCanBeCaught = 0x0020;                 // Object::Status bit
constexpr uint16_t kGrabbable = 0x0100;                   // Object::Kind high bit
constexpr uint16_t kCarrierState = 0x9000;                // in use, flying
constexpr uint16_t kCarrierFlags = 0x0C00;

// A carrier is the object that flies the bomb / object to the magnet.
namespace carrier {
constexpr uint16_t AnimSet = 0xC6;
}  // namespace carrier

}  // namespace

std::optional<Magnet> Magnet::slot(int i) {
    MagnetRecord &record = g_state->field.magnets[i];
    if (record.state & 0x8000) return std::nullopt;
    return Magnet(record);
}

void Magnet::find_all() {
    constexpr uint16_t kFree = 0xFFFF;
    constexpr uint16_t kTiles[] = {0xD2, 0xD5, 0xE0, 0xE1};   // by the way they face
    auto &magnets = g_state->field.magnets;
    for (MagnetRecord &magnet : magnets) magnet.state = kFree;
    for (uint16_t tile : kTiles) {
        CellPlaces found;
        stage::Map::find(stage::Layer::Floor, tile, found);
        for (const CellPlace &place : found) {
            MagnetRecord *free = std::find_if(std::begin(magnets), std::end(magnets), [](const MagnetRecord &m) { return m.state & 0x8000; });
            if (free == std::end(magnets)) return;
            const uint16_t shown = cells::tile(place.cell);
            uint16_t facing = 0;                  // (what the map shows there decides; anything else faces left)
            while (facing < kSlots - 1 && kTiles[facing] != shown) facing++;
            *free = {0, place.cell, place.picture, shown, uint16_t(facing * 2)};
        }
    }
}

bool Magnet::claim(uint16_t cell) {
    for (int i = 0; i < kSlots; i++) {
        auto magnet = slot(i);
        if (!magnet) return false;
        if (magnet->cell() != cell) continue;
        if (magnet->holds_bomb()) return false;
        magnet->r_.state |= 1;
        return true;
    }
    return false;
}

std::optional<Magnet> Magnet::hit_by_blast(uint16_t cell, uint16_t type) {
    if (type != tile_type::MagnetA && type != tile_type::MagnetB && type != tile_type::MagnetC &&
        type != tile_type::MagnetD)
        return std::nullopt;
    for (int i = 0; i < kSlots; i++)
        if (const auto magnet = slot(i); magnet && magnet->cell() == cell) return magnet;
    return std::nullopt;
}

void Magnet::turn_by_blast() const {
    uint16_t facing = (this->facing() + 2) & 7;
    r_.facing = facing;
    uint16_t tile = rom::magnet_tile(facing);
    r_.tile = tile;
    cells::tile(cell()) = tile;
    cells::picture(r_.picture) = rom::magnet_gfx(facing);
    r_.state = 0;
}

void Magnet::update() const {
    uint16_t cell = this->cell();
    for (int seen = 0; seen < kScanCells; seen++) {
        cell += rom::magnet_scan_step(facing());
        g_state->stage.magnet_target = cell;
        uint16_t t = cells::tile(cell);
        if (t == tile::BombTicking) { pull_bomb_at(cell); return; }
        if (t & 0xC0) return;                          // a wall (or anything else solid) in the way
        for (const object_list::Listed &o : object_list::from(kFirstScannedObject)) {   // an object standing on the cell?
            if (o.cell() != cell) continue;
            if ((o->kind & kGrabbable) && (o->status & kCanBeCaught))
                catch_object(o);
            return;
        }
    }
}

// C1:4579  A ticking bomb on the cell the magnet sees is taken, unless it holds one already.
void Magnet::pull_bomb_at(uint16_t target) const {
    if (holds_bomb()) return;
    // C1:458F  needs a bomb on the cell with at least 3 ticks left
    bool found = false;
    for (int i = 0; auto b = bombs::listed(i); i++)
        if (b->cell() == target && b->fuse() >= 3 && b->ticking()) { found = true; break; }
    if (!found) return;
    auto carrier = spawn_carrier(target);       // C1:4637
    if (!carrier) return;
    // C1:45D3  the first ticking bomb on the cell is frozen where it stands and handed over
    for (int i = 0; auto b = bombs::listed(i); i++) {
        (*carrier)->pulled_bomb = b->ptr();
        if (!b->ticking() || b->cell() != target) continue;
        b->state() |= bombs::state::Frozen;
        stage::Map::restore(target, b->gfx());
        uint16_t set = b->state() & bombs::state::AnimSet;
        (*carrier)->carried_set = set;
        (*carrier)->animation_set = rom::carried_bomb_sprite(set);
        return;
    }
}

// C1:4637  The object that flies a bomb to the magnet.
std::optional<Object> Magnet::spawn_carrier(uint16_t target) {
    auto c = Object::allocate();
    if (!c) return std::nullopt;
    c->clear();
    (*c)->state = kCarrierState;
    (*c)->flags = kCarrierFlags;
    (*c)->target = target;
    stage::CellCentre at = stage::Map::centre(target);
    (*c)->x = at.x;
    (*c)->y = at.y;
    (*c)->kind = kCarrierKind;
    (*c)->y_speed = 0;
    c->init_fields();
    return c;
}

// C1:4683  An object on the line is taken over by the carrier code.
void Magnet::catch_object(const Object &o) {
    o->pulled_bomb = o->bomb;
    o->carried_set = o->bomb_kind & 0x1F;
    o->target = o->cell;
    o->animation_flags = o->animation = o->status = o->move = 0;
    o->kind = kCarrierKind;
    o.use_default_animation();
    o->clear(&ObjectRecord::shadow, &ObjectRecord::holds_bomb);
}
