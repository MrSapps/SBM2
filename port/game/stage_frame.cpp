// A frame of a stage: see stage_frame.hpp.
#include "stage_frame.hpp"

#include "dead_scratch.h"
#include "object_list.hpp"
#include "objects.hpp"
#include "player.hpp"
#include "sprites.hpp"
#include "stage_world.hpp"
#include "wram.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// Stages: the frames the player waits before stage x-7 lets it go, by world; the cell of world 4 where the
// second shuttle appears.
inline uint16_t entrance_frames(uint16_t world) { return wram::rom16(0xC1CEB8u + world * 2u); }
}  // namespace rom

namespace stage_frame {
namespace {

namespace addr = wram::addr;

constexpr uint16_t kFirstPlayer = 0x8000;
constexpr uint16_t kFirstBossStage = 6, kLastStage = 7;   // of a world
constexpr uint16_t kLocked = 0xFFFF;              // PlayerCutsceneLock

uint16_t number_in_world() { return wram::u16(addr::CurrentStage) & 0x0F; }

// C1:3C7F  In the last two stages of a world the player stands still for a while, then walks in.
bool waits_at_entrance() {
    constexpr uint32_t kFrames = 0x7E5E3E, kOver = 0x7E5E40;
    constexpr uint16_t kIsOver = 0x8000, kMiniBossFrames = 0xC0;
    if (wram::u16(kOver) & kIsOver) return false;
    if (number_in_world() >= kFirstBossStage) {
        const uint16_t frames = ++wram::u16(kFrames);
        const uint16_t world = (wram::u16(addr::CurrentStage) & 0xF0) >> 4;
        const bool over = number_in_world() == kLastStage ? frames > rom::entrance_frames(world) : frames >= kMiniBossFrames;
        if (!over) {
            wram::u16(addr::PlayerCutsceneLock) = kLocked;
            return true;
        }
        player::Player(kFirstPlayer).u16(player::off::Pad) = heading::Up;
    }
    wram::u16(kOver) = kIsOver;
    wram::u16(addr::PlayerCutsceneLock) = 0;
    return false;
}

// C1:3D54  ... and in the first of the two until the mini-boss has walked in.
bool waits_for_boss() {
    constexpr uint32_t kIntroRunning = 0x7E5E48;
    constexpr uint16_t kHeld = 0x6C;
    if (number_in_world() != kFirstBossStage) return false;
    const bool waits = wram::u16(kIntroRunning);
    if (waits) {
        const player::Player player(kFirstPlayer);
        player.u16(kHeld) = 0;
        player.u16(player::off::Pad) = 0;
    }
    wram::u16(addr::PlayerCutsceneLock) = waits ? kLocked : 0;
    return waits;
}

}  // namespace

// The objects' update goes on with player 1 as the current object, bank and all.
static void leave_player() {
    constexpr uint32_t kCurrentObject = 0x6A;
    wram::u16(kCurrentObject) = uint16_t(addr::Player1);
    wram::u8(kCurrentObject + 2) = uint8_t(addr::Player1 >> 16);
}

void update_player() {
    constexpr uint16_t kDrawOrder = 0x08, kFrontmost = 0x18;
    object_list::rebuild();
    object_list::note_player_headings();
    sprites::clear();

    const player::Player player(kFirstPlayer);
    const Object object(kFirstPlayer);
    object.u16(kDrawOrder) = kFrontmost;
    object.update_cell();
    if (!waits_at_entrance() && !waits_for_boss()) {
        object.track_direction();
        player.suffer();
        player.feel_floor();
        stage_world::update();
        player.update(player::Arena::Stage);
        if (player.u16(player::off::State) & player::state::Live) player.leave_solid_cell(player::Arena::Stage);
        player.bomb_buttons();
        object_list::note_first_player_heading();
    }
    object.choose_animation();
    object.wrap_on_screen();
    object.animate();
    leave_player();
}

}  // namespace stage_frame

extern "C" void StageFrame_UpdatePlayer(void) {
    stage_frame::update_player();
    dead_scratch_poison(DEAD_STAGE_WORLD);
    stage_frame::leave_player();
    SetM8(0);
    Ret_RTL();
}
