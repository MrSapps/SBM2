// The vertical blank: see nmi.hpp.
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
#include "wram.hpp"

namespace core {
namespace {

namespace addr = wram::addr;

// Direct page.
constexpr uint32_t kFrameHigh = 0x34;                  // counts on when NmiFrames wraps
constexpr uint32_t kSceneShown = 0xC0;                 // a scene is on the screen, not the play field

// A scene of the demo mode uploads by itself.
bool scene_uploads() { return wram::u16(addr::GameModeFlags) == game_mode::Demo && wram::u16(kSceneShown); }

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
    if (++wram::u16(addr::NmiFrames) == 0) ++wram::u16(kFrameHigh);
    sprites::send();
    Palette::send();
    if (wram::u16(addr::GameModeFlags) & game_mode::Battle) upload_battle();
    else upload_stage();
}

void VerticalBlank::repeat_frame() {
    if (wram::u16(kSceneShown)) Palette::send();
}

void VerticalBlank::run() {
    Screen::show(Screen::kOff);
    if (!wram::u16(addr::NmiOff)) {
        if (wram::u16(addr::LogicDone)) send_frame();
        else repeat_frame();
        Screen::show(wram::u8(addr::Brightness));
        sound::Queue::pump();
    }
    ++wram::u16(addr::NmiCount);
}

}  // namespace core
