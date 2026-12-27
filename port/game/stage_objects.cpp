#include "stage_objects.hpp"

#include <cstdint>
#include <optional>

#include "tile_memory.hpp"
#include "objects.hpp"
#include "stage.hpp"
#include "tile_runs.hpp"
#include "palette.hpp"
#include "wram.hpp"
#include "wram_names.hpp"
#include "shared_constants.hpp"
#include "data.hpp"

namespace rom {
namespace {
inline uint32_t level_objects(uint16_t stage) { return wram::rom24(data::at(data::Name::LevelObjects) + 3u * stage); }
inline uint32_t object_properties(uint16_t kind) { return wram::rom24(data::at(data::Name::ObjectProperties) + 3u * kind); }
inline uint32_t object_animations(uint16_t kind) { return wram::rom24(data::at(data::Name::ObjectAnimations) + 3u * kind); }
inline uint32_t tile_set(uint16_t set) { return wram::rom24(data::at(data::Name::StageObjectsTileSet) + 3u * set); }
inline uint32_t palette(uint16_t id) { return data::at(data::Name::StageObjectsPalette) + 0x20u * id; }
inline uint16_t gate_animation(uint16_t world) { return wram::rom16(data::at(data::Name::GateAnimations) + 2u * world); }
constexpr data::Ref kGateAnimation = data::Name::GateAnimation, kFirstAnimation = data::Name::ObjectPictures;
}  // namespace
}  // namespace rom

namespace stage {
namespace {

constexpr uint16_t kTileBytes = 0x20;

// Object fields.
// What an object is and its flags to start with.
constexpr uint16_t kStarts = 0x9000, kStartFlags = 0x0C00, kWaitsHidden = 0xC000;
constexpr uint16_t kBlockTile = 0xC2;

uint16_t current_stage() { return g_state->stage.number; }

// The object kinds of the ROM's lists that are something special.
enum Kind : uint16_t {
    PushBlock = 0x19,                                 // (as a palette: the pushed blocks' too)
    FirstOfWorlds = 0x1A, FirstLate = 0x24, LastLate = 0x28,
    Embers = 0x1E, Rider = 0x22,
};

// What the ids of tile sets or palettes got: a list of ids, and beside it what each of them has.
class Given {
public:
    explicit Given(Loaded &loaded) : loaded_(loaded) {}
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
    uint16_t &got(int n) const { return loaded_.at[n]; }

private:
    uint16_t &id(int n) const { return loaded_.ids[n]; }
    Loaded &loaded_;
};

// The stage's objects share video memory and palettes: each tile set and each palette is loaded once.
class Loader {
public:
    Loader() {
        g_state->stage.tiles_end = kFirstOffset;
        g_state->stage.upload_from = kFirstOffset;
        g_state->stage.upload_to = kFirstOffset / 2;       // (video memory counts in words)
        g_state->stage.next_palette = kFirstPalette;
        palettes_.clear();
        tile_sets_.clear();
    }

    // C1:2CF1  The number of its first tile.
    uint16_t tiles(uint16_t set) const {
        if (!set) return 0;
        const int n = tile_sets_.find(set);
        if (!tile_sets_.holds(n)) {
            const uint16_t offset = g_state->stage.tiles_end, first = offset / kTileBytes;
            tile_sets_.add(n, set);
            tile_sets_.got(n) = first;
            tell_others(set, first);
            g_state->stage.tiles_end = uint16_t(offset + tile_runs::expand_objects(rom::tile_set(set), offset));
        }
        return tile_sets_.got(n);
    }

    // C1:2B7C, C1:2BF7  Ids from $80 on are the numbers of palettes that are always there.
    uint16_t palette(uint16_t id) const {
        constexpr uint16_t kAlwaysThere = 0x80, kPalettes8 = 7;
        if (!id || (id & kAlwaysThere)) return id & uint16_t(~kAlwaysThere);
        const int n = palettes_.find(id);
        if (!palettes_.holds(n)) {
            const uint16_t at = g_state->stage.next_palette, number = at / kPaletteBytes & kPalettes8;
            palettes_.add(n, id);
            palettes_.got(n) = number;
            if (id == Kind::PushBlock) g_state->stage.push_block_palette = number;
            core::Palette::set_row(at / kPaletteBytes, rom::palette(id));
            g_state->stage.next_palette = at + kPaletteBytes;
        }
        return palettes_.got(n);
    }

