// A frame of a stage: see stage_frame.hpp.
#include "stage_frame.hpp"

#include "object_list.hpp"
#include "objects.hpp"
#include "player.hpp"
#include "sprites.hpp"
#include "stage_world.hpp"
#include "wram.hpp"
#include "data.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// Stages: the frames the player waits before stage x-7 lets it go, by world; the cell of world 4 where the
// second shuttle appears.
inline uint16_t entrance_frames(uint16_t world) { return wram::rom16(data::at(data::Name::StageFrameEntranceFrames) + world * 2u); }
}  // namespace rom

namespace stage_frame {
namespace {

constexpr uint16_t kFirstPlayer = 0x8000;
constexpr uint16_t kFirstBossStage = 6, kLastStage = 7;   // of a world
constexpr uint16_t kLocked = 0xFFFF;              // PlayerCutsceneLock

uint16_t number_in_world() { return g_state->stage.number & 0x0F; }

// C1:3C7F  In the last two stages of a world the player stands still for a while, then walks in.
bool waits_at_entrance() {
    constexpr uint16_t kIsOver = 0x8000, kMiniBossFrames = 0xC0;
    if (g_state->stage.progress & kIsOver) return false;
    if (number_in_world() >= kFirstBossStage) {
        const uint16_t frames = ++g_state->stage.wait;
        const uint16_t world = (g_state->stage.number & 0xF0) >> 4;
        const bool over = number_in_world() == kLastStage ? frames > rom::entrance_frames(world) : frames >= kMiniBossFrames;
        if (!over) {
            g_state->player.held = kLocked;
            return true;
        }
        player::Player(kFirstPlayer)->pad = heading::Up;
    }
    g_state->stage.progress = kIsOver;
    g_state->player.held = 0;
    return false;
}

// C1:3D54  ... and in the first of the two until the mini-boss has walked in.
bool waits_for_boss() {
    if (number_in_world() != kFirstBossStage) return false;
    const bool waits = g_state->stage.intro_runs;
    if (waits) {
        const player::Player player(kFirstPlayer);
        player->shown_direction = 0;
        player->pad = 0;
    }
    g_state->player.held = waits ? kLocked : 0;
    return waits;
}

}  // namespace

void update_player() {
    constexpr uint16_t kFrontmost = 0x18;
    object_list::rebuild();
    object_list::note_player_headings();
    sprites::clear();

    const player::Player player(kFirstPlayer);
    const Object object(kFirstPlayer);
    object->draw_order = kFrontmost;
    object.update_cell();
    if (!waits_at_entrance() && !waits_for_boss()) {
        object.track_direction();
        player.suffer();
        player.feel_floor();
        stage_world::update();
        player.update(player::Arena::Stage);
        if (player->state & player::state::Live) player.leave_solid_cell(player::Arena::Stage);
        player.bomb_buttons();
        object_list::note_first_player_heading();
    }
    object.choose_animation();
    object.wrap_on_screen();
    object.animate();
}

}  // namespace stage_frame
