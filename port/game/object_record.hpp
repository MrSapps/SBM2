// What the game knows about one object: a player, an enemy, a thing that moves or an effect.
//
// All kinds of objects share the first part (what they are, where they are, how they move, how they look). In
// the rest a kind keeps what only it needs, so one place has a name for each kind that uses it. Some code
// treats every object alike (a player's step is taken by anything that walks), so the places are fixed.
#pragma once
#include <cstddef>
#include <cstdint>

#include "asset_address.hpp"
#include "player_kit.hpp"

struct ObjectRecord {
    using Word = uint16_t ObjectRecord::*;      // one of the fields
    using Byte = uint8_t ObjectRecord::*;

    uint16_t state;                             // bit 15: in use; bits 0 and 1: runs left, runs up
    uint16_t mode;                              // see player::mode
    uint16_t flags;
    union { uint16_t palette, owner; };
    union {
        uint16_t slot_group, draw_order;
        uint16_t started;                       // it has just been made
        uint16_t flight_time;                   // of a thrown thing: a frame of its path
    };
    uint16_t : 16;
    uint16_t timer;                             // of the animation; kAnimationOver at its end
    union { uint16_t control, picture_flags; };

    // Pixels and fractions; the speeds are magnitudes, their signs are in `state`.
    uint16_t x, x_fraction, x_speed, x_speed_fraction;
    uint16_t y, y_fraction, y_speed, y_speed_fraction;
    uint16_t x_pull, x_pull_fraction, x_acceleration, x_acceleration_fraction;
    uint16_t pulled_to;                         // the directions it is pulled in (heading::)
    uint16_t own_palette;                       // while it flashes; of a player: its number
    uint16_t y_acceleration, y_acceleration_fraction;
    uint16_t y_pull, y_pull_fraction, x_limit, x_limit_fraction;
    union {
        uint16_t home_cell;                     // the cell of the block it waits under
        uint16_t stuck_cell;                    // of a computer player
    };
    union { uint16_t previous_cell, ease_step; };
    uint16_t y_limit, y_limit_fraction;

    union {
        struct {
            uint8_t tile_set;
            uint8_t burst_sound;                // bit 7: it hurts nobody
            uint8_t palette_id;
            uint8_t hit_points;                 // 0xFF: flames do nothing
            uint16_t kind_index;                // in the tables of scores and animations
        };
        struct {
            uint16_t bomb;                      // the bomb it stands for, or lifts
            uint8_t bomb_kind;                  // of that bomb, or of the last one placed
            AssetAddress path;                  // of a thrown thing: how it flies
        };
    };
    union {
        uint16_t speed;                         // of an enemy: whole pixels a frame
        uint16_t cell_step;                     // what a roll adds to the cell
    };
    union { uint16_t speed_fraction, distance; };
    union { uint16_t step, debris_code; };      // from cell to cell
    uint16_t target;                            // the cell it heads for
    uint16_t wait;                              // frames to stand still before the next move
    union {
        uint16_t animation;                     // the list of animations it uses
        uint16_t action;                        // of an enemy, the same: what it is busy with
    };
    union { uint16_t status, engaged; };        // see player::status
    union {
        uint16_t x_held;
        struct { uint8_t unused_54, home_hit_points; };
    };
    union { uint16_t animation_frame, home_speed; };
    union { uint16_t y_drive, home_speed_fraction; };
    uint16_t x_drive;
    uint16_t pushed;                            // the way the walls push it (a facing), 0: they do not
    uint16_t facing;                            // 2 right, 4 left, 8 down, 0x10 up
    uint16_t mount;                             // bit 15: it rides something
    uint16_t louie;                             // ... that object
    uint16_t unused_64;
    uint16_t kept_animation;                    // the walking animation while it is hurt or lifts
    uint16_t animation_flags;                   // bit 15: it runs; bit 1: dying; bit 0: hurt
    union { uint16_t animation_number, animation_set; };   // in its list; the set of a player's pictures
    union { uint16_t heading, shown_direction; };
    uint16_t pad;                               // the buttons of its pad, or what a computer player presses

    AssetAddress script;                        // the animation's next step
    uint8_t unused_73[3];
    AssetAddress frames;
    AssetAddress picture;                       // its pieces
    uint8_t unused_7C[2];
    uint16_t kind;
    uint8_t unused_80[8];
    union {
        uint16_t picture_tiles[9];              // of a player: the tiles of its picture, negative after the last
        struct {
            uint16_t base_tile, base_tile_kept; // of an enemy
            uint16_t unused_8C[2];
            AssetAddress animations[8];         // by `animation`
        };
        struct {
            uint16_t unused_88[9];
            uint16_t last_turns;                // the directions a computer player had in mind
            uint16_t unused_9C[2];
            uint16_t y_fast, y_fast_fraction, x_fast, x_fast_fraction;   // the speeds a player can move at
        };
    };
    uint16_t cell;
    uint16_t place;                             // the number of the cell's picture
    union {
        AssetAddress flight;                    // of a bomb a magnet or an enemy moves
        struct { uint16_t y_held, x_saved_direction; };
    };
    // The tiles seen at its corners, under it, and to its sides.
    uint8_t tile_bottom_right, tile_top_right, tile_top_left, tile_bottom_left;
    uint8_t tile;
    uint8_t tile_right, tile_left, tile_above, tile_below;
    uint8_t flash_time;                         // frames of flashing left; 0xFF: until it is stopped

