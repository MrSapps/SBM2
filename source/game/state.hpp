// What the game remembers from frame to frame, by what it is about. A copy of it is a complete save.
#pragma once
#include <cstdint>

#include "bomb_record.hpp"
#include "boss_record.hpp"
#include "field.hpp"
#include "flow.hpp"
#include "graphics.hpp"
#include "object_record.hpp"
#include "scene_record.hpp"

namespace sound { enum class Music : uint8_t; }

constexpr int kMostPlayers = 4, kMostPads = 5;

// A step of a computer's way: a heading (0: it waits) and the cells to go.
struct RouteStep { uint16_t way, cells; };

// What a battle is played with, as the menu before it sets it.
struct BattleOptions {
    enum PlayedBy : uint16_t { Person = 0, Computer = 1, Nobody = 2 };
    static constexpr uint16_t kNone = 0xFFFF;

    uint16_t characters[kMostPlayers] = {};
    uint16_t played_by[kMostPlayers] = {};
    uint16_t time_limit = 0;               // which of the menu's; in a stage: its minutes
    uint16_t level_of_computers = 0;
    uint16_t battles_to_win = 0;
    uint16_t golden_bomber = 0;
    uint16_t champion = 0;                 // the last winner's number, 0x8n00 once it is crowned, or kNone
    uint16_t prize = 0;                    // ... what it won in the lottery, or kNone
};

// Every one for itself, or two against two.
enum Match : uint16_t { kSingleMatch = 1, kTagMatch = 2 };

// An animation that goes step by step. It rests while bit 15 of the step is set.
struct StepCounter {
    uint16_t step = 0, frames_left = 0;
};

// The buttons of a pad.
struct PadButtons {
    uint16_t before = 0, pressed = 0, held = 0;
};

// What has been loaded for a stage, by number, up to the one with bit 15; and where it is now.
struct Loaded {
    uint16_t ids[33] = {}, at[33] = {};
};

// The bombs. One goes by a number: kFirst + kStep * its place; the place after the last takes what is done to a
// bomb there was no room for.
struct BombsState {
    static constexpr int kMost = 40;
    static constexpr uint16_t kFirst = 0x2000, kStep = 0x100;

    BombRecord records[kMost + 1] = {};
    uint16_t list[kMost + 1] = {};         // those that are live, 0xFFFF-ended
    uint16_t random_step = 0;              // goes through the frame's random numbers
    uint16_t tile_under = 0;               // the moving bomb
    uint16_t last_kicked = 0;
    uint16_t looked_at = 0;                // by a mini-boss

    BombRecord &record(uint16_t id) {
        const int place = uint16_t(id - kFirst) / kStep;
        return records[place < kMost ? place : kMost];
    }
    const BombRecord &record(uint16_t id) const { return const_cast<BombsState *>(this)->record(id); }
};

struct GameState {
    flow::Stack to_do = {};                // of this frame and the next
    // A place in pixels and fractions of them.
    struct Place {
        uint16_t x = 0, x_fraction = 0, y = 0, y_fraction = 0;
    };

