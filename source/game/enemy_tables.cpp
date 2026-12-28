#include "enemy_tables.hpp"

#include <tuple>
#include <utility>

#include "data.hpp"
#include "shared_constants.hpp"

namespace enemy {
namespace {

using data::Name;

constexpr int kFirstBomber = 36, kLastBomber = 40;      // the mini bosses
constexpr size_t kMostAnimations = 7, kMostPlaced = 64;

Tables g_tables;

bool is_somewhere(uint32_t place) { return place >= data::kFirst && place - data::kFirst < data::size; }

template <size_t N>
void read(std::array<uint16_t, N> &out, Name table) {
    data::Reader from(data::at(table));
    for (uint16_t &value : out) value = from.word();
}

// Up to a word that is negative.
std::vector<uint16_t> list(Name table) {
    std::vector<uint16_t> out;
    data::Reader from(data::at(table));
    for (uint16_t value; is_somewhere(from.at()) && !((value = from.word()) & 0x8000);) out.push_back(value);
    return out;
}

std::vector<int16_t> wobble(Name table) {
    constexpr uint16_t kEnd = 0x8000;
    std::vector<int16_t> out;
    data::Reader from(data::at(table));
    for (uint16_t value; is_somewhere(from.at()) && (value = from.word()) != kEnd;) out.push_back(int16_t(value));
    return out;
}

Speed speed(data::Reader &from) {
    const uint16_t whole = from.word();
    return {whole, from.word()};
}

class Reading {
public:
    explicit Reading(std::string &why) : why_(why) {}

    bool kinds(Tables &t) const {
        for (int kind = 0; kind < kKinds; kind++) {
            Traits &traits = t.kinds[kind];
            const uint32_t row = data::packed_places(Name::ObjectProperties)[kind];
            if (is_somewhere(row) && !properties(traits, kind, row)) return false;
            if (!animations(traits, kind)) return false;
        }
        return true;
    }

    bool stages(Tables &t) const {
        for (int stage = 0; stage < kStageNumbers; stage++) {
            const uint32_t list = data::packed_places(Name::LevelObjects)[stage];
            if (is_somewhere(list) && !placed(t.stages[stage], stage, list)) return false;
        }
        return true;
    }

private:
    bool fail(const std::string &what) const {
        why_ = what;
        return false;
    }

    bool properties(Traits &traits, int kind, uint32_t row) const {
        const std::string name = "the enemies of kind " + std::to_string(kind);
        data::Reader from(row);
        traits.tile_set = from.byte();
        traits.burst_sound = from.byte();
        traits.palette = from.byte();
        traits.hit_points = from.byte();
        const uint16_t score_class = from.word() / 2;
        traits.score_class = uint8_t(score_class);
        traits.speed.whole = from.byte();
        traits.speed.fraction = uint16_t(from.byte() << 8);
        if (kind >= kFirstBomber && kind <= kLastBomber) {
            traits.bomber.speeds = from.byte();
            traits.bomber.bombs = from.byte();
            traits.bomber.flames = from.byte();
            traits.bomber.bomb_kind = from.byte();
            traits.bomber.interval = from.word();
        }
        if (traits.tile_set >= kTileSets) return fail(name + " have a tile set that is not there");
        if (score_class >= std::tuple_size<decltype(Tables::deaths)>::value) return fail(name + " have a score class that is not there");
        if ((traits.burst_sound & 0x7F) >= std::tuple_size<decltype(Tables::burst_sounds)>::value)
            return fail(name + " have a burst sound that is not there");
        return true;
    }

    bool animations(Traits &traits, int kind) const {
        const uint32_t list = data::packed_places(Name::ObjectAnimations)[kind];
        if (!is_somewhere(list)) return true;
        for (data::Reader from(list); data::word(from.at()) != kListEnd;) {
            if (traits.animations.size() == kMostAnimations || !is_somewhere(from.at()))
                return fail("the enemies of kind " + std::to_string(kind) + " have too many lists of animations");
            traits.animations.push_back(from.place());
        }
        return true;
    }

