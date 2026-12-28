#include "bomb_tables.hpp"

#include <map>
#include <utility>

#include "data.hpp"

namespace bomb_tables {
namespace {

using data::Name;

Tables g_tables;

// Up to a word that is negative. False if there is none, or nothing before it.
bool pictures(std::vector<uint16_t> &out, uint32_t list) {
    constexpr size_t kMost = 255;                   // (a bomb counts them in a byte)
    for (data::Reader from(list); data::holds(from.at()) && out.size() <= kMost;) {
        const uint16_t picture = from.word();
        if (picture & 0x8000) return !out.empty();
        out.push_back(picture);
    }
    return false;
}

bool kinds(Tables &t, std::string &why) {
    for (int n = 0; n < kKinds; n++) {
        Kind &kind = t.kinds[size_t(n)];
        const uint32_t list = data::places_in(Name::BombAnimTable)[uint32_t(n)];
        if (!data::holds(list)) kind.pictures = {0};       // (no such bomb)
        else if (!pictures(kind.pictures, list)) { why = "the pictures of bomb " + std::to_string(n) + " do not end"; return false; }
        kind.sprite = data::words(Name::BombSprites)[uint32_t(n)];
        kind.falling_sprite = data::words(Name::MovingBombFallingBomb)[uint32_t(n)];
    }
    constexpr uint32_t kFallingItem = 15;           // (in the place of a bomb there is not)
    t.falling_item = data::words(Name::MovingBombFallingBomb)[kFallingItem];
    if (pictures(t.throwers_pictures, data::at(Name::BombAnimAlt))) return true;
    why = "the pictures of a thrower's bomb do not end";
    return false;
}

bool blasts(Tables &t, std::string &why) {
    constexpr uint8_t kEnd = 0xFF;
    constexpr size_t kMostSteps = 32;
    data::Reader frames(data::at(Name::BombsBlastStepLength));
    for (uint8_t n; (n = frames.byte()) != kEnd && t.blast_frames.size() < kMostSteps;) t.blast_frames.push_back(n);
    if (t.blast_frames.empty() || t.blast_frames.size() == kMostSteps) { why = "a blast has no steps or no end"; return false; }
    const uint32_t flames = data::at(Name::BombsFlameTable);
    for (size_t piece = 0; piece < t.flames.size(); piece++) {
        data::Reader from(data::beside(flames, data::words(flames)[uint32_t(piece)]));
        for (size_t step = 0; step < t.blast_frames.size(); step++) t.flames[piece].push_back(from.word());
    }
    return pictures(t.note_cells, data::at(Name::BombsStage5NoteCell)) || (why = "the note cells of arena 6 do not end", false);
}

// The flights: for each distance a list of places by direction, for each of those the steps.
class ReadFlights {
public:
    explicit ReadFlights(std::vector<FlightStep> &steps) : steps_(steps) { steps_.push_back({kLanded, 0, 0}); }

    bool operator()(Flights &out, Name table) {
        for (uint32_t distance = 0; distance < kDistances; distance++) {
            const uint32_t list = data::places_in(table)[distance];
            if (!data::holds(list)) return false;
            const data::Places places = data::places_in(list);
            ByDirection<uint32_t> &flights = out[distance];
            if (!flight(flights.right, places[1]) || !flight(flights.left, places[2]) || !flight(flights.down, places[4]) ||
                !flight(flights.up, places[8]))
                return false;
        }
        return true;
    }

private:
    bool flight(uint32_t &out, uint32_t place) {
        constexpr size_t kMostSteps = 0x10000;
        if (!data::holds(place)) return false;
        const auto [known, is_new] = starts_.emplace(place, uint32_t(steps_.size()));
        out = known->second;
        if (!is_new) return true;
        for (data::Reader from(place); data::holds(from.at()) && steps_.size() < kMostSteps;) {
            const uint16_t motion = from.word();
            if (motion == kLanded) {
                steps_.push_back({kLanded, 0, 0});
                return true;
            }
            const data::Pair speed = from.pair();
            steps_.push_back({motion, speed.x, speed.y});
        }
        return false;
    }

    std::vector<FlightStep> &steps_;
    std::map<uint32_t, uint32_t> starts_;           // by place
};

bool flights(Tables &t, std::string &why) {
    ReadFlights read(t.flight_steps);
    if (!read(t.throws, Name::BombThrowPaths) || !read(t.bounces, Name::BouncePaths) || !read(t.item_flights, Name::ThrowPaths)) {
        why = "a flight of a bomb or an item is missing or does not end";
        return false;
    }
    const data::Words motions = data::words(Name::FlightFlags);
    t.flight_motions = {motions[0], motions[1], motions[2], motions[4], motions[8]};
    for (uint32_t n = 0; n < kChances; n++) {
        t.scatter_directions[n] = data::words(Name::ScatterDirection)[n];
        t.scatter_distances[n] = data::words(Name::MovingBombFlightDistance)[n];
        if (t.scatter_distances[n] >= kDistances) { why = "a bomb flies further than there are flights for"; return false; }
    }
    return true;
}

}  // namespace

const Tables &all() { return g_tables; }

bool read(std::string &why) {
    Tables t{};
    if (!kinds(t, why) || !blasts(t, why) || !flights(t, why)) return false;
    for (uint32_t n = 0; n < t.magnets.size(); n++)
        t.magnets[n] = {data::words(Name::MagnetGfx)[n], data::words(Name::MagnetTile)[n], data::words(Name::MagnetScanStep)[n]};
    g_tables = std::move(t);
    return true;
}

}  // namespace bomb_tables
