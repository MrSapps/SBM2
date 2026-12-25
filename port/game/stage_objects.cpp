#include "stage_objects.hpp"

#include <cstdint>
#include <optional>

#include "core.hpp"
#include "dead_scratch.h"
#include "objects.hpp"
#include "stage.hpp"
#include "tile_runs.hpp"
#include "wram.hpp"
#include "wram_names.hpp"

namespace addr = wram::addr;

namespace rom {
namespace {
inline uint32_t level_objects(uint16_t stage) { return wram::rom24(0xC5DB84u + 3u * stage); }
inline uint32_t object_properties(uint16_t kind) { return wram::rom24(0xC2DAC6u + 3u * kind); }
inline uint32_t object_routines(uint16_t kind) { return wram::rom24(0xC5D9D0u + 3u * kind); }
inline uint32_t tile_set(uint16_t set) { return wram::rom24(0xC2DA51u + 3u * set); }
inline uint32_t palette(uint16_t id) { return 0xC1F27Cu + 0x20u * id; }
inline uint16_t gate_animation(uint16_t world) { return wram::rom16(0xC5D996u + 2u * world); }
constexpr uint32_t kGateRoutine = 0xC29124, kFirstRoutine = 0xC286B6;
}  // namespace
}  // namespace rom

namespace stage {
namespace {

constexpr uint16_t kListEnd = 0xFFFF;
constexpr uint16_t kTileBytes = 0x20;

// Object fields.
constexpr uint16_t kPalette = 0x06, kSlotGroup = 0x08, kPictureFlags = 0x0E, kNormalPalette = 0x2A;
constexpr uint16_t kHiddenUnder = 0x38;               // the cell of the block it waits under
constexpr uint16_t kTileSet = 0x40, kPaletteId = 0x42, kHitPoints = 0x43, kThirdProperty = 0x44;
constexpr uint16_t kHitPointsKept = 0x55;
constexpr uint16_t kFirstTile = 0x88, kFirstTileKept = 0x8A;
constexpr uint16_t kNextRoutine = 0xA5;               // 24-bit
// What an object is and its flags to start with.
constexpr uint16_t kStarts = 0x9000, kStartFlags = 0x0C00, kWaitsHidden = 0xC000;
constexpr uint16_t kBlockTile = 0xC2;

uint16_t current_stage() { return wram::u16(addr::CurrentStage); }

void set_routine(const Object &o, uint16_t field, uint32_t routine) {
    o.u16(field) = uint16_t(routine);
    o.u8(field + 2) = uint8_t(routine >> 16);
}

// The object kinds of the ROM's lists that are something special.
enum Kind : uint16_t {
    PushBlock = 0x19,                                 // (as a palette: the pushed blocks' too)
    FirstOfWorlds = 0x1A, FirstLate = 0x24, LastLate = 0x28,
    Embers = 0x1E, Rider = 0x22,
};

// What the ids of tile sets or palettes got: a list of ids, and beside it what each of them has.
class Given {
public:
    constexpr Given(uint32_t ids, uint32_t got) : ids_(ids), got_(got) {}
    void clear() const { id(0) = kListEnd; }
    // Where `wanted` is, or the end of the list.
    int find(uint16_t wanted) const {
        int n = 0;
        while (!(id(n) & 0x8000) && id(n) != wanted) n++;
        return n;
    }
    bool holds(int n) const { return !(id(n) & 0x8000); }
    void add(int n, uint16_t new_id) const {
        id(n) = new_id;
        id(n + 1) = kListEnd;
    }
    wram::Ref<uint16_t> got(int n) const { return wram::u16(got_ + 2 * n); }

private:
    wram::Ref<uint16_t> id(int n) const { return wram::u16(ids_ + 2 * n); }
    uint32_t ids_, got_;
};

// The stage's objects share video memory and palettes: each tile set and each palette is loaded once.
class Loader {
public:
    Loader() {
        wram::u16(kTilesEnd) = kFirstOffset;
        wram::u16(kUploadFrom) = kFirstOffset;
        wram::u16(kUploadTo) = kFirstOffset / 2;       // (video memory counts in words)
        wram::u16(kNextPalette) = kFirstPalette;
        kPalettes.clear();
        kTileSets.clear();
    }