    bool placed(std::vector<Placed> &out, int stage, uint32_t list) const {
        const std::string name = "stage " + std::to_string(stage >> 4) + "-" + std::to_string((stage & 15) + 1);
        for (data::Reader from(list); data::word(from.at()) != kListEnd;) {
            if (out.size() == kMostPlaced || !is_somewhere(from.at())) return fail("too much stands in " + name);
            const data::Pair at = from.pair();
            const uint16_t kind = from.word();
            if (kind >= kKinds || is_missing(kind)) return fail("a thing in " + name + " has a kind that is not there");
            out.push_back({at.x, at.y, kind});
        }
        return true;
    }

    // Some numbers have no row.
    static bool is_missing(uint16_t kind) { return !is_somewhere(data::packed_places(Name::ObjectProperties)[kind]); }

    std::string &why_;
};

void damage(Tables &t) {
    const data::Words scores = data::words(Name::EnemyDamageDeathScore), animations = data::words(Name::EnemyDamageDeathAnim);
    for (size_t i = 0; i < t.deaths.size(); i++) t.deaths[i] = {scores[uint32_t(i)], animations[uint32_t(i)]};
    read(t.burst_sounds, Name::EnemyDamageDeathSound);
    t.harmless = list(Name::EnemyNeverHurts);
    t.stay_hidden = list(Name::EnemyExitKeepsKind);
}

void gadgets(Tables &t) {
    const data::Words motions = data::words(Name::EnemiesGadgetsPushState);
    const data::Pairs speeds = data::pairs(Name::EnemiesGadgetsPushSpeedX);
    const data::Words tunnel = data::words(Name::EnemiesGadgetsCartTunnelAnim), open = data::words(Name::EnemiesGadgetsCartAnim),
                      player = data::words(Name::EnemiesGadgetsCartPlayerSprite);
    for (uint32_t side = 0; side < kSides; side++) {
        t.pushed_blocks[side] = {motions[side], speeds[side].x, speeds[side].y};
        t.carts[side] = {tunnel[side], open[side], player[side]};
    }
    const data::Words pads = data::words(Name::FlungOutPads), aboard = data::words(Name::EnemiesGadgetsBoardingState),
                      ashore = data::words(Name::EnemiesGadgetsLeavingState);
    for (uint32_t heading = 0; heading < kHeadingBits; heading++) t.shuttle[heading] = {pads[heading], aboard[heading], ashore[heading]};

    read(t.jump_pad_motions, Name::EnemyJumpPadThrowState);
    for (const auto &[axis, table] : {std::pair(&t.jump_across, Name::EnemyJumpPadThrowX), std::pair(&t.jump_down, Name::EnemyJumpPadThrowY)}) {
        data::Reader from(data::at(table));
        axis->speed = speed(from);
        axis->change = speed(from);
    }
    t.wobble = wobble(Name::EnemiesCarriedMagnetWobble);
    t.wobble_back = wobble(Name::EnemiesCarriedMagnetWobbleBack);
}

void mounts(Tables &t) {
    read(t.mount_animations, Name::EnemiesWorld3MountAnim);
    data::Reader from(data::at(Name::EnemiesWorld3RiderFlight));
    const data::Words motions = data::words(Name::EnemiesWorld3RiderFlightState);
    uint32_t side = 0;
    for (RiderFlight &flight : t.rider_flights) {
        flight.x = speed(from);
        flight.y_speed = from.word();
        flight.fall_fraction = from.word();
        flight.motion = motions[side++];
    }
}

}  // namespace

const Tables &all() { return g_tables; }

bool read_tables(std::string &why) {
    Tables t{};
    const Reading reading(why);
    if (!reading.kinds(t) || !reading.stages(t)) return false;
    for (size_t set = 0; set < t.tile_sets.size(); set++) t.tile_sets[set] = data::packed_places(Name::StageObjectsTileSet)[uint32_t(set)];
    read(t.gate_animations, Name::GateAnimations);
    damage(t);
    gadgets(t);
    mounts(t);
    g_tables = std::move(t);
    return true;
}

}  // namespace enemy
