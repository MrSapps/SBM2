// The variables of a stage's and a battle's frames as they start: see stage_start.hpp.
#include "stage_start.hpp"

#include "screen.hpp"
#include "hud.hpp"
#include "tiles.hpp"
#include "wram.hpp"
#include "data.hpp"

namespace rom {
namespace {
inline uint16_t stage_minutes(uint16_t stage) { return wram::rom16(data::at(data::Name::StageMinutes) + 2u * stage); }
inline uint16_t battle_minutes(uint16_t option) { return wram::rom16(data::at(data::Name::BattleMinutes) + 2u * option); }
}  // namespace
}  // namespace rom

namespace stage {
namespace {

constexpr uint16_t kNone = 0xFFFF;

uint16_t &mode() { return g_state->mode.flags; }
bool in_demo() { return mode() & game_mode::Demo; }

void begin(uint16_t field_mask) {
    g_state->stage.y_mask = field_mask;
    g_state->stage.x_mask = field_mask;
    g_state->stage.shown = g_state->stage.number;
    mode() = mode() | game_mode::Plays;
    if (in_demo()) mode() = game_mode::Battle | game_mode::Demo;
}

void run_from_here() {
    mode() = mode() & uint16_t(~(game_mode::BombsWait | game_mode::MapHeld));
    g_state->frame.logic_done = 0;
    g_state->frame.scene_shown = 0;
    g_state->clock.runs = 0xFFFF;
}

// Off or 0 as either starts.
void clear_common() {
    GameState &s = *g_state;
    s.stage.machine_set_up = s.stage.belts_run = s.stage.over = s.stage.fade_wait = 0;
    s.arena.belts = 0;
    s.blocks.place = s.blocks.state = s.blocks.next_place = s.blocks.picture = s.blocks.rush = 0;
    s.pause.latch = s.pause.locked = 0;
    s.player.held = 0;
}

void clear_for_stage() {
    GameState &s = *g_state;
    s.stage.machine_frames = s.stage.machine_version = 0;
    s.stage.switches_done = 0;
    s.stage.wait = s.stage.progress = s.stage.intro_runs = 0;
    s.exit.blocked = 0;
    s.enemies.linger_count = s.enemies.linger_cell = 0;
    s.colours.light = 0;
}

void clear_for_battle() {
    GameState &s = *g_state;
    s.blocks.sweep_offset = s.blocks.floor_state = 0;
    s.arena.lights_calls = s.arena.lights_bright = 0;
    s.clock.warning = 0;
}

// The arena's machines rest.
void stop_machines() {
    constexpr StepCounter kAtRest{kNone, 0};
    auto &arena = g_state->arena;
    for (StepCounter &fire : arena.fires) fire = kAtRest;
    for (StepCounter &door : arena.doors) door.step = kNone;
    arena.belt_lever.step = arena.speed_lever.step = kNone;
}

// No frame, brightness 0.
void darken_screen() {
    core::Screen::unframe();
    g_state->frame.brightness = 0;
}

void start_stage_clock() {
    const uint16_t minutes = rom::stage_minutes(g_state->stage.number);
    g_state->clock.minutes = minutes;
    g_state->battle.options.time_limit = minutes;
    g_state->clock.seconds = 0;
    g_state->clock.frames = 0;
    hud::Clock::show_minutes(minutes);
}

void start_battle_clock() {
    const uint16_t minutes = rom::battle_minutes(g_state->battle.options.time_limit);
    g_state->clock.minutes = minutes;
    g_state->clock.minute_digit = minutes;
    g_state->clock.ten_digit = 0;
    g_state->clock.second_digit = 0;
    g_state->clock.seconds = 0;
    g_state->clock.frames = 0;
    hud::Clock::show_battle_length();
}

}  // namespace

void reset_for_stage() {
    constexpr uint16_t kFieldMask = 0x1FF, kStageCharacter = 0x10;
    begin(kFieldMask);
    g_state->battle.options.characters[0] = kStageCharacter;
    if (in_demo()) {
        g_state->stage.number = g_state->demo.stage;
        g_state->stage.shown = g_state->demo.stage;
    }
    run_from_here();
    start_stage_clock();
    clear_common();
    clear_for_stage();
    darken_screen();
    stop_machines();
}

void reset_for_battle() {
    constexpr uint16_t kFieldMask = 0xFF, kArenaCellCount = 0xC0;
    begin(kFieldMask);
    run_from_here();
    start_battle_clock();
    g_state->arena.cells = kArenaCellCount;
    clear_common();
    clear_for_battle();
    darken_screen();
    stop_machines();
    g_state->field.returning[0] = kNone;
    g_state->field.special.clear();
    g_state->field.fuses.clear();
    for (auto &route : g_state->computers.routes) route[0].way = kNone;
}

}  // namespace stage
