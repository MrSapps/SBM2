#include "stage_tables.hpp"

#include <type_traits>
#include <utility>

#include "data.hpp"
#include "field.hpp"
#include "graphics.hpp"
#include "shared_constants.hpp"

namespace stage_tables {
namespace {

using data::Name;

constexpr int kLevels = 8, kNumbersOfWorld = 16;
constexpr size_t kMostTileSets = 16, kMostStartObjects = 29, kMostPictures = 64, kMostArenaCells = 256;

Tables g_tables;

template <size_t N>
void read(std::array<uint16_t, N> &out, Name table) {
    data::Reader from(data::at(table));
    for (uint16_t &value : out) value = from.word();
}

std::string name_of(int stage) { return "stage " + std::to_string(stage / kNumbersOfWorld) + "-" + std::to_string(stage % kNumbersOfWorld + 1); }

// Where the data of the arenas and of the stages is.
struct SceneryTables {
    Name maps, background_tiles, object_tiles;
};
constexpr SceneryTables kStageScenery{Name::StageHeaders, Name::StageBackgroundTiles, Name::StageObjectTiles};
constexpr SceneryTables kArenaScenery{Name::BattleStageHeaders, Name::BattleBackgroundTiles, Name::BattleObjectTiles};

// Reads one thing after the other; the first that makes no sense is the one it complains about.
class Reading {
public:
    explicit Reading(std::string &why) : why_(why) {}
    bool good() const { return good_; }
    // What comes next.
    void of(std::string what) { what_ = std::move(what); }

    // Up to a word that is negative.
    void words(std::vector<uint16_t> &out, uint32_t list, size_t most) {
        for (data::Reader from(list); !(data::word(from.at()) & 0x8000);) {
            if (out.size() == most || !data::holds(from.at())) return fail("a list does not end");
            out.push_back(from.word());
        }
    }

    void scenery(Scenery &out, const SceneryTables &tables, uint32_t number) {
        const data::PackedPlaces maps = data::packed_places(data::packed_places(tables.maps)[number]);
        out.field_map = maps[0];
        out.third_layer_map = maps[1];
        const data::PackedPlaces tiles = data::packed_places(data::packed_places(tables.background_tiles)[number]);
        for (uint32_t n = 0; n < out.background_tiles.size(); n++) {
            out.background_tiles[n] = tiles[n];
            if (!data::holds(tiles[n])) return fail("it has no background tiles");
        }
        if (!data::holds(out.field_map) || !data::holds(out.third_layer_map)) return fail("it has no map");
        constexpr uint32_t kEnd = 0xFF0000;
        for (data::Reader from(data::packed_places(tables.object_tiles)[number]);;) {
            const uint32_t set = from.place();
            if (set >= kEnd) return;
            if (out.object_tiles.size() == kMostTileSets || !data::holds(set)) return fail("its list of sprite tiles does not end");
            out.object_tiles.push_back(set);
        }
    }

    void moving_tiles(std::vector<MovingTile> &out, uint32_t list) {
        if (!read_moving_tiles(out, list)) fail("its moving tiles make no sense");
    }

    // The records of what is there from the start.
    void start_objects(std::vector<uint32_t> &out, Name lists, uint32_t number) {
        constexpr uint8_t kEnd = 0x80;
        const uint32_t records = data::at(Name::ObjectListRecords);
        for (data::Reader from(data::beside(data::at(lists), data::words(lists)[number])); !(data::byte(from.at()) & kEnd);) {
            if (out.size() == kMostStartObjects || !data::holds(from.at())) return fail("its list of objects does not end");
            out.push_back(data::beside(records, data::words(records)[from.byte()]));
        }
    }

    void window(Window &out, data::Reader &from) {
        for (uint16_t *value : {&out.origin_x, &out.origin_y, &out.left, &out.top, &out.width, &out.height}) *value = from.word();
    }

    void items(std::vector<uint16_t> &out, uint32_t list) {
        constexpr size_t kMost = std::extent_v<decltype(FieldState::hidden)> / 2 - 1;     // (a cell and an item each)
        words(out, list, kMost);
        for (const uint16_t item : out)
            if (item >= kItems) fail("an item is hidden there that is not there");
    }