    // The frame being made and what the screen does with it.
    struct {
        uint16_t logic_done = 0;           // a frame's logic is through: it can be shown
        uint16_t loading = 0;              // a stage is loading: frames are only counted
        uint8_t brightness = 0;            // of the screen; 0x80: dark
        uint16_t shown = 0;                // frames shown with their logic done
        uint16_t shown_high = 0;           // counts on when `shown` wraps
        uint16_t count = 0;                // all frames
        uint16_t scene_shown = 0;          // a scene is on the screen, not the play field
    } frame;
    // The stage and what stands on it.
    struct {
        uint16_t number = 0;               // world << 4 | stage - 1
        uint16_t set_up_again = 0;         // the scenes ask for the title's set-up
        uint16_t y_mask = 0;               // keeps an object's y on the field
        uint16_t x_mask = 0;
        uint16_t shown = 0;                // the stage the game wants
        uint16_t machine_frames = 0;       // the moving part of a world's machine: frames left
        uint16_t machine_version = 0;
        uint16_t machine_set_up = 0;
        uint16_t furnace = 0;              // bit 0: a bomb went off in it
        uint16_t furnace_time = 0;
        uint16_t belts_run = 0;            // bit 15: bombs ride the belts
        uint16_t tiles_end = 0;
        uint16_t upload_to = 0;
        uint16_t upload_from = 0;
        uint16_t next_palette = 0;
        uint16_t ember_first = 0;          // the embers' first picture
        uint16_t push_block_palette = 0;
        uint16_t push_block_first = 0;
        uint16_t magnet_target = 0;        // the cell a magnet looks at
        uint16_t over = 0;                 // bit 15: the stage or battle is closing, the clock stops
        uint16_t switches_done = 0;
        uint16_t fade_wait = 0;
        uint16_t wait = 0;                 // held at 0 while a boss' scene plays
        uint16_t progress = 0;             // bit 15: the boss' scene is over
        uint16_t intro_runs = 0;           // the mini-bosses wait for it
        uint16_t walk_in = 0;              // how far the walk in is
        uint16_t walk_in_quarter = 0;      // the quarter of the screen it started in
        uint16_t unread = 0;               // counts every second frame; nothing reads it
        uint16_t leaving_frames = 0;       // a stage that is left goes on for this long
        Loaded tile_sets, palettes;        // of the objects
    } stage;
    FieldState field;
    GraphicsState graphics;
    // The objects, and the list of all of them while it is gone through.
    struct {
        ObjectRecord records[32] = {};  // the players first
        ObjectRecord extra[16] = {};    // of a stage: only pictures

        // An object goes by a number: 0x8000 + 0x100 * its place, the extra ones 0xF000 + 0x100 * their place.
        ObjectRecord &record(uint16_t id) {
            return id >= 0xF000 ? extra[id >> 8 & 15] : records[id >> 8 & 31];
        }


        // Those that live, made anew each frame, the players first: the cell each stands on and the one
        // it heads for (0: nowhere) let enemies keep out of each other's way. 0xFFFF ends each list.
        uint16_t list[64] = {};
        uint16_t cells[64] = {};
        uint16_t targets[64] = {};

