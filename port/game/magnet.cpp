#include "magnet.hpp"

#include "dead_scratch.h"
#include "rom.hpp"
#include "stage.hpp"
#include "tiles.hpp"

extern "C" {
#include "hook.h"

// The tables in the ROM that only this file reads.
namespace rom {
// Magnets: for each facing (0, 2, 4, 6 = word index) the gfx index, the tile ($5C) and the cell
// step of the scan.
inline uint16_t magnet_gfx(uint16_t facing) { return wram::rom16(0xC5D868u + facing); }
inline uint16_t magnet_tile(uint16_t facing) { return wram::rom16(0xC5D870u + facing); }
inline uint16_t magnet_scan_step(uint16_t facing) { return wram::rom16(0xC5D878u + facing); }
}  // namespace rom
}

namespace {

constexpr uint32_t kSlotSize = 0x40;
constexpr uint32_t kMagnetTarget = 0x7E5D8A;               // the cell a magnet looks at (read by the carrier code)
constexpr uint32_t kObjectCells = 0x7E26A0;               // per object of the list: its cell
constexpr uint32_t kObjectList = 0x7E2620;                // per object of the list: its pointer
constexpr uint16_t kFirstScannedObject = 0x0A;            // the first five entries are the players
constexpr int kScanCells = 4;                             // how far a magnet sees
constexpr uint16_t kCarrierKind = 0xE9;                   // the "carried by a magnet" object kind
constexpr uint16_t kCanBeCaught = 0x0020;                 // Object::Status bit
constexpr uint16_t kGrabbable = 0x0100;                   // Object::Kind high bit
constexpr uint16_t kCarrierState = 0x9000;                // in use, flying
constexpr uint16_t kCarrierFlags = 0x0C00;

// A carrier is the object that flies the bomb / object to the magnet.
namespace carrier {
constexpr uint16_t Bomb = 0xC4;        // the bomb (pointer) or the object's old +$40 it carries
constexpr uint16_t AnimSet = 0xC6;
constexpr uint16_t Sprite = 0x6A;
constexpr uint16_t TargetCell = 0x4C;
}  // namespace carrier

}  // namespace

std::optional<Magnet> Magnet::slot(int i) {
    Magnet m(wram::addr::Magnets + i * kSlotSize);
    if (wram::u16(m.base() + off_state) & 0x8000) return std::nullopt;
    return m;
}

void Magnet::find_all() {
    constexpr uint16_t kFree = 0xFFFF;
    constexpr uint16_t kTiles[] = {0xD2, 0xD5, 0xE0, 0xE1};   // by the way they face
    for (int i = 0; i < kSlots; i++) wram::u16(wram::addr::Magnets + i * kSlotSize) = kFree;
    for (uint16_t tile : kTiles) {
        stage::Map::find(stage::Layer::Floor, tile, wram::addr::Scratch6000);
        // (Each search for a free slot goes on where the last one ended, for four slots.)
        uint32_t at = wram::addr::Magnets;
        for (uint32_t found = wram::addr::Scratch6000; !(wram::u16(found) & 0x8000); found += 4) {
            int tries = kSlots;
            while (tries && !(wram::u16(at) & 0x8000)) at += kSlotSize, tries--;
            if (!tries) continue;
            const uint16_t cell = wram::u16(found), shown = wram::tile(cell);
            uint16_t facing = 0;                  // (what the map shows there decides; anything else faces left)
            while (facing < kSlots - 1 && kTiles[facing] != shown) facing++;
            wram::u16(at + off_state) = 0;
            wram::u16(at + off_cell) = cell;
            wram::u16(at + off_gfx) = wram::u16(found + 2);
            wram::u16(at + off_tile) = shown;
            wram::u16(at + off_facing) = uint16_t(facing * 2);
        }
    }
}

bool Magnet::claim(uint16_t cell) {
    for (int i = 0; i < kSlots; i++) {
        auto magnet = slot(i);
        if (!magnet) return false;
        if (magnet->cell() != cell) continue;
        if (magnet->holds_bomb()) return false;
        wram::u16(magnet->base() + off_state) |= 1;
        return true;
    }
    return false;
}

