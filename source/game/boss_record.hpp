// What the game keeps of a boss, and of each part, shot and flash it makes.
#pragma once
#include <cstdint>

struct DeathFlashLook;
namespace boss_tables { struct BlastArea; }

struct BossRecord {
    // What it does in a frame (Boss::enter); none: the record is free.
    using State = void (*)(uint16_t place);
    State state;
    State interrupted;                 // what it was doing when it was hurt

    // The records in the order they run in, by priority.
    uint8_t priority;
    uint16_t before, after;

    // Its picture: an animation (boss_sprites.hpp).
    uint32_t script;
    uint8_t pictures, picture, picture_frames;    // how many, the current one, the frames it stays
    uint8_t depth;                     // behind or in front of the arena
    uint8_t sheet, layer;              // the tiles, the colours
    uint16_t scene_step, scene_delay;  // of the one it is behind its sprites

    uint8_t facing;                    // see boss_facing
    uint8_t heading;                   // in sixteenths of the circle
    uint16_t x, y;
    uint8_t x_fraction, y_fraction;
    uint16_t rest_x;                   // where it stood when it started to die
    uint16_t speed_x, speed_y;

    uint16_t hit_points;
    uint16_t hit;                      // 0xFFFF: a flame or a thrown bomb has met it
    uint16_t hurt_timer;               // frames of the hurt flash left
    uint8_t blocks_sent;               // of its tiles, as it is set up

    // Its counters; a boss that does one thing after the other counts some of them with the same one.
    union { uint16_t countdown, phase_timer, bomb_wait, volley_wait; };
    union { uint16_t sweep_timer, scene_timer; };
    union { uint16_t slam_cooldown, blast_timer; };
    union { uint16_t volley_timer, run_timer; };
    uint16_t blink_timer, timer, turn_timer, life;
    uint16_t slam_timer, waypoint, run_direction;                               // the final boss
    uint16_t drop_step;                                                         // its arm
    uint16_t aim_timer, stuck, turns_left;                                      // its balls
    uint16_t taken_over;                                                        // the ball that this one was
    uint16_t bounce_timer, hold_timer, chase_timer, open_timer;                 // the bouncer, its eye
    uint16_t travel_timer, wait_extra, offset_pick, fall_timer, tries;          // the dropper, its bombs
    uint16_t direction, step_timer, fuse_timer;                                 // the robot, its bomb; a ball
    uint16_t walk_timer, strike_timer, strike_cooldown, seen_side;              // the sun
    uint16_t charge_timer, side, reach, segment, contact_x, contact_y;          // its flare, arms and hands

    const boss_tables::BlastArea *blast_area;      // of an explosion: where its sparks appear
    const DeathFlashLook *look;        // of a white-out
};

constexpr int kMostBossRecords = 32;

namespace boss_facing {
constexpr uint8_t Left = 0x80, Up = 0x40;
}
