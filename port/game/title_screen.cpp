// The title screen's own task: it opens (graphics, music, the logo's tasks, the makers'
// names), settles while the music comes back, waits for a choice on the menu and hands over to the game, the
// battle menu or the password. After 1280 idle frames it hands over to the demo. Tasks of the logo, the
// background and the cursor are in title_sprites.cpp.
#include "title_screen.hpp"

#include "tile_memory.hpp"
#include "flow.hpp"
#include "menu_input.hpp"
#include "scene.hpp"
#include "screens.hpp"
#include "scene_graphics.hpp"
#include "screen.hpp"
#include "scene_plane.hpp"
#include "scene_screen.hpp"
#include "scene_tasks.hpp"
#include "sound.hpp"
#include "shared_constants.hpp"
#include "wram.hpp"
#include "data.hpp"

namespace {

using scene::Task;

// The steps that others go on to.
void settle(Task t), hold(Task t), ready(Task t), run_menu(Task t), demo(Task t), leave(Task t);

constexpr data::Ref kSongs = data::Name::TitleMusic;
constexpr int kTune = 0;
constexpr scene::Graphics kGraphics = {data::Name::SceneBanksTitle, data::Name::ScenePalettesTitle, data::Name::SceneBlocksTitle};
struct Title {
    uint16_t scrolled;                 // of the backdrop, so far
    uint16_t row;                      // of the menu
};
Title &own(Task t) { return t.own<Title>(); }
constexpr uint16_t kFirstFrames = 0x0148, kIdleFrames = 0x0500, kHoldFrames = 0x40, kDemoFrames = 0x20, kLeaveFrames = 0x40;
constexpr uint16_t kSettled = 0x0100, kScrollStep = 0x10, kScrollFrom = 0x11, kVolumeAt = 0x60, kMusicAt = 0x24;
constexpr uint16_t kLives = 4, kDemoStage = 0x0001, kFirstStage = 0x0010;

// The menu: three rows. The menu's pads come as words of the buttons newly pressed.
constexpr uint16_t kLastRow = 2;
constexpr uint16_t kIdleLimit = 0xE0, kConfirming = 0x1000 | 0x0080;   // Start, A

// The secret code: Up held for 7-9 frames, 48 times in a row, opens the extra stages.
constexpr uint16_t kUp = 0x0040, kWindow = 0x20, kShortest = 7, kLongest = 10, kPressesNeeded = 0x30;

// What the screen shows of the makers: five rows of eight tiles.
constexpr data::Ref kCreditTiles = data::Name::TitleCreditTiles, kCreditMap = data::Name::TitleCreditMap;
constexpr uint16_t kCreditsAt = 0x4134, kMapRow = 0x20, kCreditRows = 5, kCreditColumns = 8, kTileRow = 16;

// What the battle menu starts with when the title leads to it.
constexpr uint16_t kDefaultTimeLimit = 1, kDefaultComputers = 4, kDefaultBattlesToWin = 3;

// The task that does `now` does `then` from now on.
void retarget(Task::State now, Task::State then) {
    if (const auto task = scene::find(now)) task->go_on(then);
}

void start_tasks(Task t) {
    for (const Task::State c : title_screen::kStartSprites) t.start(c);
    t.start(scene::fade_in);
}

void draw_credits() {
    for (unsigned row = 0; row < kCreditRows; row++) {
        core::TileMemory::seek(uint16_t(kCreditsAt + row * kMapRow));
        for (unsigned i = 0; i < kCreditColumns; i++)
            core::TileMemory::put(wram::rom16(kCreditMap + 2u * wram::rom8(kCreditTiles + kTileRow * row + i)));
    }
}

void load_graphics() {
    scene::load_graphics(kGraphics);
    scene_plane::blend_nothing();
}

void play_music() { scene::play_music(kSongs, kTune); }

// ---- opening ----

// The fade starts, and `opened` goes on a frame later.
void open(Task t) {
    scene_screen::turn_off();
    play_music();
    load_graphics();
    start_tasks(t);
    scene_screen::apply_fade();
    flow::next_frame(flow::Step::TitleOpened, t.number());
}

// Start was pressed while the title settled: the music is started again unless its pack is still the loaded one.
void restart(Task t) {
    scene_screen::apply_fade();
    if (g_state->sounds.music != kSongs) play_music();
    flow::next_frame(flow::Step::TitleOpened, t.number());
}

// The banner leads here: the same without the fade.
void reopen(Task t) {
    scene_screen::turn_off();
    load_graphics();
    t->wait = kFirstFrames;
    own(t).scrolled = 0;
    start_tasks(t);
    t.go_on(settle);
}

// ---- settling ----

void settle(Task t) {
    if (scene::fading()) return;
    if (scene::confirmed()) return restart(t);
    const uint16_t left = t->wait;
    if (left == kVolumeAt) sound::fade_out_music();
    if (left == kMusicAt) {
        scene_screen::apply_fade();
        play_music();
    }
    if (left < kScrollFrom) {                          // the last frames scroll the backdrop in
        const uint16_t scroll = uint16_t(own(t).scrolled + kScrollStep);
        own(t).scrolled = scroll;
        g_state->scene.scroll1_x = scroll;
    }
    if (!t.waited()) return;
    g_state->scene.scroll1_x = kSettled;
    t->wait = kHoldFrames;
    t.go_on(hold);
}

void hold(Task t) {
    if (!t.waited()) return;
    scene_screen::apply_fade();
    flow::next_frame(flow::Step::TitleCreditsShown, t.number());
}

// The menu opens: three rows with the cursor on the first, the idle timer, four lives, nothing picked, the secret
// code's counts at zero.
void ready(Task t) {
    scenes::MenuCursor::set_limits(0, kLastRow);
    own(t).row = title_screen::NormalGame;
    t->wait = kIdleFrames;
    retarget(title_screen::cursor_waits, title_screen::cursor_comes);
    g_state->mode.lives = kLives;
    for (BattleOptions *options : {&g_state->battle.options, &g_state->menu.options})
        options->champion = options->prize = BattleOptions::kNone;
    g_state->title.frames_counted = 0;
    g_state->title.presses_right = 0;
    t.go_on(run_menu);
}

// ---- the menu ----

// Counts the frames of every press of Up; the right ones (7-9 frames) add up.
void secret_code() {
    const uint16_t frames = uint16_t(g_state->title.frames_counted + 1);
    g_state->title.frames_counted = frames;
    if (frames < kWindow) {
        if (!(g_state->scene.pads[0].pressed & kUp)) return;
        g_state->title.frames_counted = 0;
        if (frames >= kShortest && frames < kLongest) {
            const uint16_t presses = ++g_state->title.presses_right;
            if (presses < kPressesNeeded) return;
            g_state->menu.extra_arenas = 0xFFFF;
            sound::play(sound::Effect::ExtraStagesOpened);
        }
    }
    g_state->title.frames_counted = 0;
    g_state->title.presses_right = 0;
}

void idle_too_long(Task t) {
    t->wait = kDemoFrames;
    sound::fade_out_music();
    t.start(scene::fade_out);
    t.go_on(demo);
}

// A row is chosen: the cursor flashes, the music and the picture fade.
void choose(Task t) {
    if (g_state->scene.pads[4].pressed & kConfirming) g_state->mode.jumping_battle = 0xFFFF;
    retarget(title_screen::cursor_follows, title_screen::cursor_flashes);
    t->wait = kLeaveFrames;
    sound::play(sound::Effect::MenuConfirm);
    t.start(scene::fade_out);
    sound::fade_out_music();
    t.go_on(leave);
}

void run_menu(Task t) {
    if (scene::fading()) return;
    secret_code();
    if (t.waited()) return idle_too_long(t);
    scenes::MenuCursor(own(t).row).run(scenes::MenuCursor::Axis::Vertical, nullptr);
    if (const uint16_t idle = g_state->title.idle; idle < kIdleLimit) {
        g_state->title.idle = uint16_t(idle + 1);
        return;
    }
    const uint16_t pressed = g_state->scene.pressed;
    if (!pressed) return;
    t->wait = kIdleFrames;
    if (pressed & kConfirming) choose(t);
}

// ---- leaving ----

void demo(Task t) {
    if (!t.waited()) return;
    core::Screen::set_up_scene();
    scene_task::TaskList::clear();
    g_state->stage.number = kDemoStage;
    t.leave_for(scene::Next::Demo);
}

// The battle menu starts with the first match: nobody plays, the rules as they were.
void reset_battle_settings() {
    g_state->battle.options.time_limit = kDefaultTimeLimit;
    g_state->battle.options.level_of_computers = kDefaultComputers;
    g_state->battle.options.battles_to_win = kDefaultBattlesToWin;
    g_state->battle.options.golden_bomber = 1;
    for (unsigned player = 0; player < kPlayers; player++) g_state->battle.options.played_by[player] = 0;
    g_state->menu.match = kSingleMatch;
    g_state->menu.player_row = g_state->menu.rule_row = g_state->menu.arena = 0;
}

// The choice, once its fade has run.
void leave(Task t) {
    if (!t.waited()) return;
    const uint16_t row = own(t).row;
    core::Screen::set_up_scene();
    scene_task::TaskList::clear();
    switch (row) {
    case title_screen::NormalGame:
        g_state->stage.number = kFirstStage;
        return t.go_on(screens::story_map);
    case title_screen::Battle:
        reset_battle_settings();
        return t.go_on(screens::battle_menu);
    default:
        return t.go_on(screens::password);
    }
}

}  // namespace

void title_screen::opened(uint16_t task) {
    const Task t(task);
    draw_credits();
    g_state->scene.scroll1_x = kSettled;
    t.go_on(ready);
}

void title_screen::credits_shown(uint16_t task) {
    draw_credits();
    ready(Task(task));
}

bool title_screen::menu_is_open() { return scene::screen_task().does(run_menu); }
uint16_t title_screen::row() { return own(scene::screen_task()).row; }

void screens::title(Task t) { open(t); }
void screens::title_after_banner(Task t) { reopen(t); }