    // C1:2C25
    void upload() const {
        constexpr uint16_t kSprites = 0x6000, kEnd = 0x4000;
        const uint16_t from = g_state->stage.upload_from;
        core::TileMemory::copy_blanked(kSprites + g_state->stage.upload_to, g_state->graphics.tiles + from / 2, (kEnd - from) / 2);
    }

private:
    static constexpr uint16_t kFirstOffset = 0x1400, kFirstPalette = 0x120, kPaletteBytes = 0x20;
    const Given palettes_{g_state->stage.palettes}, tile_sets_{g_state->stage.tile_sets};

    // Things that come later look their tiles up here.
    static void tell_others(uint16_t set, uint16_t first) {
        constexpr uint16_t kPushBlockTiles = 0x21, kEmberTiles = 0x1D, kRiderTiles = 0x19;
        if (set == kPushBlockTiles) g_state->stage.push_block_first = first;
        if (set == kEmberTiles) g_state->stage.ember_first = first;
        if (set == kRiderTiles) g_state->enemies.rider_frames = first;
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
    const uint16_t x = uint16_t(cell_x + kHalfCell - g_state->scroll.stage_x);
    const uint16_t y = uint16_t(cell_y + kHalfCell - g_state->scroll.stage_y);
    o->state = kStarts;
    o->flags = kStartFlags;
    o->x = x;
    o->y = y;
    o->kind = type_code(kind);
    o->animation_number = first_animation(kind);
    o->animations[7] = rom::kFirstAnimation;
    const TileUnder under = Map::tile_under(x, y);
    if (under.tile == kBlockTile) o->flags = o->flags | kWaitsHidden;
    o->home_cell = under.cell;
    // These are there for their tiles only: the slot stays free.
    if (kind == Kind::Rider || kind == Kind::Embers || kind == Kind::PushBlock) o->state = 0;
}

// C1:2D9E  Its routines, one 24-bit pointer after the other.
void take_routines(const Object &o, uint16_t kind) {
    AssetAddress *routine = o->animations;
    for (uint32_t at = rom::object_animations(kind); wram::rom16(at) != kListEnd; at += 3)
        *routine++ = wram::rom24(at);
}

// C1:2C52  Speeds, hit points and the like, most of them twice: as they are and as they were.
void take_properties(const Object &o, uint16_t kind) {
    const uint32_t record = rom::object_properties(kind);
    const auto byte = [record](int n) { return wram::rom8(record + n); };
    o->tile_set = byte(0);
    o->burst_sound = byte(1);
    o->palette_id = byte(2);
    o->hit_points = o->home_hit_points = byte(3);
    o->kind_index = wram::rom16(record + 4);
    o->speed = o->home_speed = byte(6);
    o->speed_fraction = o->home_speed_fraction = uint16_t(byte(7) << 8);
    // (of an enemy that places bombs)
    o->kit.speeds = o->kit.level = byte(8);
    o->kit.bombs = o->kit.bombs_left = byte(9);
    o->kit.flames = o->kit.range = byte(10);
    o->kit.unused_3 = o->kit.bomb_kind = byte(11);
    o->bomb_interval = o->bomb_countdown = wram::rom16(record + 12);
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
        const uint16_t tile = loader.tiles((*o)->tile_set), palette = loader.palette((*o)->palette_id);
        (*o)->base_tile = tile;
        (*o)->base_tile_kept = tile;
        (*o)->palette = palette;
        (*o)->own_palette = palette;
    }
    loader.upload();
}

void place_exit_gate() {
    constexpr uint16_t kGateFloor = 0xC9, kGateKind = 0xC0, kGatePalette = 5, kGateSlots = 2;
    const Object gate(0x8400);
    Map::find(Layer::Floor, kGateFloor, g_state->field.fuses);
    const uint16_t cell = g_state->field.fuses.list[0].cell;
    g_state->exit.gate_cell = cell;
    const CellCentre centre = Map::centre(cell);
    gate->state = kStarts;
    gate->flags = kStartFlags;
    gate->x = centre.x;
    gate->y = centre.y;
    gate->kind = kGateKind;
    gate->animation = 0;
    gate->palette = kGatePalette;
    gate->own_palette = kGatePalette;
    gate->timer = 0;
    gate->picture_flags = 0;
    gate->status = 0;
    gate->slot_group = kGateSlots;
    gate->animation_number = rom::gate_animation((current_stage() & 0xF0) >> 4);
    gate->animations[0] = rom::kGateAnimation;
}

}  // namespace stage
