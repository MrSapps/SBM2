// The title screen (CC:0C0C-15F0, the scene's own task): it opens (graphics, music, the logo's tasks, the makers'
// names), settles while the music comes back, waits for a choice on the menu and hands over to the game, the
// battle menu or the password. After 1280 idle frames it hands over to the demo. Tasks of the logo, the
// background and the cursor are in title_sprites.cpp.
#include "title_screen.hpp"

#include "battle_settings.hpp"
#include "core.hpp"
#include "frame_wait.hpp"
#include "menu_input.hpp"
#include "scene.hpp"
#include "scene_codes.hpp"
#include "scene_graphics.hpp"
#include "scene_plane.hpp"
#include "scene_screen.hpp"
#include "scene_tasks.hpp"
#include "sound.hpp"

namespace {

using scene::Task;
namespace to = scene::to;
namespace settings = battle_settings;
namespace addr = wram::addr;

namespace code {
constexpr uint16_t kReady = 0x0F25, kSettle = 0x0E61, kHold = 0x0EF9, kDemoWait = 0x131D, kLeave = 0x1409;
}  // namespace code

// The original's waits: one frame, after the fade is started.
constexpr uint32_t kOpenWait = 0xCC0D0C, kHoldWait = 0xCC0F12;

constexpr uint32_t kSongs = 0xC3A25B;
constexpr uint8_t kTune = 1;
constexpr scene::Graphics kGraphics = {0xCC6DAB, 0xCC6D7B, 0xCC6DBD};
constexpr uint32_t kLoadedSongPack = 0x000001;          // the pack the sound chip has (sound.cpp)
constexpr uint16_t kTasks[] = {0x151E, 0x1109, 0x1152, 0x11E4, 0x122D, 0x119B, 0x1005, 0x1055};

// The screen's own task: the frames until the fade out of the choice is over, the frames of each stage, the scroll
// of the backdrop so far, the row of the menu.
constexpr uint16_t kLeaveLeft = 0x20, kTimer = 0x22, kScrolled = 0x24, kRow = 0x30;
constexpr uint32_t kScrollX = 0x7F4022;
constexpr uint16_t kFirstFrames = 0x0148, kIdleFrames = 0x0500, kHoldFrames = 0x40, kDemoFrames = 0x20, kLeaveFrames = 0x40;
constexpr uint16_t kSettled = 0x0100, kScrollStep = 0x10, kScrollFrom = 0x11, kVolumeAt = 0x60, kMusicAt = 0x24;
constexpr uint16_t kLives = 4, kDemoStage = 0x0001, kFirstStage = 0x0010;

// The menu: three rows. The menu's pads come as words of the buttons newly pressed.
constexpr uint16_t kLastRow = 2;
constexpr uint32_t kRecords = 0x7F0000;
constexpr uint32_t kPadNew = 0x7F402E, kPadHeldNew = 0x7F404A;
constexpr uint32_t kIdleCounter = 0x001FFE, kPasswordWanted = 0x001C6E;
constexpr uint16_t kIdleLimit = 0xE0, kConfirming = 0x1000 | 0x0080;   // Start, A

// The secret code (CC:14C0): Up held for 7-9 frames, 48 times in a row, opens the extra stages.
constexpr uint32_t kUpHeld = 0x7F4032;
constexpr uint32_t kFramesCounted = 0x001CCF, kPressesRight = 0x001CD1, kExtraStages = 0x001CB5;
constexpr uint16_t kUp = 0x0040, kWindow = 0x20, kShortest = 7, kLongest = 10, kPressesNeeded = 0x30;

// What the screen shows of the makers (CC:0F9F): five rows of eight tiles.
constexpr uint32_t kCreditTiles = 0xCBE7E2, kCreditMap = 0xCBE9E2;
constexpr uint16_t kCreditsAt = 0x4134, kMapRow = 0x20, kCreditRows = 5, kCreditColumns = 8, kTileRow = 16;

// What the battle menu starts with when the title leads to it (CC:1409).
constexpr uint16_t kDefaultTimeLimit = 1, kDefaultComputers = 4, kDefaultBattlesToWin = 3;

// The task that runs `code` runs `then` from now on. (The original takes the head of the list when none does.)
void retarget(uint16_t code, uint16_t then) {
    scene::find(code).value_or(Task(scene_task::kRecordSize)).go_on_at(then);
}

void start_tasks(Task t) {
    for (const uint16_t c : kTasks) t.start(c);
    t.start(scene::kFadeIn);
}

void draw_credits() {
    for (unsigned row = 0; row < kCreditRows; row++) {
        core::Vram::seek(uint16_t(kCreditsAt + row * kMapRow));
        for (unsigned i = 0; i < kCreditColumns; i++)
            core::Vram::write_word(wram::rom16(kCreditMap + 2u * wram::rom8(kCreditTiles + kTileRow * row + i)));
    }
}

void load_graphics() {
    scene::load_graphics(kGraphics);
    scene_plane::colour_math_off();
}

void play_music() { scene::play_music(kSongs, kTune); }

// ---- opening ----

// The fade starts and the screen waits for a frame (`opened` goes on from there).
bool open(Task t) {
    scene_screen::turn_off();
    play_music();
    load_graphics();
    start_tasks(t);
    scene_screen::apply_fade();
    return true;
}

void opened(Task t) {
    draw_credits();
    wram::u16(kScrollX) = kSettled;
    t.go_on_at(code::kReady);
}

// Start was pressed while the title settled: the music is started again unless its pack is still the loaded one.
bool restart(Task) {
    scene_screen::apply_fade();
    if (wram::u16(kLoadedSongPack) != uint16_t(kSongs)) play_music();
    return true;
}

// The banner leads here: the same without the fade.
void reopen(Task t) {
    scene_screen::turn_off();
    load_graphics();
    t.u16(kTimer) = kFirstFrames;
    t.u16(kScrolled) = 0;
    start_tasks(t);
    t.go_on_at(code::kSettle);
}

// ---- settling ----

bool settle(Task t) {
    if (scene::fading()) return false;
    if (scene::confirmed()) return restart(t);
    const uint16_t left = t.u16(kTimer);
    if (left == kVolumeAt) sound::send_volume();
    if (left == kMusicAt) {
        scene_screen::apply_fade();
        play_music();
    }
    if (left < kScrollFrom) {                          // the last frames scroll the backdrop in
        const uint16_t scroll = uint16_t(t.u16(kScrolled) + kScrollStep);
        t.u16(kScrolled) = scroll;
        wram::u16(kScrollX) = scroll;
    }
    if (!t.waited(kTimer)) return false;
    wram::u16(kScrollX) = kSettled;
    t.u16(kTimer) = kHoldFrames;
    t.go_on_at(code::kHold);
    return false;
}

bool hold(Task t) {
    if (!t.waited(kTimer)) return false;
    scene_screen::apply_fade();
    return true;
}

// The menu opens: three rows with the cursor on the first, the idle timer, four lives, nothing picked, the secret
// code's counts at zero.
void ready(Task t) {
    scenes::MenuCursor::set_limits(0, kLastRow);
    t.u16(kRow) = title::NormalGame;
    t.u16(kTimer) = kIdleFrames;
    retarget(title::code::kLogoLogic, title::code::kCursorOpen);
    wram::u16(addr::Lives) = kLives;
    for (const uint32_t pick : {settings::kChampion, settings::menu::kChampion, settings::kPrize, settings::menu::kPrize})
        wram::u16(pick) = settings::kNone;
    wram::u16(kFramesCounted) = 0;
    wram::u16(kPressesRight) = 0;
    t.go_on_at(title::code::kMenu);
}

// ---- the menu ----

// CC:14C0  Counts the frames of every press of Up; the right ones (7-9 frames) add up.
void secret_code() {
    const uint16_t frames = uint16_t(wram::u16(kFramesCounted) + 1);
    wram::u16(kFramesCounted) = frames;
    if (frames < kWindow) {
        if (!(wram::u16(kUpHeld) & kUp)) return;
        wram::u16(kFramesCounted) = 0;
        if (frames >= kShortest && frames < kLongest) {
            const uint16_t presses = ++wram::u16(kPressesRight);
            if (presses < kPressesNeeded) return;
            wram::u16(kExtraStages) = 0xFFFF;
            sound::play(sound::Effect::ExtraStagesOpened);
        }
    }
    wram::u16(kFramesCounted) = 0;
    wram::u16(kPressesRight) = 0;
}

void idle_too_long(Task t) {
    t.u16(kTimer) = kDemoFrames;
    sound::send_volume();
    t.start(scene::kFadeOut);
    t.go_on_at(code::kDemoWait);
}

// A row is chosen: the cursor flashes, the music and the picture fade.
void choose(Task t) {
    if (wram::u16(kPadHeldNew) & kConfirming) wram::u16(kPasswordWanted) = 0xFFFF;
    retarget(title::code::kCursorShown, title::code::kCursorMove);
    t.u16(kLeaveLeft) = kLeaveFrames;
    sound::play(sound::Effect::MenuConfirm);
    t.start(scene::kFadeOut);
    sound::send_volume();
    t.go_on_at(code::kLeave);
}

void run_menu(Task t) {
    if (scene::fading()) return;
    secret_code();
    if (t.waited(kTimer)) return idle_too_long(t);
    wram::u16(0x46) = 0;                               // (the drawing offset of the cursor's pointer)
    scenes::MenuCursor(kRecords + t.record() + kRow).run(scenes::MenuCursor::Axis::Vertical, nullptr);
    if (const uint16_t idle = wram::u16(kIdleCounter); idle < kIdleLimit) {
        wram::u16(kIdleCounter) = uint16_t(idle + 1);
        return;
    }
    const uint16_t pressed = wram::u16(kPadNew);
    if (!pressed) return;
    t.u16(kTimer) = kIdleFrames;
    if (pressed & kConfirming) choose(t);
}

// ---- leaving ----

void demo(Task t) {
    if (!t.waited(kTimer)) return;
    scene_graphics::Loader::write_registers();
    scene_task::TaskList::clear();
    wram::u16(addr::CurrentStage) = kDemoStage;
    t.leave_for(to::kDemo);
}

// The battle menu starts with the first match: nobody plays, the rules as they were.
void reset_battle_settings() {
    wram::u16(settings::kTimeLimit) = kDefaultTimeLimit;
    wram::u16(settings::kLevelOfComputers) = kDefaultComputers;
    wram::u16(settings::kBattlesToWin) = kDefaultBattlesToWin;
    wram::u16(settings::kGoldenBomber) = 1;
    for (unsigned player = 0; player < settings::kPlayers; player++) settings::of_player(settings::kPlayedBy, player) = 0;
    wram::u16(settings::menu::kMatch) = settings::menu::Single;
    for (const uint32_t row : {settings::menu::kPlayerRow, settings::menu::kRuleRow, settings::menu::kArena})
        wram::u16(row) = 0;
}

// The choice, once its fade has run.
void leave(Task t) {
    if (!t.waited(kLeaveLeft)) return;
    const uint16_t row = t.u16(kRow);
    scene_graphics::Loader::write_registers();
    scene_task::TaskList::clear();
    switch (row) {
    case title::NormalGame:
        wram::u16(addr::CurrentStage) = kFirstStage;
        return t.go_on_at(to::kStoryMap);
    case title::Battle:
        reset_battle_settings();
        return t.go_on_at(to::kBattleMenu);
    default:
        return t.go_on_at(to::kPassword);
    }
}

}  // namespace

extern "C" {
void Scenes_TitleOpen(void) { scene::run_waiting(open, kOpenWait); }
void Scenes_TitleOpenWaited(void) { core::end_frame_wait(); scene::run(opened); }
void Scenes_TitleRestart(void) { scene::run_waiting(restart, kOpenWait); }
void Scenes_TitleReopen(void) { scene::run(reopen); }
void Scenes_TitleSettle(void) { scene::run_waiting(settle, kOpenWait); }
void Scenes_TitleHold(void) { scene::run_waiting(hold, kHoldWait); }
void Scenes_TitleHoldWaited(void) {
    core::end_frame_wait();
    scene::run([](Task t) {
        draw_credits();
        ready(t);
    });
}
void Scenes_TitleReady(void) { scene::run(ready); }
void Scenes_TitleMenu(void) { scene::run(run_menu); }
void Scenes_TitleDemo(void) { scene::run(demo); }
void Scenes_TitleLeave(void) { scene::run(leave); }
void Scenes_TitleSecretCode(void) { scene::run([](Task) { secret_code(); }); }
}
