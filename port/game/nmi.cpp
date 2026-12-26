// The vertical blank: see nmi.hpp.
#include "nmi.hpp"

#include "boss_engine.hpp"
#include "core.hpp"
#include "hardware.hpp"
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

constexpr uint16_t kScreenDisplay = 0x2100, kLineTablesOn = 0x420C, kNmiFlag = 0x4210;
constexpr uint8_t kScreenOff = 0x8F;                   // forced blank

// Direct page.
constexpr uint32_t kFrameHigh = 0x34;                  // counts on when NmiFrames wraps
constexpr uint32_t kLineTables = 0x38;                 // which HDMA channels run during the picture
constexpr uint32_t kSceneShown = 0xC0;                 // a scene is on the screen, not the play field


void start_line_tables() { hw::write(kLineTablesOn, wram::u8(kLineTables)); }

// A scene of the demo mode uploads by itself.
bool scene_uploads() { return wram::u16(addr::GameModeFlags) == game_mode::Demo && wram::u16(kSceneShown); }

}  // namespace

void VerticalBlank::upload_stage() {
    if (scene_uploads()) return;
    Vram::upload_player_tiles();
    Vram::upload_visible_map_rows();
    BossEngine::upload_picture();
    stage::TileAnimation::send();
    hud::Clock::draw_in_stage();
    hud::Score::draw();
    hud::PauseText::draw();
    Screen::write_scroll();
    start_line_tables();
}

void VerticalBlank::upload_battle() {
    if (scene_uploads()) return;
    Vram::upload_sprite_tiles();
    Vram::upload_map_rows();
    stage::TileAnimation::send();
    hud::Clock::draw_in_battle();
    hud::BattlePanels::draw();
    hud::PauseText::draw();
    Screen::write_scroll();
    start_line_tables();
}

void VerticalBlank::send_frame() {
    if (++wram::u16(addr::NmiFrames) == 0) ++wram::u16(kFrameHigh);
    sprites::upload();
    Palette::upload();
    if (wram::u16(addr::GameModeFlags) & game_mode::Battle) upload_battle();
    else upload_stage();
}

void VerticalBlank::repeat_frame() {
    if (wram::u16(kSceneShown)) Palette::upload();
    else start_line_tables();
}

void VerticalBlank::run() {
    ReadLong8(kNmiFlag);                               // (reading it clears it)
    hw::write(kScreenDisplay, kScreenOff);
    hw::write(kLineTablesOn, 0);
    if (!wram::u16(addr::NmiOff)) {
        if (wram::u16(addr::LogicDone)) send_frame();
        else repeat_frame();
        hw::write(kScreenDisplay, wram::u8(wram::addr::Brightness));
        sound::Queue::pump();
    }
    ++wram::u16(addr::NmiCount);
}

}  // namespace core

namespace {

// The end of an interrupt: the flags and the place it came in at, off the stack.
void return_from_interrupt() {
    Cpu *c = g_cpu;
    const uint8_t flags = Pull8();
    const uint8_t low = Pull8(), high = Pull8(), bank = Pull8();
    c->p = flags;
    if (flags & FX) { c->x &= 0xFF; c->y &= 0xFF; }
    JumpLong(uint32_t(bank) << 16 | uint32_t(high) << 8 | low);
}

}  // namespace

extern "C" void Nmi_UnusedVector(void) { return_from_interrupt(); }

extern "C" void Nmi_Handler(void) {
    constexpr int kSavedBytes = 7;                     // B, A, X and Y, on the stack while the handler runs
    Cpu *c = g_cpu;
    const uint16_t a = c->a, x = c->x, y = c->y, sp = c->sp;
    const uint8_t db = c->db;
    c->sp = uint16_t(sp - kSavedBytes);
    c->db = 0;
    SetM8(0);
    SetX8(0);
    core::VerticalBlank::run();
    c->a = a; c->x = x; c->y = y; c->db = db; c->sp = sp;
    return_from_interrupt();
}

// C1:00BD  Between two frames of a stage the original calls a routine that is switched off (a test of the constant 0
// skips its delay and the screen's brightness).
extern "C" void Core_NothingToDo(void) {
    g_cpu->a = 0;
    SetNZ16(0);
    Ret_RTL();
}
