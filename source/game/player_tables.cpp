#include "player_tables.hpp"

#include <algorithm>
#include <utility>

#include "data.hpp"

namespace player_tables {
namespace {

using data::Name;

Tables g_tables;

template <class T, size_t N>
void read_words(std::array<T, N> &out, Name table) {
    data::Reader from(data::at(table));
    for (T &value : out) value = T(from.word());
}

template <size_t N>
void read_bytes(std::array<uint8_t, N> &out, Name table) {
    data::Reader from(data::at(table));
    for (uint8_t &value : out) value = from.byte();
}

// A table has a row for each number up to 8; those of the directions, halved, are read.
template <class T, class Row>
void read_directions(ByDirection<T> &out, Row row) {
    out = {row(0), row(1), row(2), row(4), row(8)};
}

void poses(Poses &out) {
    const auto read = [](ByDirection<uint16_t> &pose, Name table) { read_directions(pose, [&](int n) { return data::words(table)[n]; }); };
    read(out.lifts, Name::PlayerLiftPose);
    read(out.throws, Name::PlayerThrowPose);
    read(out.pushed_off, Name::PlayerPushedOffFacingSprite);
    read(out.jumps, Name::PlayerArenaJumpingSprite);
    read(out.sinks_into_spring, Name::PlayerSpringSinkingSprite);
    read(out.flies_off_spring, Name::PlayerSpringFlyingSprite);
    read(out.spins, Name::PlayerSpringSpinningSprite);
    read(out.spins_again, Name::PlayerSpringSpinningAgainSprite);
}

void motion(Tables &t) {
    data::Reader speeds(data::at(Name::PlayerSpeed));
    for (Speed &speed : t.speeds) {
        speed.whole = speeds.word();
        speed.fraction = speeds.word();
    }
    const data::Pair ice = data::pair(data::at(Name::PlayerOnIce));
    t.ice_drive = ice.x;
    t.ice_step = ice.y;
    read_directions(t.pushed_off, [](int n) {
        constexpr int kRow = 8;
        data::Reader from(data::at(Name::PushedOffSpeeds) + uint32_t(n * kRow));
        const uint8_t across = from.byte(), signs = from.byte();
        return PushedOff{signs, across, from.byte()};
    });
    read_words(t.spring_directions, Name::PlayerSpringRandomDirection);
}

bool arenas(Tables &t, std::string &why) {
    read_directions(t.flung_out, [](int n) {
        const data::Words speeds = data::words(data::at(Name::FlungOutSpeeds) + uint32_t(n * 8));
        return FlungOut{data::words(Name::FlungOutPads)[n], data::words(Name::PlayerArenaFlungOutSprite)[n],
                        data::words(Name::PlayerArenaFlungOutFlags)[n], speeds[0], speeds[1], speeds[2], speeds[3]};
    });
    read_words(t.pipe_directions, Name::PlayerArenaPipeDirection);
    for (size_t n = 0; n < t.teleports.size(); n++)
        t.teleports[n] = {data::words(Name::PlayerArenaTeleportGfx)[n], data::words(Name::PlayerArenaTeleportCell)[n]};
    read_words(t.holes, Name::PlayerArenaHoleCell);

    constexpr size_t kSpeedFloors = 6;
    data::Reader floors(data::at(Name::SpeedFloorPictures));
    for (size_t n = 0; n < kSpeedFloors; n++) {
        const data::Pair floor = floors.pair();
        if (floor.y >= kSpeedLevels) { why = "a speed floor of arena 9 gives a speed there is not"; return false; }
        t.speed_floors.push_back({floor.x, floor.y});
    }
    read_words(t.next_speed_floors, Name::PlayerArenaSpeedFloorPicture);
    for (uint16_t picture : t.next_speed_floors)
        if (std::none_of(t.speed_floors.begin(), t.speed_floors.end(), [&](const SpeedFloor &f) { return f.picture == picture; })) {
            why = "arena 9 has a speed floor whose speed is not given";
            return false;
        }
    return true;
}

bool items(Tables &t, std::string &why) {
    constexpr uint16_t kEnd = 0xFFFF, kPressed = 0x8000;
    constexpr size_t kMostPresses = 250;            // (a player counts them in a byte)
    constexpr uint8_t kLosses = 0x0F;
    read_bytes(t.diseases, Name::PlayerItemsDisease);
    read_bytes(t.diseases_without_speed, Name::PlayerItemsDiseaseWithoutSpeed);
    read_bytes(t.diseases_with_heart, Name::PlayerItemsDiseaseWithHeart);
    data::Reader rhythm(data::at(Name::PlayerItemsPressRhythm));
    for (uint16_t step; (step = rhythm.word()) != kEnd;) {
        if (t.press_rhythm.size() == kMostPresses) break;
        t.press_rhythm.push_back({uint16_t(step & ~kPressed), bool(step & kPressed)});
    }
    if (t.press_rhythm.empty() || t.press_rhythm.size() == kMostPresses) { why = "the rhythm of the disease that presses the bomb button has no steps or no end"; return false; }
    read_bytes(t.losses, Name::PlayerItemsLosses);
    for (uint8_t &count : t.losses) count &= kLosses;
    for (size_t n = 0; n < t.loss_sorts.size(); n++) t.loss_sorts[n] = uint8_t(data::words(Name::PlayerItemsLossSort)[n] / 4);
    return true;
}

void computer(Tables &t) {
    for (size_t n = 0; n < t.computer_levels.size(); n++)
        t.computer_levels[n] = {data::words(Name::ComputerPatience)[n], data::words(Name::ComputerHoldsBomb)[n],
                                data::words(Name::ComputerClosesInTo)[n], data::words(Name::ComputerBombsWithin)[n]};
    read_words(t.wander_directions, Name::ComputerRandomWay);
    read_words(t.wander_cells, Name::ComputerWalk);
    read_words(t.short_wander_cells, Name::ComputerShortWalk);
}

}  // namespace

const Tables &all() { return g_tables; }

bool read(std::string &why) {
    Tables t{};
    poses(t.poses);
    motion(t);
    if (!arenas(t, why) || !items(t, why)) return false;
    computer(t);
    g_tables = std::move(t);
    return true;
}

}  // namespace player_tables
