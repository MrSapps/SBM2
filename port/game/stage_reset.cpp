// The variables of a stage's and a battle's frames as they start: see stage_start.hpp.
#include "stage_start.hpp"

#include "dead_scratch.h"
#include "hud.hpp"
#include "tiles.hpp"
#include "wram.hpp"
#include "wram_names.hpp"

namespace addr = wram::addr;

namespace rom {
namespace {
inline uint16_t stage_minutes(uint16_t stage) { return wram::rom16(0xC1CED6u + 2u * stage); }
inline uint16_t battle_minutes(uint16_t option) { return wram::rom16(0xC5EE53u + 2u * option); }
inline uint16_t clock_digit(uint16_t digit) { return wram::rom16(0xC5D432u + 2u * digit); }
}  // namespace
}  // namespace rom

namespace stage {
namespace {

constexpr uint16_t kNone = 0xFFFF;

constexpr uint32_t kYMask = 0x7E5D3C, kXMask = 0x7E5D3E;
constexpr uint32_t kStageShown = 0x7E5D42;
constexpr uint32_t kFirstCharacter = 0x7E5C44;
constexpr uint32_t kUploadsOff = 0xC0;                // the NMI sends up the palette only
constexpr uint32_t kDemoStage = 0x7E5C6E;
constexpr uint32_t kClockSetting = 0x7E5C54;          // a stage: its minutes; a battle: the option
constexpr uint32_t kClockGlyphs = 0x7E5E0A;           // minutes, tens, ones
constexpr uint32_t kArenaCells = 0x7E5CCC;

// Off or 0 as either starts.
constexpr uint16_t kCleared[] = {
    0x5CB4, 0x5CB6, 0x5CCE,
    0x5CE0, 0x5CE4,                  // the notes' pictures
    0x5CBE,                          // the conveyor belts' mode
    0x5D0C, 0x5D0E, 0x5D12, 0x5D14,  // the closing arena: place, state, next place, picture
    0x5D58, 0x5D60, 0x5D7E,          // world machines set up, belts run, blocks grow at once
    0x5E20, 0x5E32, 0x5E36,          // closing, fade, pause button
    0x5E38, 0x5E3A,                  // cutscene and pause locks
};
constexpr uint16_t kClearedInStage[] = {
    0x5D54, 0x5D56,                  // the lights' fade
    0x5D70, 0x5D78,                  // the exit
    0x5E22, 0x5E24,                  // how long the player has stood on one cell
    0x5E2C, 0x5E30,                  // light colours, switches
    0x5E3E, 0x5E40, 0x5E48,          // the bosses' timer, progress and intro
};
constexpr uint16_t kClearedInBattle[] = {
    0x5CE6, 0x5CE8, 0x5CEA, 0x5CEC,  // the note cells
    0x5DDC, 0x5E28, 0x5E2A,          // the blast sweep, the animations' beat
    0x5E34, 0x5E3C, 0x5E54,
};
// Negative: not there, or nothing to draw yet.
constexpr uint16_t kAbsent[] = {
    0x5CDE, 0x5CE2,                  // notes
    0x5CF2, 0x5CF4, 0x5CF6, 0x5CF8,  // jump pads
    0x5CC4, 0x5CC6,                  // the conveyor belts' levers
};
constexpr uint32_t kEmptyListsInBattle[] = {
    0x7E3B48,                        // the closing arena's line of blocks
    0x7E2FF0, addr::FuseCells,       // power spots, gates
    0x000500, 0x000600, 0x000700, 0x000800,   // the computer players' plans
};

template <int N>
void fill(const uint16_t (&variables)[N], uint16_t value) {
    for (uint16_t variable : variables) wram::u16(0x7E0000u + variable) = value;
}

wram::Ref<uint16_t> mode() { return wram::u16(addr::GameModeFlags); }
bool in_demo() { return mode() & game_mode::Demo; }

void begin(uint16_t field_mask) {
    wram::u16(kYMask) = field_mask;
    wram::u16(kXMask) = field_mask;
    wram::u16(kStageShown) = wram::u16(addr::CurrentStage);
    mode() = mode() | game_mode::Plays;
    if (in_demo()) mode() = game_mode::Battle | game_mode::Demo;
}

void run_from_here() {
    mode() = mode() & uint16_t(~(game_mode::BombsWait | game_mode::MapHeld));
    wram::u16(addr::LogicDone) = 0;
    wram::u16(kUploadsOff) = 0;
    wram::u16(addr::TimeNotUp) = 0xFFFF;
}

// No windows, no line effects, brightness 0.
void darken_screen() {
    constexpr uint32_t kBrightness = 0x30, kLineTables = 0x38, kLineTablesNext = 0x3A;
    constexpr uint16_t kWindowRegisters[] = {0x2123, 0x2124, 0x2125, 0x212E, 0x212F};
    constexpr uint16_t kLineDma = 0x420C;
    for (uint16_t reg : kWindowRegisters) WriteLong8(reg, 0);
    wram::u8(kBrightness) = 0;
    wram::u8(kLineTables) = 0;
    wram::u8(kLineTablesNext) = 0;
    WriteLong8(kLineDma, 0);
}

void start_stage_clock() {
    constexpr uint16_t kZeroGlyph = 0x288F;
    const uint16_t minutes = rom::stage_minutes(wram::u16(addr::CurrentStage));
    wram::u16(addr::TimerMinutes) = minutes;
    wram::u16(kClockSetting) = minutes;
    wram::u16(addr::TimerSeconds) = 0;
    wram::u16(addr::TimerFrames) = 0;
    wram::u16(kClockGlyphs) = rom::clock_digit(minutes);
    wram::u16(kClockGlyphs + 2) = kZeroGlyph;
    wram::u16(kClockGlyphs + 4) = kZeroGlyph;
}

void start_battle_clock() {
    const uint16_t minutes = rom::battle_minutes(wram::u16(kClockSetting));
    wram::u16(addr::TimerMinutes) = minutes;
    wram::u16(addr::TimerDigitVals) = minutes;
    wram::u16(addr::TimerDigitVals + 2) = 0;
    wram::u16(addr::TimerDigitVals + 4) = 0;
    wram::u16(addr::TimerSeconds) = 0;
    wram::u16(addr::TimerFrames) = 0;
    hud::Clock::show_battle_length();
}

}  // namespace

void reset_for_stage() {
    constexpr uint16_t kFieldMask = 0x1FF, kStageCharacter = 0x10;
    begin(kFieldMask);
    wram::u16(kFirstCharacter) = kStageCharacter;
    if (in_demo()) {
        wram::u16(addr::CurrentStage) = wram::u16(kDemoStage);
        wram::u16(kStageShown) = wram::u16(kDemoStage);
    }
    run_from_here();
    start_stage_clock();
    fill(kCleared, 0);
    fill(kClearedInStage, 0);
    darken_screen();
    fill(kAbsent, kNone);
}

void reset_for_battle() {
    constexpr uint16_t kFieldMask = 0xFF, kArenaCellCount = 0xC0;
    begin(kFieldMask);
    run_from_here();
    start_battle_clock();
    wram::u16(kArenaCells) = kArenaCellCount;
    fill(kCleared, 0);
    fill(kClearedInBattle, 0);
    darken_screen();
    fill(kAbsent, kNone);
    for (uint32_t list : kEmptyListsInBattle) wram::u16(list) = kNone;
}

}  // namespace stage

static void reset_done() { dead_scratch_poison(DEAD_STAGE_START); SetM8(0); Ret_RTL(); }
extern "C" void Stage_ResetForStage(void) { stage::reset_for_stage(); reset_done(); }      // C1:56EC
extern "C" void Stage_ResetForBattle(void) { stage::reset_for_battle(); reset_done(); }    // C0:0D55