std::optional<Magnet> Magnet::hit_by_blast(uint16_t cell, uint16_t type) {
    if (type != tile_type::MagnetA && type != tile_type::MagnetB && type != tile_type::MagnetC &&
        type != tile_type::MagnetD)
        return std::nullopt;
    // C1:46E9 walks the slot records until it has seen an empty slot right after a full one (or
    // two empty ones). With all four magnets in play it runs on past the fourth record, through
    // the rest of bank $7E (the pointer is 16 bits and wraps).
    int credit = 2;
    for (uint16_t p = uint16_t(wram::addr::Magnets);; p += kSlotSize) {
        uint32_t rec = 0x7E0000u | p;
        if (!(wram::u16(rec) & 0x8000)) {
            credit = 2;
            if (wram::u16(rec + off_cell) == cell) return Magnet(rec);
        }
        if (--credit == 0) return std::nullopt;
    }
}

void Magnet::turn_by_blast() const {
    uint16_t facing = (this->facing() + 2) & 7;
    wram::u16(base() + off_facing) = facing;
    uint16_t tile = rom::magnet_tile(facing);
    wram::u16(base() + off_tile) = tile;
    wram::tile(cell()) = tile;
    wram::tile_gfx(wram::u16(base() + off_gfx)) = rom::magnet_gfx(facing);
    wram::u16(base() + off_state) = 0;
}

void Magnet::update() const {
    wram::u16(base() + off_scan) = 0;
    uint16_t cell = this->cell();
    for (int seen = 0; seen < kScanCells; seen++) {
        cell += rom::magnet_scan_step(facing());
        wram::u16(kMagnetTarget) = cell;
        uint16_t t = wram::tile(cell);
        if (t == tile::BombTicking) { pull_bomb_at(cell); return; }
        if (t & 0xC0) return;                          // a wall (or anything else solid) in the way
        for (uint16_t i = kFirstScannedObject;; i += 2) {   // an object standing on the cell?
            uint16_t at = wram::u16(kObjectCells + i);
            if (at == 0xFFFF) break;                   // none: look one cell further
            if (at != cell) continue;
            Object o(wram::u16(kObjectList + i));
            if ((o.u16(Object::Kind) & kGrabbable) && (o.u16(Object::Status) & kCanBeCaught))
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
        carrier->u16(carrier::Bomb) = b->ptr();
        if (!b->ticking() || b->cell() != target) continue;
        b->state() |= bombs::state::Frozen;
        stage::Map::restore(target, b->gfx());
        uint16_t set = b->state() & bombs::state::AnimSet;
        carrier->u16(carrier::AnimSet) = set;
        carrier->u16(carrier::Sprite) = rom::carried_bomb_sprite(set);
        return;
    }
}

// C1:4637  The object that flies a bomb to the magnet.
std::optional<Object> Magnet::spawn_carrier(uint16_t target) {
    auto c = Object::allocate();
    if (!c) return std::nullopt;
    c->clear();
    c->u16(Object::State) = kCarrierState;
    c->u16(Object::Flags) = kCarrierFlags;
    c->u16(carrier::TargetCell) = target;
    stage::CellCentre at = stage::Map::centre(target);
    c->u16(Object::X) = at.x;
    c->u16(Object::Y) = at.y;
    c->u16(Object::Kind) = kCarrierKind;
    c->u16(0x1C) = 0;
    c->init_fields();
    return c;
}

// C1:4683  An object on the line is taken over by the carrier code.
void Magnet::catch_object(const Object &o) {
    o.u16(carrier::Bomb) = o.u16(0x40);
    o.u16(carrier::AnimSet) = o.u16(0x42) & 0x1F;
    o.u16(carrier::TargetCell) = o.u16(Object::Cell);
    for (uint16_t f : {0x68, 0x50, 0x52, 0xC0}) o.u16(f) = 0;
    o.u16(Object::Kind) = kCarrierKind;
    o.use_default_ai();
    for (uint16_t f = 0xC8; f < 0xD8; f += 2) o.u16(f) = 0;
}
