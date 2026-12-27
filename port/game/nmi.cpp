// The frame's uploads: see nmi.hpp.
#include "nmi.hpp"

#include "boss_engine.hpp"
#include "tile_memory.hpp"
#include "hud.hpp"
#include "palette.hpp"
#include "screen.hpp"
#include "sound.hpp"
#include "sprites.hpp"
#include "tile_animation.hpp"
#include "tiles.hpp"
#include "state.hpp"

namespace core {
namespace {

// Direct page.

// A scene of the demo mode uploads by itself.
bool scene_uploads() { return g_state->mode.flags == game_mode::Demo && g_state->frame.scene_shown; }

}  // namespace

void VerticalBlank::upload_stage() {
    if (scene_uploads()) return;
    TileMemory::send_player_tiles();
    TileMemory::send_visible_map_rows();
    BossEngine::upload_picture();
    stage::TileAnimation::send();
    hud::Clock::draw_in_stage();
    hud::Score::draw();
    hud::PauseText::draw();
    Screen::place_layers();
}

void VerticalBlank::upload_battle() {
    if (scene_uploads()) return;
    TileMemory::send_sprite_tiles();
    TileMemory::send_map_rows();
    stage::TileAnimation::send();
    hud::Clock::draw_in_battle();
    hud::BattlePanels::draw();
    hud::PauseText::draw();
    Screen::place_layers();
}

void VerticalBlank::send_frame() {
    if (++g_state->frame.shown == 0) ++g_state->frame.shown_high;
    sprites::send();
    Palette::send();
    if (g_state->mode.flags & game_mode::Battle) upload_battle();
    else upload_stage();
}

void VerticalBlank::repeat_frame() {
    if (g_state->frame.scene_shown) Palette::send();
}

void VerticalBlank::run() {
    Screen::show(Screen::kOff);
    if (!g_state->frame.loading) {
        if (g_state->frame.logic_done) send_frame();
        else repeat_frame();
        Screen::show(g_state->frame.brightness);
        sound::send_next();
    }
    ++g_state->frame.count;
}

}  // namespace core