    // C1:2CF1  The number of its first tile.
    uint16_t tiles(uint16_t set) const {
        if (!set) return 0;
        const int n = kTileSets.find(set);
        if (!kTileSets.holds(n)) {
            const uint16_t offset = wram::u16(kTilesEnd), first = offset / kTileBytes;
            kTileSets.add(n, set);
            kTileSets.got(n) = first;
            tell_others(set, first);
            wram::u16(kTilesEnd) = uint16_t(offset + tile_runs::expand_objects(rom::tile_set(set), offset));
        }
        return kTileSets.got(n);
    }

    // C1:2B7C, C1:2BF7  Ids from $80 on are the numbers of palettes that are always there.
    uint16_t palette(uint16_t id) const {
        constexpr uint16_t kAlwaysThere = 0x80, kPalettes8 = 7;
        if (!id || (id & kAlwaysThere)) return id & uint16_t(~kAlwaysThere);
        const int n = kPalettes.find(id);
        if (!kPalettes.holds(n)) {
            const uint16_t at = wram::u16(kNextPalette), number = at / kPaletteBytes & kPalettes8;
            kPalettes.add(n, id);
            kPalettes.got(n) = number;
            if (id == Kind::PushBlock) wram::u16(kPushBlockPalette) = number;
            for (uint16_t byte = 0; byte < kPaletteBytes; byte += 2)
                wram::u16(kPaletteBuffer + at + byte) = wram::rom16(rom::palette(id) + byte);
            wram::u16(kNextPalette) = at + kPaletteBytes;
        }
        return kPalettes.got(n);
    }

    // C1:2C25
    void upload() const {
        constexpr uint16_t kSprites = 0x6000, kEnd = 0x4000;
        const uint16_t from = wram::u16(kUploadFrom);
        core::Vram::copy_blanked({uint16_t(kSprites + wram::u16(kUploadTo)), tile_runs::kWorkArea + from, uint16_t(kEnd - from)});
        wram::u16(kWorkOffset) = wram::u16(kTilesEnd);
    }

private:
    static constexpr uint32_t kTilesEnd = 0x7E5D64, kUploadTo = 0x7E5D66, kUploadFrom = 0x7E5D68, kNextPalette = 0x7E5D6A;
    static constexpr uint32_t kWorkOffset = 0x7E5BEE;     // (see stage_setup.cpp)
    static constexpr uint32_t kPaletteBuffer = 0x7E2420, kPushBlockPalette = 0x7E5D7A;
    static constexpr uint16_t kFirstOffset = 0x1400, kFirstPalette = 0x120, kPaletteBytes = 0x20;
    static constexpr Given kPalettes{0x7E5E6E, 0x7E5E7E}, kTileSets{0x7E5E8E, 0x7E5EAE};