    void item_counts(std::vector<uint16_t> &out, uint32_t list) {
        constexpr int kMost = 63;       // (of 64 places one stays free)
        words(out, list, kItems);
        int sum = 0;
        for (const uint16_t count : out) sum += count;
        if (sum > kMost) fail("more than 63 items are hidden there");
    }

    // The places are filled in this order; from a mark on only with the password.
    void closing_order(Tables &t) {
        constexpr uint8_t kEnd = 0xFF, kSecretFromHere = 0xFE;
        constexpr size_t kPlaces = std::extent_v<decltype(FieldState::arena_places)>;
        std::vector<uint8_t> *order = &t.closing_order;
        for (data::Reader from(data::at(Name::BlocksClosingPlace));;) {
            const uint8_t place = from.byte();
            if (place == kEnd) return;
            if (place == kSecretFromHere) {
                order = &t.secret_closing_order;
                continue;
            }
            if (order->size() == kPlaces || place >= kPlaces) return fail("the order it closes in makes no sense");
            order->push_back(place);
        }
    }

    void fail(const char *what) {
        if (good_) why_ = what_ + ": " + what;
        good_ = false;
    }

private:
    std::string &why_, what_;
    bool good_ = true;
};

void stages(Tables &t, Reading &r) {
    const data::PackedPlaces windows = data::packed_places(Name::StageWindows), items = data::packed_places(Name::StageItems),
                             intros = data::packed_places(Name::StageIntroAnimations);
    const data::Words minutes = data::words(Name::StageMinutes), grow_back = data::words(Name::BlocksGrowBack),
                      intro_numbers = data::words(Name::StageIntroNumbers), shuttles = data::words(Name::StageWorldSecondShuttleCell);
    constexpr int kShuttleWorld = 4;
    for (int i = 0; i < kStageNumbers; i++) {
        const int number = (i + kNumbersOfWorld) % kStageNumbers;       // (the row before world 1 repeats some of the others: it comes last)
        const int level = number % kNumbersOfWorld;
        if (level >= kLevels) continue;
        const uint32_t n = uint32_t(number);
        Stage &stage = t.stages[n];
        r.of(name_of(number));
        r.scenery(stage.scenery, kStageScenery, n);
        if (!data::holds(windows[n])) r.fail("it has no window");
        data::Reader window(windows[n]);
        stage.start_x = window.word();
        stage.start_y = window.word();
        r.window(stage.window, window);
        stage.minutes = minutes[n];
        stage.blocks_grow_back = grow_back[n];
        r.items(stage.items, items[n]);
        r.start_objects(stage.start_objects, Name::ObjectListStageLists, n);
        if (level < kLevels - 1) stage.intro = {intros[n], intro_numbers[n]};      // (the boss's stage has none)
        stage.second_shuttle_cell = number / kNumbersOfWorld == kShuttleWorld ? shuttles[uint32_t(level)] : uint16_t(0xFFFF);
    }
    data::Reader still(data::at(Name::StageWindowFixed));
    still.pair();                       // (a start that nobody uses)
    r.window(t.still_window, still);
}

void arenas(Tables &t, Reading &r) {
    const data::Words to_remove = data::words(Name::StageItemsBlocksToRemove), grow_back = data::words(Name::BlocksGrowBack),
                      music = data::words(Name::BattleMusic);
    for (uint32_t n = 0; n < kArenas; n++) {
        Arena &arena = t.arenas[n];
        r.of("arena " + std::to_string(n + 1));
        r.scenery(arena.scenery, kArenaScenery, n);
        r.moving_tiles(arena.moving_tiles, data::places_in(Name::TileAnimationArenaLists)[n]);
        r.start_objects(arena.start_objects, Name::BattleStageObjectLists, n);
        r.item_counts(arena.item_counts, data::places_in(Name::StageItemCounts)[n]);
        arena.blocks_to_remove = to_remove[n];
        arena.blocks_grow_back = grow_back[n];
        arena.music = music[n];
    }
}

void worlds(Tables &t, Reading &r) {
    const data::Words music = data::words(Name::WorldMusic), entrance = data::words(Name::StageFrameEntranceFrames);
    for (uint32_t n = 1; n < kWorlds; n++) {
        World &world = t.worlds[n];
        r.of("world " + std::to_string(n));
        world.upper_tiles = data::places_in(Name::StageSetupWorldTilesUpper)[n];
        world.lower_tiles = data::places_in(Name::StageSetupWorldTilesLower)[n];
        if (!data::holds(world.upper_tiles) || !data::holds(world.lower_tiles)) r.fail("it has no tiles of its own");
        r.moving_tiles(world.moving_tiles, data::places_in(Name::TileAnimationWorldLists)[n]);
        world.music = music[n];
        world.entrance_frames = entrance[n];
    }
    r.of("the stages of the bosses");
    r.moving_tiles(t.boss_moving_tiles, data::at(Name::TileAnimationBossList));
}

void items(Tables &t, Reading &r) {
    constexpr uint8_t kEnd = 0x80;
    read(t.item_pictures, Name::ItemPictures);
    r.of("the items");
    for (data::Reader from(data::at(Name::ItemReturningField)); data::byte(from.at()) != kEnd;) {
        if (t.returning_fields.size() == kItems) return r.fail("the list of what goes back to the field does not end");
        t.returning_fields.push_back(from.byte());
    }
}

void blocks(Tables &t, Reading &r) {
    r.of("the blocks");
    const uint32_t kinds = data::at(Name::DissolvingBlockPictures);
    for (uint32_t kind = 0; kind < t.dissolving_pictures.size(); kind++)
        r.words(t.dissolving_pictures[kind], data::beside(kinds, data::words(kinds)[kind]), kMostPictures);
    r.words(t.growing_pictures, data::at(Name::BlocksGrowingBlockGfx), kMostPictures);
    read(t.regrowth_delays, Name::BlocksRegrowthDelay);

    r.of("the arena as it closes");
    r.closing_order(t);
    r.words(t.falling_pictures, data::at(Name::BlocksFallingBlockGfx), kMostPictures);
    r.words(t.arena_cells, data::at(Name::BlocksArenaCell), kMostArenaCells);
    const data::Words cells = data::words(Name::BlocksClosingFloorCell), pictures = data::words(Name::BlocksClosingFloorGfx);
    for (uint32_t n = 0; n < t.closing_floor.size(); n++) t.closing_floor[n] = {pictures[n], cells[n]};
}

}  // namespace

bool read_moving_tiles(std::vector<MovingTile> &out, uint32_t list) {
    constexpr uint8_t kFirstMark = 0xF0, kNext = 0xFE, kEnd = 0xFF;
    constexpr size_t kMostTiles = std::extent_v<decltype(GraphicsState::animated)> - 1, kMostOfOne = std::extent_v<decltype(AnimatedTile::pictures)> - 1;
    data::Reader from(list);
    if (!data::holds(list)) return false;
    while (data::byte(from.at()) != kEnd) {
        if (out.size() == kMostTiles || !data::holds(from.at())) return false;
        MovingTile &tile = out.emplace_back();
        tile.flags = from.byte();
        tile.place = from.byte();
        tile.period = from.byte();
        uint8_t next;
        while ((next = from.byte()) < kFirstMark) {
            if (tile.pictures.size() == kMostOfOne) return false;
            tile.pictures.push_back(next);
        }
        if (next == kEnd) return true;
        if (next != kNext) return false;
    }
    return true;
}

const Tables &all() { return g_tables; }

const Stage &stage(uint16_t number) {
    static const Stage kNone{};
    return number < kStageNumbers ? g_tables.stages[number] : kNone;
}

bool read(std::string &why) {
    Tables t{};
    Reading r(why);
    stages(t, r);
    arenas(t, r);
    worlds(t, r);
    items(t, r);
    blocks(t, r);
    if (r.good()) g_tables = std::move(t);
    return r.good();
}

}  // namespace stage_tables
