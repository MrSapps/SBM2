// The numbers of the bosses as the asset files give them (docs/assets.md): read once, before the game starts.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace boss_tables {

struct Point {
    int16_t x, y;                       // pixels
};
struct Speed {
    int16_t x, y;                       // 256ths of a pixel a frame
};
// Its edges, in pixels from the boss or the part it belongs to.
struct Box {
    int16_t left, right, top, bottom;
};
// Where a blast makes its sparks: the size, and how far to the left and above it starts.
struct BlastArea {
    uint16_t width, left, height, above;
};

// A picture that changes.
struct SceneStep {
    uint32_t map;
    uint16_t frames;
};
using Scene = std::vector<SceneStep>;

// The colours of a boss that is hurt.
struct RowColours {
    uint8_t row;                        // of the palette
    uint32_t colours;
};
struct HurtFlash {
    struct Look {
        uint8_t hit_points;             // for up to so many; 0: for any
        std::vector<RowColours> rows;
    };
    std::vector<Look> looks;            // the last one is for any
    std::vector<RowColours> between;    // on the frames between
};

// What every boss has.
struct Body {
    Box touch;                          // the player dies in there
    Box bombs;                          // a thrown bomb hurts it in there
    BlastArea blast;
    HurtFlash hurt;
};

struct Sun {
    Body body;
    Box beside_left, beside_right;      // it strikes a player there
    Box hand;
};
struct Dropper {
    Body body;
    std::array<Point, 16> spots;        // that it goes to
    Scene mouth;
    std::array<Point, 64> landing;      // from the player, by the byte they are read from (see DroppedBomb::pick_cell)
};
struct Bouncer {
    Body body;
    Box part;                           // of a shot
    std::array<Speed, 8> ring;
    Scene chase;
    std::array<uint32_t, 13> eye_opening;
    std::array<uint32_t, 8> eye_looks, eye_chase_looks;     // by where the player is, in eighths of the circle
};
// By direction: up, right, down, left.
template <class T> using ByDirection = std::array<T, 4>;
struct Robot {
    Body body;
    Box sight;                          // it puts a bomb down for a player in there
    ByDirection<uint32_t> animations;
    ByDirection<Speed> speeds;
    std::array<uint16_t, 16> directions;    // that it turns to, by where the player is
};
struct Ball {
    Box touch;
    ByDirection<Speed> speeds;
    ByDirection<Point> ahead;           // what it looks at before it rolls on
    struct Lanes {
        Box ahead, to_its_right, to_its_left;
    };
    ByDirection<Lanes> lanes;           // where it looks for the player
    ByDirection<uint32_t> animations;
};
struct Final {
    Body first, second;                 // its two forms
    std::vector<Point> first_points, second_points;     // where they feel flames
    std::array<Scene, 4> first_scenes;  // the fewer hit points, the later
    std::array<BlastArea, 2> splits;    // when it loses a part
    Box slam;                           // it slams on a player in there
    Scene second_scene;
    std::array<Point, 16> waypoints;
    Box waypoint_reached;
    std::array<std::array<Speed, 16>, 3> second_speeds;     // by heading; the fewer hit points, the later
    std::array<uint16_t, 8> run_directions;
    Ball ball;
};

struct Tables {
    std::vector<Point> flame_points;            // where most of them feel flames
    std::array<Speed, 16> heading_speeds;       // of the bouncer and its seekers
    Sun sun;
    Dropper dropper;
    Bouncer bouncer;
    Robot robot;
    Final final;
};

// Takes them from the loaded data. False if something in there makes no sense: `why` says what.
bool read(std::string &why);
const Tables &all();

}  // namespace boss_tables