    // What one kind of object keeps for itself.
    union {
        uint16_t random_number;                 // of a player
        uint16_t away_frames;                   // of the shooter
        uint16_t lifted_animation;              // of the lifter
        struct { uint8_t unused_BA, kept_hit_points; };
    };
    union {
        uint16_t carried;                       // the bomb a carrier holds or a moving bomb stands for
        uint16_t walked_frames, warm_count, lunge_count, blast_countdown;
        // Of the bomb eater: how far off it smells bombs.
        struct { uint8_t bomb_distance_right, bomb_distance_left, bomb_distance_up, bomb_distance_down; };
        struct {
            uint16_t unused_BC;
            union {
                uint16_t plan;                  // of a computer player
                uint16_t mount_state;           // of the shooter and the teleporter; see enemy::mount
                uint16_t attack, attack_count, moves_counted, hits_taken, noted_switch, dashed_cells, lunge_step;
                uint16_t pull_frames, leaves;
            };
        };
    };
    union {
        uint16_t move;                          // of an enemy: see enemy::Move
        uint16_t arrow_state;                   // of a rolling bomb
        uint16_t jumps_from;                    // the height a player comes down to
        uint16_t progress;                      // of the walk into a stage
    };
    union {
        uint16_t neighbour_cells[4];            // of an enemy, by heading
        struct {
            union {
                uint16_t sent_to;               // the direction a player is sent in
                uint16_t count;                 // frames left of what a machine does
                uint16_t facing_seen, landing_side, pad_landing, mounted_on, pad_copy, frames_held, push_side;
            };
            union {
                uint16_t landing_cell, pulled_bomb, way_back, push_step;
                struct { uint8_t pushes, turned_to; };       // of a player: at a door; in the air
            };
            union {
                uint16_t carried_set, cart_step, push_to;
                struct { uint8_t spring, air_time; };        // of a player: how far the spring is; frames in the air
            };
            union {
                uint16_t shadow;                // of a player in the air: that object
                uint16_t spit_count, push_from;
            };
        };
        struct {
            uint16_t unused_C2[3];
            uint16_t magnet_distances[4];       // up, right, down, left
        };
        struct {
            uint16_t unused_C2_too[4];
            union { uint16_t hindered, blocked_axes, leave_count, covered, charge_wait; };
            union {
                uint16_t arrival_cell;          // of a player on its way through a tunnel or the air
                uint16_t detour_legs, charge_x_speed;
                struct { uint16_t bomb_right, bomb_left; };    // of the bomb eater
                struct { uint8_t landing_y, take_off_y; };
                struct {
                    uint16_t unused_CC;
                    union { uint16_t held_frames, aim_copy, charge_x_speed_fraction, y_saved_direction; };
                };
            };
        };
    };
    union {
        uint16_t chase;                         // of an enemy: bit 7: it chases for good
        uint16_t busy, rider_state, caught_by, lunge_state, stun_guard;
    };
    union {
        uint16_t neighbour_tiles[4];            // of an enemy, by heading
        struct {
            union { uint16_t computer_level, wobble_step; };
            uint16_t rival, holds_bomb, since_bomb;          // of a computer player
        };
        struct {
            uint16_t unused_D2[3];
            uint16_t magnet_cells[4];
        };
        struct {
            uint16_t unused_D2_too[4];
            union { uint16_t facing_shown, lunge_frames, step_ahead; };
            union {
                uint16_t row_side, struck_tile, charge_y_speed, step_frames;
                struct { uint16_t bomb_up, bomb_down; };
                struct {
                    uint16_t unused_DC;
                    union { uint16_t reload, column_side, struck_cell, charge_y_speed_fraction, counted_cell; };
                };
            };
        };
    };

    union {
        PlayerKit kit;
        uint8_t owner_copy;                     // of a bomb on a belt
        struct {
            uint16_t unused_E0[5];
            uint16_t bomb_interval;             // of an enemy that places bombs
            union { uint16_t bomb_countdown, stuck_frames, pull_count, bitten_tile; };
            uint16_t bitten_cell;
        };
    };

    // Zeroes the fields from one to another, both included.
    void clear(Word first, Word last) {
        for (uint16_t *at = &(this->*first); at <= &(this->*last); at++) *at = 0;
    }
    // ... all that only its kind uses.
    void clear_own_fields() { clear(&ObjectRecord::random_number, &ObjectRecord::counted_cell); }
};
