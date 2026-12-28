#include "arena_tables.hpp"

#include <utility>

#include "data.hpp"

namespace arena_tables {
namespace {

using data::Name;

constexpr size_t kMostPlaces = 64;

Tables g_tables;

// Up to a word that is negative.
bool words(std::vector<uint16_t> &out, uint32_t list) {
    for (data::Reader from(list); !(data::word(from.at()) & 0x8000);) {
        if (out.size() == kMostPlaces || !data::holds(from.at())) return false;
        out.push_back(from.word());
    }
    return true;
}

template <size_t N>
void read(std::array<uint16_t, N> &out, Name table) {
    data::Reader from(data::at(table));
    for (uint16_t &value : out) value = from.word();
}

void read(StartPlaces &out, Name table) {
    data::Reader from(data::at(table));
    for (Point &place : out) {
        place.x = from.word();
        place.y = from.word();
    }
}

// The pictures of each step are numbers in a list of `pictures`.
bool steps(std::array<Pictures, kSteps> &out, Name lists, Name pictures, size_t places) {
    constexpr uint16_t kNumber = 0x7FFF;
    for (uint32_t step = 0; step < kSteps; step++) {
        const uint32_t list = data::places_in(lists)[step];
        if (!data::holds(list)) return false;
        data::Reader from(list);
        for (size_t place = 0; place < places; place++) out[step].push_back(data::words(pictures)[from.word() & kNumber]);
    }
    return true;
}

bool doors(Tables &t) {
    struct Source { Name steps, places; };
    constexpr Source kDoors[] = {
        {Name::ArenaDoorSteps1, Name::ArenaDoorCells1},
        {Name::ArenaDoorSteps2, Name::ArenaDoorCells2},
        {Name::ArenaDoorSteps3, Name::ArenaDoorCells3},
        {Name::ArenaDoorSteps4, Name::ArenaDoorCells4},
    };
    read(t.door_frames, Name::BattleArenaFramesOfStep);
    for (size_t n = 0; n < t.doors.size(); n++) {
        Door &door = t.doors[n];
        if (!words(door.places, data::at(kDoors[n].places)) || !steps(door.steps, kDoors[n].steps, Name::DoorPictures, door.places.size())) return false;
    }
    return true;
}

bool fires(Tables &t) {
    struct Source { Name steps, places; };
    constexpr Source kFires[2][4] = {
        {{Name::ArenaFireSteps1, Name::ArenaFireCells1}, {Name::ArenaFireSteps2, Name::ArenaFireCells2},
         {Name::ArenaFireSteps3, Name::ArenaFireCells3}, {Name::ArenaFireSteps4, Name::ArenaFireCells4}},
        {{Name::ArenaFireSteps5, Name::ArenaFireCells5}, {Name::ArenaFireSteps6, Name::ArenaFireCells6},
         {Name::ArenaFireSteps7, Name::ArenaFireCells7}, {Name::ArenaFireSteps8, Name::ArenaFireCells8}},
    };
    for (size_t group = 0; group < t.fires.size(); group++)
        for (size_t n = 0; n < t.fires[group].size(); n++) {
            Fire &fire = t.fires[group][n];
            std::vector<uint16_t> places;                   // a picture's place, a cell, and so on
            if (!words(places, data::at(kFires[group][n].places)) || places.size() % 2) return false;
            for (size_t i = 0; i < places.size(); i += 2) fire.places.push_back({places[i], places[i + 1]});
            if (!steps(fire.steps, kFires[group][n].steps, Name::BurningPictures, fire.places.size())) return false;
        }
    return true;
}

bool lever(Lever &out, Name on, Name off) { return words(out.on, data::at(on)) && words(out.off, data::at(off)); }

void battle(Tables &t) {
    read(t.crowds, Name::CrowdOrders);
    read(t.start_places, Name::StartPlaces);
    read(t.small_arena_start_places, Name::StartPlacesSmallArena);
    read(t.team_start_places, Name::StartPlacesTeams);
    read(t.small_arena_team_start_places, Name::StartPlacesTeamsSmallArena);
    read(t.minutes, Name::BattleMinutes);
    data::Reader prizes(data::at(Name::PlayerStartPrizeField));
    for (auto &prize : t.prizes)
        for (uint8_t &thing : prize) thing = uint8_t(prizes.word());
}

}  // namespace

const Tables &all() { return g_tables; }

bool read(std::string &why) {
    Tables t{};
    const auto fail = [&why](const char *what) {
        why = what;
        return false;
    };
    if (!doors(t)) return fail("the doors of arena 5 make no sense");
    if (!fires(t)) return fail("the fires of arena 6 make no sense");
    if (!lever(t.direction_lever, Name::DirectionLeverOn, Name::DirectionLeverOff) || !lever(t.speed_lever, Name::SpeedLeverOn, Name::SpeedLeverOff))
        return fail("the pictures of a lever of arena 10 do not end");
    if (!stage_tables::read_moving_tiles(t.dim_floor, data::at(Name::BattleArenaDim)) || !stage_tables::read_moving_tiles(t.lit_floor, data::at(Name::BattleArenaLit)))
        return fail("the glowing floor of arena 7 makes no sense");
    battle(t);
    g_tables = std::move(t);
    return true;
}

}  // namespace arena_tables