        uint16_t last_cell_tested = 0;     // by an enemy, for other enemies
        uint16_t last_step = 0;            // of the last kick or push
        uint16_t rebuilt = 0;              // cleared as the list is made
    } objects;
    // The sounds that wait to be played.
    struct {
        uint8_t waiting[16] = {};
        uint16_t head = 0;                 // the next one to be played
        uint16_t tail = 0;                 // the first free place
        sound::Music music{};              // the tunes that are loaded
    } sounds;
    // How the game is played.
    struct {
        uint16_t flags = 0;                // bit 15: a battle
        uint16_t frames_to_close = 0;      // a battle that is over plays on for this long
        uint16_t lives = 0;                // left; below 1 the game is over
        uint16_t jumping_battle = 0;       // a battle in which everybody can jump
    } mode;
    // The random numbers.
    struct {
        uint16_t seed = 0;
        uint16_t numbers[16] = {};         // the first is this frame's; the others are from some frames before
    } random;
    // The password screen.
    struct {
        uint16_t secret_found = 0;         // the secret password was entered
        uint16_t index = 0;
        uint16_t last_entered[4] = {};     // what the screen starts with
    } password;
    // The boss and the scenes around it.
    struct {
        uint16_t beaten = 0;               // 0xFFFF: the stage ends
        uint16_t player_safe = 0;          // nothing hurts the player
        uint8_t saved_hearts = 0;          // the player's, for after the scene
        uint16_t forced_pad = 0;           // what the pad does in the escape scene
        uint16_t touches_player = 0;       // in this frame
        uint16_t frames = 0;               // since it came; of a scene, too
        uint16_t bombs_dropped = 0;
        BossRecord records[kMostBossRecords + 1] = {};   // (the last is what does not fit)
    } boss;
    // The menus.
    struct {
        uint16_t mode_played = 0;
        uint16_t extra_arenas = 0;
        uint16_t match = 0;                // Match
        uint16_t rule_row = 0;
        uint16_t arena = 0;
        BattleOptions options;             // as they are set; they outlast a battle
        uint16_t picks[kMostPlayers] = {}; // the character a player is on
        uint16_t player_row = 0;
    } menu;
    // What enemies share.
    struct {
        uint16_t last_heading = 0;         // the heading asked for last
        uint16_t rider_frames = 0;         // the rider's frame counter
        uint16_t lane_end = 0;             // the cell the last lane ended on
        uint16_t track_code = 0;
        uint16_t dispatch_guard = 0;
        uint16_t sight_range = 0;          // of the last look, in cells
        uint16_t sight_flags = 0;
        uint16_t pull_claim = 0;           // bit 15: a puller holds the player
        uint16_t pull_owner = 0;           // ... this one
        uint16_t linger_count = 0;         // a mini-boss' frames on one cell
        uint16_t linger_cell = 0;          // ... that cell
        uint16_t linger_mark = 0;          // the cell it marked; 0: none
    } enemies;
    // The player of a stage.
    struct {
        uint16_t hazard_cell = 0;          // where a hazard caught a player last
        uint16_t hazard = 0;               // what hurt a player last: 0 a flame, 1 and 2 the stage's hazards
        uint16_t pad_mask = 0;             // what a player that is pushed can still press
        uint16_t continues = 0;
        uint16_t score_hundreds = 0;       // the score / 100
        uint16_t held = 0;                 // a scene has the player: it can't move
        uint16_t blast_on_special = 0;     // a blast reached a special cell
        PlayerKit kept_kit = {};           // from one stage to the next
        Place before;                      // where it was before the step of this frame
    } player;
    BombsState bombs;
    // A battle: its options and how it goes.
    struct {
        uint16_t next_player = 0;          // who draws the next character
        uint16_t winner = 0;               // of the last battle
        uint16_t meetings = 0;             // a bit a pair of players: on one cell since they swapped
        uint16_t contacts = 0;             // a bit a pair of players
        uint16_t two_crowds = 0;
        BattleOptions options;
        uint16_t wins[kMostPlayers] = {};
        // Players that touch: a crowd of up to four, or two of two. A player's address each, 0-ended.
        uint16_t crowds[2][kMostPlayers] = {};
        uint16_t crowds_kept[2][kMostPlayers] = {};   // as they were before they moved
    } battle;
    // The clock of a stage or battle.
    struct {
        uint16_t runs = 0;                 // 0 once the time is up
        uint16_t minute_digit = 0;         // as it is shown
        uint16_t ten_digit = 0;
        uint16_t second_digit = 0;
        uint16_t minutes = 0;
        uint16_t seconds = 0;
        uint16_t frames = 0;               // into the second, 0x40 a second
        uint16_t warning = 0;              // of the time running out
    } clock;
    // The colours that change.
    struct {
        uint16_t blink = 0;                // bit 4 the exit, bit 3 - n player n, bit 11 - n the one below
        uint16_t exit_blink_wait = 0;      // frames left
        uint16_t light = 0;                // which are in place when the light goes
        uint16_t sick_wait[kMostPlayers] = {};    // frames left, like the exit's
    } colours;
    // The status bar: the tiles of the digits it shows.
    struct {
        uint8_t score[5] = {};
        uint8_t clock[3] = {};             // minutes, tens, ones
    } hud;
    // The players that the computer plays.
    struct {
        RouteStep routes[kMostPlayers][64] = {};
    } computers;
    // The demo the title plays.
    struct {
        uint16_t frames = 0;
        uint16_t stage = 0;
    } demo;
    // The machines of a battle's arena.
    struct {
        uint16_t belt_version = 0;
        uint16_t belts = 0;                // bit 0 fast, bit 1 reversed
        uint16_t colour_version = 0;
        uint16_t cells = 0;
        uint16_t bounces_off = 0;          // a player came down on a bomb
        uint16_t tunnels_busy = 0;
        uint16_t lights_calls = 0;
        uint16_t lights_bright = 0;
        StepCounter doors[4];
        StepCounter fires[2];
        uint16_t fire_colours[2] = {};     // the palette bits of a fire's pictures
        StepCounter belt_lever, speed_lever;
        uint16_t travellers[2] = {};       // the object in each of the two tunnels
        uint16_t colour_frames = 0, belt_frames = 0;   // until the colours change
    } arena;
    // The blocks that fall at the end of a battle.
    struct {
        uint16_t frames_to_next = 0;
        uint16_t place = 0;                // the one looked at last
        uint16_t state = 0;
        uint16_t next_place = 0;           // in the order of the places
        uint16_t cell = 0;                 // where it falls
        uint16_t gfx = 0;
        uint16_t rush = 0;                 // bit 15: the next one grows at once
        uint16_t sweep_offset = 0;
        uint16_t floor_state = 0;
        uint16_t fall_wait = 0;            // frames until the next picture of the block that falls
        uint16_t picture = 0;              // ... its number
    } blocks;
    // Where the picture of the play field is.
    struct {
        uint16_t drift = 0;
        uint16_t drift_fraction = 0;
        uint16_t step_x = 0, step_x_fraction = 0;   // how far it moved in this frame
        uint16_t step_y = 0, step_y_fraction = 0;
        uint16_t moved = 0;                // which way it moved in this frame
        uint16_t seen_x = 0;               // where the player was when the picture last moved
        uint16_t seen_y = 0;
        uint16_t frozen = 0;
        uint16_t layer1_y = 0;
        uint16_t stage_y = 0;
        uint16_t layer3_y = 0;
        uint16_t layer1_x = 0;
        uint16_t stage_x = 0;
        uint16_t layer3_x = 0;
        uint16_t x_fraction = 0;           // the part of a pixel
    } scroll;
    // The part of the stage the screen can show.
    struct {
        uint16_t left = 0;
        uint16_t top = 0;
        uint16_t width = 0;
        uint16_t height = 0;
        uint16_t right = 0;                // the last place that still fills the screen
        uint16_t bottom = 0;
    } window;
    // The stage's exit.
    struct {
        uint16_t blocked = 0;              // bit 15: it can't be used
        uint16_t gate_cell = 0;
        uint16_t panels = 0;               // 0xFFFF: none; bit 0: the panels turn; bit 15: all are done
        uint16_t open_count = 0;           // frames since it started to open
        uint16_t sounded = 0;              // bit 15: the first sound was played
    } exit;
    // How an enemy hunts the player: the decision at work.
    struct {
        uint16_t cleared = 0;
        uint16_t way = 0;                  // the heading it decided on
        uint16_t state = 0;
        uint16_t towards_player = 0;       // the heading on the further axis
        uint16_t towards_player_x = 0;
        uint16_t towards_player_y = 0;
        uint16_t corridor_way = 0;         // the corridor it walks
        uint16_t corridor_flags = 0;
    } hunt;
    // The control pads as they are read for a frame.
    struct {
        uint16_t buttons[kMostPads] = {};
        bool plugged[kMostPads] = {};
    } pads;
    // The pause.
    struct {
        uint16_t latch = 0;
        uint16_t locked = 0;               // the player is on the way out
    } pause;
    // A scene: a screen that is not the play field.
    struct {
        uint8_t fade_level = 0;
        uint8_t fades = 0;
        uint16_t frame = 0;                // frames of the screen; the pictures move by it
        uint16_t random_place = 0;         // in the list of random numbers
        uint16_t random_behind = 0;        // the place 24 before it
        uint16_t centre_x = 0;             // of the plane that turns
        uint16_t centre_y = 0;
        uint16_t matrix_a = 0;
        uint16_t matrix_b = 0;
        uint16_t matrix_c = 0;
        uint16_t matrix_d = 0;
        uint16_t scale = 0;
        uint16_t angle = 0;
        uint16_t plane_settings = 0;       // what is beyond its edges
        uint16_t last = 0;                 // the last choice of a menu
        uint16_t first = 0;                // ... and the first
        uint16_t scroll1_x = 0;
        uint16_t scroll1_y = 0;
        uint16_t scroll2_x = 0;
        uint16_t scroll2_y = 0;
        uint16_t all_have_trophies = 0;    // everybody has one
        uint16_t pressed_on_any_pad = 0;
        uint16_t pressed = 0;              // newly, on any pad
        PadButtons pads[kMostPads];
        uint16_t repeat_wait = 0;          // until a button that is held acts again
        TaskRecord tasks[kMostTasks] = {};
    } scene;
    // The title screen.
    struct {
        uint16_t demo_runs = 0;
        uint16_t frames_counted = 0;
        uint16_t presses_right = 0;
        uint16_t demo_on = 0;
        uint16_t idle = 0;
    } title;
};

// The one the game runs on.
extern GameState *g_state;