    // Things that come later look their tiles up here.
    static void tell_others(uint16_t set, uint16_t first) {
        constexpr uint16_t kPushBlockTiles = 0x21, kEmberTiles = 0x1D, kRiderTiles = 0x19;
        constexpr uint32_t kPushBlockFirst = 0x7E5D7C, kEmberFirst = 0x7E5D6C, kRiderFirst = 0x7E5D6E;
        if (set == kPushBlockTiles) wram::u16(kPushBlockFirst) = first;
        if (set == kEmberTiles) wram::u16(kEmberFirst) = first;
        if (set == kRiderTiles) wram::u16(kRiderFirst) = first;
    }
};

uint16_t type_code(uint16_t kind) {
    constexpr uint16_t kFirstSpecial = 0x9A, kLastSpecial = 0xA3, kSpecial = 0xC0;
    const uint16_t code = kind | 0x80;
    return code >= kFirstSpecial && code <= kLastSpecial ? code | kSpecial : code;
}

uint16_t first_animation(uint16_t kind) {
    constexpr uint16_t kWalksDown = 0x0C, kLate = 0x12;
    if (kind < Kind::FirstOfWorlds) return kWalksDown;
    return kind >= Kind::FirstLate && kind <= Kind::LastLate ? kLate : 0;
}

// C1:2DDF
void stand(const Object &o, uint16_t cell_x, uint16_t cell_y, uint16_t kind) {
    constexpr uint16_t kHalfCell = 8;
    const uint16_t x = uint16_t(cell_x + kHalfCell - wram::u16(addr::StageOriginX));
    const uint16_t y = uint16_t(cell_y + kHalfCell - wram::u16(addr::StageOriginY));
    o.u16(Object::State) = kStarts;
    o.u16(Object::Flags) = kStartFlags;
    o.u16(Object::X) = x;
    o.u16(Object::Y) = y;
    o.u16(Object::Kind) = type_code(kind);
    o.u16(Object::AnimNumber) = first_animation(kind);
    set_routine(o, kNextRoutine, rom::kFirstRoutine);
    const TileUnder under = Map::tile_under(x, y);
    if (under.tile == kBlockTile) o.u16(Object::Flags) = o.u16(Object::Flags) | kWaitsHidden;
    o.u16(kHiddenUnder) = under.cell;
    // These are there for their tiles only: the slot stays free.
    if (kind == Kind::Rider || kind == Kind::Embers || kind == Kind::PushBlock) o.u16(Object::State) = 0;
}

// C1:2D9E  Its routines, one 24-bit pointer after the other.
void take_routines(const Object &o, uint16_t kind) {
    uint16_t field = Object::AiRoutine;
    for (uint32_t at = rom::object_routines(kind); wram::rom16(at) != kListEnd; at += 3, field += 3)
        set_routine(o, field, wram::rom24(at));
}

// C1:2C52  Speeds, hit points and the like, most of them twice: as they are and as they were.
void take_properties(const Object &o, uint16_t kind) {
    const uint32_t record = rom::object_properties(kind);
    const auto word = [record](int n) { return wram::rom16(record + 2 * n); };
    o.u16(kTileSet) = word(0);
    o.u16(kPaletteId) = word(1);
    o.u16(kThirdProperty) = word(2);
    for (uint16_t field : {0x46, 0x56}) o.u16(field) = word(3) & 0x00FF;
    for (uint16_t field : {0x48, 0x58}) o.u16(field) = word(3) & 0xFF00;
    o.u8(kHitPointsKept) = o.u8(kHitPoints);
    for (uint16_t field : {0xF0, 0xE0}) o.u16(field) = word(4);
    for (uint16_t field : {0xF2, 0xE2}) o.u16(field) = word(5);
    for (uint16_t field : {0xEA, 0xEC}) o.u16(field) = word(6);
}

}  // namespace

void spawn_level_objects() {
    constexpr uint32_t kRecordBytes = 6;              // x, y, kind
    const Loader loader;
    for (uint32_t at = rom::level_objects(current_stage()); wram::rom16(at) != kListEnd; at += kRecordBytes) {
        const std::optional<Object> o = Object::allocate();
        if (!o) break;
        const uint16_t kind = wram::rom16(at + 4);
        o->clear();
        stand(*o, wram::rom16(at), wram::rom16(at + 2), kind);
        take_routines(*o, kind);
        take_properties(*o, kind);
        const uint16_t tile = loader.tiles(o->u8(kTileSet)), palette = loader.palette(o->u8(kPaletteId));
        o->u16(kFirstTile) = tile;
        o->u16(kFirstTileKept) = tile;
        o->u16(kPalette) = palette;
        o->u16(kNormalPalette) = palette;
    }
    loader.upload();
}

void place_exit_gate() {
    constexpr uint16_t kGateFloor = 0xC9, kGateKind = 0xC0, kGatePalette = 5, kGateSlots = 2;
    constexpr uint32_t kGates = 0x7E30F0;
    const Object gate(0x8400);
    Map::find(Layer::Floor, kGateFloor, kGates);
    const uint16_t cell = wram::u16(kGates);
    wram::u16(addr::ExitGateCell) = cell;
    const CellCentre centre = Map::centre(cell);
    gate.u16(Object::State) = kStarts;
    gate.u16(Object::Flags) = kStartFlags;
    gate.u16(Object::X) = centre.x;
    gate.u16(Object::Y) = centre.y;
    gate.u16(Object::Kind) = kGateKind;
    gate.u16(Object::Anim) = 0;
    gate.u16(kPalette) = kGatePalette;
    gate.u16(kNormalPalette) = kGatePalette;
    gate.u16(Object::Timer) = 0;
    gate.u16(kPictureFlags) = 0;
    gate.u16(Object::Status) = 0;
    gate.u16(kSlotGroup) = kGateSlots;
    gate.u16(Object::AnimNumber) = rom::gate_animation((current_stage() & 0xF0) >> 4);
    set_routine(gate, Object::AiRoutine, rom::kGateRoutine);
}

}  // namespace stage

static void placed() { dead_scratch_poison(DEAD_STAGE_SPAWN); SetM8(0); Ret_RTL(); }
extern "C" void Stage_SpawnLevelObjects(void) { stage::spawn_level_objects(); placed(); }     // C1:2B33
extern "C" void Stage_PlaceExitGate(void) { stage::place_exit_gate(); placed(); }             // C1:2A93
